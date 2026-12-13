// nvme_io.c - Block read/write: PRP construction and the 512-byte sector API.

#include "nvme_admin.h"
#include "nvme_internal.h"

// ---------------------------------------------------------------------------
// Issue ONE read/write command for `nblocks` device blocks.
//   virt/phys0 : buffer start (phys0 is the physical address of `virt`).
// PRP rules (4 KiB controller pages):
//   - PRP1 may carry an in-page offset (dword aligned); every later page must
//     be page-aligned.
//   - Transfer ends within PRP1's page     -> PRP2 unused
//   - Exactly one more page is needed      -> PRP2 = that page
//   - More than one more page is needed    -> PRP2 = physical address of a PRP
//     list page holding one entry per remaining page (max 512, no chaining).
// ---------------------------------------------------------------------------
static kernek_int32 nvme_rw_cmd(nvme_dev_t *dev, kernek_uint64 slba, kernek_uint32 nblocks,
                                void *virt, kernek_uint64 phys0, kernek_uint8 is_write) {
    kernek_uint32 bytes  = nblocks << dev->block_shift;
    kernek_uint32 offset = (kernek_uint32)(phys0 & NVME_PAGE_MASK);
    kernek_uint64 prp2   = 0;

    if (phys0 == 0 || (phys0 & 3U)) return NVME_ERR_ADDR;   // NVMe needs dword alignment

    kernek_uint32 first = NVME_PAGE_SIZE - offset;           // bytes available in PRP1's page
    if (bytes > first) {
        kernek_uint32 rest   = bytes - first;
        kernek_uint32 npages = (rest + NVME_PAGE_MASK) / NVME_PAGE_SIZE;
        kernek_uint8 *base   = (kernek_uint8 *)virt + first;

        if (npages == 1) {
            prp2 = dev->virt_to_phys(base);
            if (prp2 == 0 || (prp2 & NVME_PAGE_MASK)) return NVME_ERR_ADDR;
        } else {
            volatile kernek_uint64 *list = (volatile kernek_uint64 *)nvme_dma_virt(dev, NVME_PG_PRP_LIST);
            for (kernek_uint32 i = 0; i < npages; i++) {
                kernek_uint64 p = dev->virt_to_phys(base + (kernek_uint64)i * NVME_PAGE_SIZE);
                if (p == 0 || (p & NVME_PAGE_MASK)) return NVME_ERR_ADDR;
                list[i] = p;
            }
            prp2 = nvme_dma_phys(dev, NVME_PG_PRP_LIST);
            // The list is made visible to the device by the full fence that
            // nvme_queue_submit() issues before ringing the doorbell.
        }
    }

    nvme_sqe_t cmd;
    nvme_memzero(&cmd, sizeof(cmd));
    cmd.opcode = is_write ? NVME_CMD_WRITE : NVME_CMD_READ;
    cmd.nsid   = dev->nsid;
    cmd.prp1   = phys0;
    cmd.prp2   = prp2;
    cmd.cdw10  = (kernek_uint32)(slba & 0xFFFFFFFFU);
    cmd.cdw11  = (kernek_uint32)(slba >> 32);
    cmd.cdw12  = (nblocks - 1U) & 0xFFFFU;     // NLB is 0-based

    return nvme_queue_submit(&dev->io_q, &cmd, NVME_CMD_SPINS);
}

// Read/write whole device blocks, split into chunks of at most max_xfer bytes.
static kernek_int32 nvme_rw_blocks(nvme_dev_t *dev, kernek_uint64 slba, kernek_uint32 nblocks,
                                   void *buf, kernek_uint8 is_write) {
    kernek_uint32 max_blocks = dev->max_xfer >> dev->block_shift;
    kernek_uint8 *p = (kernek_uint8 *)buf;

    while (nblocks) {
        kernek_uint32 n = (nblocks > max_blocks) ? max_blocks : nblocks;

        kernek_uint64 phys = dev->virt_to_phys(p);
        kernek_int32 rc = nvme_rw_cmd(dev, slba, n, p, phys, is_write);
        if (rc != NVME_OK) return rc;

        slba    += n;
        nblocks -= n;
        p       += (kernek_uint64)n << dev->block_shift;
    }
    return NVME_OK;
}

// Access part of ONE device block (only used when block_size > 512):
// read the block into the scratch page, then copy out / modify + write back.
static kernek_int32 nvme_rw_partial(nvme_dev_t *dev, kernek_uint64 blk, kernek_uint32 sec_off,
                                    kernek_uint32 nsec, void *buf, kernek_uint8 is_write) {
    void         *bounce = nvme_dma_virt(dev, NVME_PG_SCRATCH);
    kernek_uint64 bphys  = nvme_dma_phys(dev, NVME_PG_SCRATCH);

    kernek_int32 rc = nvme_rw_cmd(dev, blk, 1, bounce, bphys, 0);
    if (rc != NVME_OK) return rc;

    kernek_uint8 *part = (kernek_uint8 *)bounce + sec_off * NVME_SECTOR_SIZE;
    if (is_write) {
        nvme_memcpy(part, buf, (kernek_uint64)nsec * NVME_SECTOR_SIZE);
        return nvme_rw_cmd(dev, blk, 1, bounce, bphys, 1);
    }
    nvme_memcpy(buf, part, (kernek_uint64)nsec * NVME_SECTOR_SIZE);
    return NVME_OK;
}

kernek_uint64 nvme_sector_count(const nvme_dev_t *dev) {
    if (!dev || !dev->initialized) return 0;
    return dev->ns_blocks << (dev->block_shift - 9U);
}

// 512-byte sector access on top of device blocks of any supported size.
static kernek_int32 nvme_rw_sectors(nvme_dev_t *dev, kernek_uint64 lba, kernek_uint32 count,
                                    void *buf, kernek_uint8 is_write) {
    if (!dev || !dev->initialized || !buf || count == 0) return NVME_ERR_PARAM;

    kernek_uint64 total = nvme_sector_count(dev);
    if (count > total || lba > total - count) return NVME_ERR_PARAM;

    kernek_uint32 shift = dev->block_shift - 9U;       // sectors per block = 1 << shift
    kernek_uint32 ratio = 1U << shift;
    kernek_uint8 *p = (kernek_uint8 *)buf;

    while (count) {
        kernek_uint32 sec_off = (kernek_uint32)(lba & (ratio - 1U));
        kernek_uint32 done;
        kernek_int32  rc;

        if (sec_off == 0 && count >= ratio) {
            // Block-aligned run: transfer directly to/from the caller's buffer.
            kernek_uint32 nblk = count >> shift;
            rc   = nvme_rw_blocks(dev, lba >> shift, nblk, p, is_write);
            done = nblk << shift;
        } else {
            // Head/tail fragment of a block (4 KiB-native devices only).
            done = ratio - sec_off;
            if (done > count) done = count;
            rc = nvme_rw_partial(dev, lba >> shift, sec_off, done, p, is_write);
        }
        if (rc != NVME_OK) return rc;

        lba   += done;
        count -= done;
        p     += (kernek_uint64)done * NVME_SECTOR_SIZE;
    }
    return NVME_OK;
}

kernek_int32 nvme_read_sectors(void *dev_ctx, kernek_uint64 lba, kernek_uint32 count, void *buffer) {
    return nvme_rw_sectors((nvme_dev_t *)dev_ctx, lba, count, buffer, 0);
}

kernek_int32 nvme_write_sectors(void *dev_ctx, kernek_uint64 lba, kernek_uint32 count, const void *buffer) {
    // The buffer is only read on this path; the cast just unifies the helpers.
    return nvme_rw_sectors((nvme_dev_t *)dev_ctx, lba, count, (void *)buffer, 1);
}

kernek_int32 nvme_flush(void *dev_ctx) {
    nvme_dev_t *dev = (nvme_dev_t *)dev_ctx;
    if (!dev || !dev->initialized) return NVME_ERR_PARAM;

    nvme_sqe_t cmd;
    nvme_memzero(&cmd, sizeof(cmd));
    cmd.opcode = NVME_CMD_FLUSH;
    cmd.nsid   = dev->nsid;
    return nvme_queue_submit(&dev->io_q, &cmd, NVME_CMD_SPINS);
}
