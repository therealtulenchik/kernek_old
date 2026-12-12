// WRITTEN BY AI!!!

#include "ahci.h"

static void k_memset(void *dst, kernek_uint8 val, kernek_uint64 n) {
    kernek_uint8 *d = (kernek_uint8 *)dst;
    while (n--) *d++ = val;
}

static void stop_cmd(hba_port_t *port) {
    port->cmd &= ~HBA_PxCMD_ST;
    port->cmd &= ~HBA_PxCMD_FRE;

    while ((port->cmd & HBA_PxCMD_FR) || (port->cmd & HBA_PxCMD_CR)) {
        __asm__ volatile ("pause");
    }
}

static void start_cmd(hba_port_t *port) {
    while (port->cmd & HBA_PxCMD_CR) {
        __asm__ volatile ("pause");
    }

    port->cmd |= HBA_PxCMD_FRE;
    port->cmd |= HBA_PxCMD_ST;
}

static kernek_int32 find_free_cmd_slot(hba_port_t *port) {
    kernek_uint32 slots = (port->sact | port->ci);
    for (kernek_int32 i = 0; i < 32; i++) {
        if ((slots & (1U << i)) == 0) {
            return i;
        }
    }
    return -1;
}

// Take ownership of the AHCI controller from BIOS/UEFI firmware
kernek_int32 ahci_init_controller(hba_mem_t *abar) {
    if (!abar) return -1;

    // Enable AHCI mode
    abar->ghc |= HBA_GHC_AE;

    // Perform BIOS/OS Handoff if supported by HBA
    if (abar->cap2 & HBA_CAP2_BOH) {
        abar->bohc |= HBA_BOHC_OOS;

        // Wait for BIOS to release ownership (BOS bit cleared)
        kernek_uint32 timeout = 1000000;
        while ((abar->bohc & HBA_BOHC_BOS) && timeout > 0) {
            timeout--;
            __asm__ volatile ("pause");
        }
        if (timeout == 0) return -2; // BIOS handoff timeout

        // If BIOS Busy is set, wait additional time for cleanup
        if (abar->bohc & HBA_BOHC_BB) {
            timeout = 2000000;
            while ((abar->bohc & HBA_BOHC_BB) && timeout > 0) {
                timeout--;
                __asm__ volatile ("pause");
            }
        }
    }

    return 0;
}

// Initialize a single SATA port using a pre-allocated 16KB contiguous DMA buffer
kernek_int32 ahci_init_port(ahci_port_dev_t *dev, hba_port_t *port, void *dma_mem_virt, kernek_uint64 dma_mem_phys, ahci_virt_to_phys_fn v2p_fn) {
    if (!dev || !port || !dma_mem_virt || !v2p_fn) return -1;

    kernek_uint32 ssts = port->ssts;
    kernek_uint8 ipm = (ssts >> 8) & 0x0F;
    kernek_uint8 det = ssts & 0x0F;

    if (det != HBA_PORT_DET_PRESENT || ipm != HBA_PORT_IPM_ACTIVE) {
        return -2;
    }
    if (port->sig != SATA_SIG_ATA) {
        return -3;
    }

    stop_cmd(port);

    k_memset(dma_mem_virt, 0, 16384); // Clear 16KB DMA area
    dev->port = port;
    dev->virt_to_phys = v2p_fn;

    // 1. Command List Base: offset 0x0000 (1024 bytes)
    dev->cmd_list = (hba_cmd_header_t *)dma_mem_virt;
    port->clb  = (kernek_uint32)(dma_mem_phys & 0xFFFFFFFF);
    port->clbu = (kernek_uint32)(dma_mem_phys >> 32);

    // 2. Received FIS Base: offset 0x0400 (256 bytes)
    dev->fis_base = (void *)((kernek_uint8 *)dma_mem_virt + 0x0400);
    kernek_uint64 fis_phys = dma_mem_phys + 0x0400;
    port->fb  = (kernek_uint32)(fis_phys & 0xFFFFFFFF);
    port->fbu = (kernek_uint32)(fis_phys >> 32);

    // 3. Command Tables (32 slots * 384 bytes = 12288 bytes): offset 0x1000
    for (kernek_int32 i = 0; i < 32; i++) {
        kernek_uint64 offset = 0x1000 + (i * sizeof(hba_cmd_tbl_t));
        dev->cmd_tables[i] = (hba_cmd_tbl_t *)((kernek_uint8 *)dma_mem_virt + offset);

        kernek_uint64 tbl_phys = dma_mem_phys + offset;
        dev->cmd_list[i].ctba  = (kernek_uint32)(tbl_phys & 0xFFFFFFFF);
        dev->cmd_list[i].ctbau = (kernek_uint32)(tbl_phys >> 32);
    }

    port->is   = 0xFFFFFFFF;
    port->serr = 0xFFFFFFFF;

    start_cmd(port);
    return 0;
}

// Build Scatter-Gather PRDT entries splitting buffer across 4KB page boundaries
static kernek_int32 build_prdt(ahci_port_dev_t *dev, hba_cmd_tbl_t *cmd_tbl, void *buffer, kernek_uint32 total_bytes, kernek_uint16 *out_prdtl) {
    kernek_uint8 *curr_virt = (kernek_uint8 *)buffer;
    kernek_uint32 remaining = total_bytes;
    kernek_uint16 prdt_idx  = 0;

    while (remaining > 0) {
        if (prdt_idx >= AHCI_MAX_PRDT_ENTRIES) {
            return -1; // Buffer spans too many non-contiguous pages for a single command
        }

        kernek_uint64 curr_phys = dev->virt_to_phys(curr_virt);
        if (curr_phys == 0) {
            return -2; // Unmapped virtual address
        }

        // Calculate bytes left until the next 4KB page boundary
        kernek_uint64 page_offset = curr_phys & (AHCI_PAGE_SIZE - 1);
        kernek_uint32 chunk = AHCI_PAGE_SIZE - (kernek_uint32)page_offset;
        if (chunk > remaining) {
            chunk = remaining;
        }

        cmd_tbl->prdt_entry[prdt_idx].dba  = (kernek_uint32)(curr_phys & 0xFFFFFFFF);
        cmd_tbl->prdt_entry[prdt_idx].dbau = (kernek_uint32)(curr_phys >> 32);
        cmd_tbl->prdt_entry[prdt_idx].dbc  = chunk - 1; // 0-based byte count
        cmd_tbl->prdt_entry[prdt_idx].i    = (remaining == chunk) ? 1 : 0; // Interrupt on last entry

        curr_virt += chunk;
        remaining -= chunk;
        prdt_idx++;
    }

    *out_prdtl = prdt_idx;
    return 0;
}

static kernek_int32 ahci_rw_single_batch(ahci_port_dev_t *dev, kernek_uint64 lba, kernek_uint32 count, void *buffer, kernek_uint8 is_write) {
    hba_port_t *port = dev->port;
    port->is = 0xFFFFFFFF;

    kernek_int32 slot = find_free_cmd_slot(port);
    if (slot == -1) return -2;

    hba_cmd_tbl_t *cmd_tbl = dev->cmd_tables[slot];
    k_memset(cmd_tbl, 0, sizeof(hba_cmd_tbl_t));

    kernek_uint16 prdtl = 0;
    kernek_uint32 total_bytes = count * AHCI_SECTOR_SIZE;
    if (build_prdt(dev, cmd_tbl, buffer, total_bytes, &prdtl) != 0) {
        return -5;
    }

    hba_cmd_header_t *cmd_hdr = &dev->cmd_list[slot];
    cmd_hdr->cfl   = sizeof(fis_reg_h2d_t) / sizeof(kernek_uint32);
    cmd_hdr->w     = is_write ? 1 : 0;
    cmd_hdr->prdtl = prdtl;
    cmd_hdr->prdbc = 0;

    fis_reg_h2d_t *cmd_fis = (fis_reg_h2d_t *)(&cmd_tbl->cfis);
    cmd_fis->fis_type = FIS_TYPE_REG_H2D;
    cmd_fis->c        = 1;
    cmd_fis->command  = is_write ? ATA_CMD_WRITE_DMA_EX : ATA_CMD_READ_DMA_EX;

    cmd_fis->lba0   = (kernek_uint8)(lba & 0xFF);
    cmd_fis->lba1   = (kernek_uint8)((lba >> 8) & 0xFF);
    cmd_fis->lba2   = (kernek_uint8)((lba >> 16) & 0xFF);
    cmd_fis->device = 1 << 6;

    cmd_fis->lba3   = (kernek_uint8)((lba >> 24) & 0xFF);
    cmd_fis->lba4   = (kernek_uint8)((lba >> 32) & 0xFF);
    cmd_fis->lba5   = (kernek_uint8)((lba >> 40) & 0xFF);

    cmd_fis->countl = (kernek_uint8)(count & 0xFF);
    cmd_fis->counth = (kernek_uint8)((count >> 8) & 0xFF);

    kernek_uint32 spin = 0;
    while ((port->tfd & (ATA_DEV_BUSY | ATA_DEV_DRQ)) && spin < 1000000) {
        spin++;
        __asm__ volatile ("pause");
    }
    if (spin == 1000000) return -3;

    port->ci = 1U << slot;

    while (1) {
        if ((port->ci & (1U << slot)) == 0) break;
        if (port->is & (1U << 30)) return -4;
        __asm__ volatile ("pause");
    }

    if (port->is & (1U << 30)) return -4;
    return 0;
}

// Automatically splits large transfers into safe chunks (max 64 sectors = 32KB per command)
static kernek_int32 ahci_rw_internal(ahci_port_dev_t *dev, kernek_uint64 lba, kernek_uint32 count, void *buffer, kernek_uint8 is_write) {
    if (!dev || !dev->port || !buffer || count == 0) return -1;

    // 64 sectors = 32KB, guaranteed to fit within 16 PRDT entries even if misaligned across 4KB pages
    const kernek_uint32 max_sectors_per_cmd = 64;
    kernek_uint8 *buf_ptr = (kernek_uint8 *)buffer;
    kernek_uint64 curr_lba = lba;
    kernek_uint32 rem_sectors = count;

    while (rem_sectors > 0) {
        kernek_uint32 batch = (rem_sectors > max_sectors_per_cmd) ? max_sectors_per_cmd : rem_sectors;
        kernek_int32 res = ahci_rw_single_batch(dev, curr_lba, batch, buf_ptr, is_write);
        if (res != 0) {
            return res;
        }

        curr_lba    += batch;
        rem_sectors -= batch;
        buf_ptr     += batch * AHCI_SECTOR_SIZE;
    }

    return 0;
}

kernek_int32 ahci_read_sectors(void *dev_ctx, kernek_uint64 lba, kernek_uint32 count, void *buffer) {
    return ahci_rw_internal((ahci_port_dev_t *)dev_ctx, lba, count, buffer, 0);
}

kernek_int32 ahci_write_sectors(void *dev_ctx, kernek_uint64 lba, kernek_uint32 count, const void *buffer) {
    return ahci_rw_internal((ahci_port_dev_t *)dev_ctx, lba, count, (void *)buffer, 1);
}
