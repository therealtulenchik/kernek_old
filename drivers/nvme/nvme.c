// WRITTEN BY AI!!!

#include "nvme.h"

static void k_memset(void *dst, kernek_uint8 val, kernek_uint64 n) {
    kernek_uint8 *d = (kernek_uint8 *)dst;
    while (n--) *d++ = val;
}

static void k_memcpy(void *dst, const void *src, kernek_uint64 n) {
    kernek_uint8 *d = (kernek_uint8 *)dst;
    const kernek_uint8 *s = (const kernek_uint8 *)src;
    while (n--) *d++ = *s++;
}

// Submit command to queue and poll completion queue synchronously
static kernek_int32 nvme_submit_sync(nvme_queue_t *q, nvme_sq_entry_t *cmd) {
    kernek_uint16 cid = q->next_cid++;
    cmd->cid = cid;

    k_memcpy(&q->sq[q->sq_tail], cmd, sizeof(nvme_sq_entry_t));

    q->sq_tail++;
    if (q->sq_tail >= q->depth) {
        q->sq_tail = 0;
    }

    // Ring Submission Queue Tail Doorbell
    *q->sq_doorbell = q->sq_tail;

    // Poll Completion Queue until phase bit flips
    kernek_uint32 timeout = 10000000;
    while (timeout > 0) {
        volatile nvme_cq_entry_t *cqe = &q->cq[q->cq_head];
        kernek_uint8 phase = (kernek_uint8)(cqe->status & 1);

        if (phase == q->cq_phase) {
            kernek_uint16 status_code = (cqe->status >> 1) & 0x7FFF;

            q->cq_head++;
            if (q->cq_head >= q->depth) {
                q->cq_head = 0;
                q->cq_phase ^= 1;
            }

            // Ring Completion Queue Head Doorbell
            *q->cq_doorbell = q->cq_head;

            return (status_code == 0) ? 0 : -(kernek_int32)status_code;
        }

        timeout--;
        __asm__ volatile ("pause");
    }

    return -100; // Timeout
}

// Initialize NVMe controller using 5 pre-allocated 4KB pages (20KB total):
// Page 0: Admin SQ | Page 1: Admin CQ | Page 2: I/O SQ | Page 3: I/O CQ | Page 4: Scratch/Identify
kernek_int32 nvme_init(nvme_dev_t *dev, nvme_regs_t *bar0_regs, void *dma_mem_virt, kernek_uint64 dma_mem_phys, nvme_virt_to_phys_fn v2p_fn) {
    if (!dev || !bar0_regs || !dma_mem_virt || !v2p_fn) return -1;

    k_memset(dev, 0, sizeof(nvme_dev_t));
    k_memset(dma_mem_virt, 0, 5 * NVME_PAGE_SIZE);

    dev->regs = bar0_regs;
    dev->virt_to_phys = v2p_fn;

    // Read Doorbell Stride from CAP bits 35:32 -> 4 << DSTRD bytes
    kernek_uint32 dstrd = (kernek_uint32)((bar0_regs->cap >> 32) & 0x0F);
    dev->db_stride = 4U << dstrd;

    // 1. Disable controller if currently enabled
    if (bar0_regs->cc & NVME_CC_EN) {
        bar0_regs->cc &= ~NVME_CC_EN;
    }

    // Wait for CSTS.RDY to become 0
    kernek_uint32 timeout = 5000000;
    while ((bar0_regs->csts & NVME_CSTS_RDY) && timeout > 0) {
        timeout--;
        __asm__ volatile ("pause");
    }
    if (timeout == 0) return -2;

    // 2. Setup Admin Queue (Queue ID 0)
    kernek_uint8 *base_virt = (kernek_uint8 *)dma_mem_virt;
    kernek_uint64 base_phys = dma_mem_phys;

    dev->admin_q.sq          = (nvme_sq_entry_t *)(base_virt + 0 * NVME_PAGE_SIZE);
    dev->admin_q.cq          = (nvme_cq_entry_t *)(base_virt + 1 * NVME_PAGE_SIZE);
    dev->admin_q.depth       = NVME_QUEUE_DEPTH;
    dev->admin_q.cq_phase    = 1;
    dev->admin_q.sq_doorbell = (volatile kernek_uint32 *)((kernek_uint8 *)bar0_regs + 0x1000 + 0 * dev->db_stride);
    dev->admin_q.cq_doorbell = (volatile kernek_uint32 *)((kernek_uint8 *)bar0_regs + 0x1000 + 1 * dev->db_stride);

    // AQA: 0-based queue sizes (bits 15:0 = ASQS, bits 31:16 = ACQS)
    bar0_regs->aqa = ((NVME_QUEUE_DEPTH - 1) << 16) | (NVME_QUEUE_DEPTH - 1);
    bar0_regs->asq = base_phys + 0 * NVME_PAGE_SIZE;
    bar0_regs->acq = base_phys + 1 * NVME_PAGE_SIZE;

    // 3. Configure and enable controller (4KB pages, 64B SQ entries, 16B CQ entries)
    kernek_uint32 cc = NVME_CC_EN | NVME_CC_CSS_NVM | NVME_CC_MPS_4K |
                       NVME_CC_AMS_RR | NVME_CC_SHN_NONE |
                       NVME_CC_IOSQES_64 | NVME_CC_IOCQES_16;
    bar0_regs->cc = cc;

    // Wait for CSTS.RDY to become 1
    timeout = 5000000;
    while (!(bar0_regs->csts & NVME_CSTS_RDY) && timeout > 0) {
        if (bar0_regs->csts & NVME_CSTS_CFS) return -3; // Controller fatal error
        timeout--;
        __asm__ volatile ("pause");
    }
    if (timeout == 0) return -4;

    // 4. Create I/O Completion Queue (Queue ID 1)
    dev->io_q.sq          = (nvme_sq_entry_t *)(base_virt + 2 * NVME_PAGE_SIZE);
    dev->io_q.cq          = (nvme_cq_entry_t *)(base_virt + 3 * NVME_PAGE_SIZE);
    dev->io_q.depth       = NVME_QUEUE_DEPTH;
    dev->io_q.cq_phase    = 1;
    dev->io_q.sq_doorbell = (volatile kernek_uint32 *)((kernek_uint8 *)bar0_regs + 0x1000 + 2 * dev->db_stride);
    dev->io_q.cq_doorbell = (volatile kernek_uint32 *)((kernek_uint8 *)bar0_regs + 0x1000 + 3 * dev->db_stride);

    nvme_sq_entry_t cmd;
    k_memset(&cmd, 0, sizeof(nvme_sq_entry_t));
    cmd.opcode = NVME_ADMIN_CREATE_IOCQ;
    cmd.prp1   = base_phys + 3 * NVME_PAGE_SIZE;
    cmd.cdw10  = ((NVME_QUEUE_DEPTH - 1) << 16) | 1; // Size | Queue ID 1
    cmd.cdw11  = 1; // Physically Contiguous (PC = 1), interrupts disabled (IEN = 0)

    if (nvme_submit_sync(&dev->admin_q, &cmd) != 0) {
        return -5;
    }

    // 5. Create I/O Submission Queue (Queue ID 1, bound to CQ ID 1)
    k_memset(&cmd, 0, sizeof(nvme_sq_entry_t));
    cmd.opcode = NVME_ADMIN_CREATE_IOSQ;
    cmd.prp1   = base_phys + 2 * NVME_PAGE_SIZE;
    cmd.cdw10  = ((NVME_QUEUE_DEPTH - 1) << 16) | 1; // Size | Queue ID 1
    cmd.cdw11  = (1 << 16) | 1; // CQ ID 1 | Physically Contiguous (PC = 1)

    if (nvme_submit_sync(&dev->admin_q, &cmd) != 0) {
        return -6;
    }

    dev->nsid = 1; // Default primary namespace
    return 0;
}

// Read/Write up to 8 sectors (4KB = 1 page) per single NVMe command using PRP1/PRP2
static kernek_int32 nvme_rw_single_page(nvme_dev_t *dev, kernek_uint64 lba, kernek_uint32 count, void *buffer, kernek_uint8 is_write) {
    kernek_uint64 phys_start = dev->virt_to_phys(buffer);
    if (phys_start == 0) return -1;

    kernek_uint32 total_bytes = count * NVME_SECTOR_SIZE;
    kernek_uint64 page_offset = phys_start & (NVME_PAGE_SIZE - 1);
    kernek_uint64 prp2 = 0;

    // If transfer crosses a 4KB physical page boundary, provide second physical page in PRP2
    if (page_offset + total_bytes > NVME_PAGE_SIZE) {
        kernek_uint8 *next_page_virt = (kernek_uint8 *)buffer + (NVME_PAGE_SIZE - page_offset);
        prp2 = dev->virt_to_phys(next_page_virt);
        if (prp2 == 0) return -2;
    }

    nvme_sq_entry_t cmd;
    k_memset(&cmd, 0, sizeof(nvme_sq_entry_t));
    cmd.opcode = is_write ? NVME_CMD_WRITE : NVME_CMD_READ;
    cmd.nsid   = dev->nsid;
    cmd.prp1   = phys_start;
    cmd.prp2   = prp2;
    cmd.cdw10  = (kernek_uint32)(lba & 0xFFFFFFFF);
    cmd.cdw11  = (kernek_uint32)(lba >> 32);
    cmd.cdw12  = (count - 1) & 0xFFFF; // 0-based number of logical blocks

    return nvme_submit_sync(&dev->io_q, &cmd);
}

static kernek_int32 nvme_rw_internal(nvme_dev_t *dev, kernek_uint64 lba, kernek_uint32 count, void *buffer, kernek_uint8 is_write) {
    if (!dev || !dev->regs || !buffer || count == 0) return -1;

    // 8 sectors * 512B = 4096B (fits within at most 2 physical pages via PRP1 + PRP2 without PRP lists)
    const kernek_uint32 max_sectors = 8;
    kernek_uint8 *buf_ptr = (kernek_uint8 *)buffer;
    kernek_uint64 curr_lba = lba;
    kernek_uint32 rem = count;

    while (rem > 0) {
        kernek_uint32 batch = (rem > max_sectors) ? max_sectors : rem;
        kernek_int32 res = nvme_rw_single_page(dev, curr_lba, batch, buf_ptr, is_write);
        if (res != 0) return res;

        curr_lba += batch;
        rem      -= batch;
        buf_ptr  += batch * NVME_SECTOR_SIZE;
    }

    return 0;
}

kernek_int32 nvme_read_sectors(void *dev_ctx, kernek_uint64 lba, kernek_uint32 count, void *buffer) {
    return nvme_rw_internal((nvme_dev_t *)dev_ctx, lba, count, buffer, 0);
}

kernek_int32 nvme_write_sectors(void *dev_ctx, kernek_uint64 lba, kernek_uint32 count, const void *buffer) {
    return nvme_rw_internal((nvme_dev_t *)dev_ctx, lba, count, (void *)buffer, 1);
}
