#include "ahci.h"
#include "ahci_private.h"
#include <kernek_cpu.h>
#include <kernek_memory.h>

/* ATA commands */
#define ATA_COMMAND_READ_DMA        0xC8U
#define ATA_COMMAND_READ_DMA_EXT    0x25U
#define ATA_COMMAND_WRITE_DMA       0xCAU
#define ATA_COMMAND_WRITE_DMA_EXT   0x35U
#define ATA_COMMAND_FLUSH           0xE7U
#define ATA_COMMAND_FLUSH_EXT       0xEAU
#define ATA_COMMAND_IDENTIFY        0xECU

#define ATA_DEVICE_LBA          0x40U

/* Addressing mode of a command FIS */
#define AHCI_ADDR_NONE          0U
#define AHCI_ADDR_LBA28         1U
#define AHCI_ADDR_LBA48         2U

/* ------------------------------------------------------------------ */
/* FIS / PRDT construction                                             */
/* ------------------------------------------------------------------ */

static void ahci_fis_setup(struct ahci_command_table *table, kernek_uint8 command,
                           kernek_uint64 lba, kernek_uint32 count,
                           kernek_uint32 mode) {
    struct ahci_fis_h2d *fis = (struct ahci_fis_h2d *)table->cfis;

    kernek_memory_zero(table, AHCI_COMMAND_TABLE_HEADER_SIZE);

    fis->fis_type = AHCI_FIS_TYPE_H2D;
    fis->flags    = AHCI_FIS_H2D_C;
    fis->command  = command;

    if (mode == AHCI_ADDR_LBA48) {
        fis->device = ATA_DEVICE_LBA;
        fis->lba0 = (kernek_uint8)(lba & 0xFF);
        fis->lba1 = (kernek_uint8)((lba >> 8) & 0xFF);
        fis->lba2 = (kernek_uint8)((lba >> 16) & 0xFF);
        fis->lba3 = (kernek_uint8)((lba >> 24) & 0xFF);
        fis->lba4 = (kernek_uint8)((lba >> 32) & 0xFF);
        fis->lba5 = (kernek_uint8)((lba >> 40) & 0xFF);
    } else if (mode == AHCI_ADDR_LBA28) {
        fis->device = (kernek_uint8)(ATA_DEVICE_LBA | ((lba >> 24) & 0x0F));
        fis->lba0 = (kernek_uint8)(lba & 0xFF);
        fis->lba1 = (kernek_uint8)((lba >> 8) & 0xFF);
        fis->lba2 = (kernek_uint8)((lba >> 16) & 0xFF);
    }

    fis->countl = (kernek_uint8)(count & 0xFF);
    fis->counth = (kernek_uint8)((count >> 8) & 0xFF);
}

/* Build the scatter/gather list for a virtually contiguous buffer, splitting
 * at page boundaries and merging physically adjacent pages. */
static kernek_int32 ahci_prdt_build(struct ahci_port *device, const kernek_uint8 *current,
                                    kernek_uint32 bytes, kernek_uint32 *out_count) {
    struct ahci_prdt_entry *prdt = device->command_table->prdt;
    kernek_uint32 entry_count = 0;
    kernek_uint32 last_bytes = 0;
    kernek_uint64 last_end = 0;

    while (bytes > 0) {
        kernek_uint32 chunk = AHCI_PAGE_SIZE - (kernek_uint32)((kernek_uint64)current & (AHCI_PAGE_SIZE - 1U));
        kernek_uint64 physical;

        if (chunk > bytes) {
            chunk = bytes;
        }

        physical = device->virtual_to_physical(current);
        if (physical == 0) {
            return AHCI_ERROR_DMA;
        }
        if (physical & 1U) {
            return AHCI_ERROR_ALIGN;
        }
        if (!device->host->supports_64bit_dma && ((physical + chunk - 1U) >> 32)) {
            return AHCI_ERROR_DMA;
        }

        if (entry_count > 0 && physical == last_end && last_bytes + chunk <= AHCI_PRD_MAX_BYTES) {
            last_bytes += chunk;
            prdt[entry_count - 1].dbc = last_bytes - 1U;
        } else {
            if (entry_count >= AHCI_PRDT_MAX) {
                return AHCI_ERROR_DMA;
            }
            prdt[entry_count].dba  = (kernek_uint32)(physical & 0xFFFFFFFFU);
            prdt[entry_count].dbau = (kernek_uint32)(physical >> 32);
            prdt[entry_count].rsv  = 0;
            prdt[entry_count].dbc  = chunk - 1U;
            last_bytes   = chunk;
            entry_count++;
        }

        last_end = physical + chunk;
        current   += chunk;
        bytes -= chunk;
    }

    *out_count = entry_count;
    return AHCI_OK;
}

/* ------------------------------------------------------------------ */
/* Command issue (slot 0, polled)                                      */
/* ------------------------------------------------------------------ */

static kernek_int32 ahci_issue(struct ahci_port *device, kernek_uint32 prdtl,
                               kernek_uint32 is_write, kernek_uint32 timeout_microseconds) {
    struct ahci_hba_port *p = device->registers;
    struct ahci_command_header *header = device->command_list;
    kernek_uint32 waited = 0;
    kernek_uint32 is;
    kernek_uint32 tfd;

    if (ahci_wait(device->host, &p->tfd, AHCI_TFD_BSY | AHCI_TFD_DRQ, 0,
                  AHCI_TIMEOUT_BUSY_MICROSECONDS) != AHCI_OK) {
        ahci_port_recover(device);
        return AHCI_ERROR_TIMEOUT;
    }

    header->flags = (kernek_uint16)(AHCI_COMMAND_CFL_H2D | (is_write ? AHCI_COMMAND_W : 0U));
    header->prdtl = (kernek_uint16)prdtl;
    header->prdbc = 0;

    p->serr = AHCI_ALL_ONES;
    p->is   = AHCI_ALL_ONES;

    kernek_memory_barrier();    /* table, FIS and data must be visible before CI */
    p->ci = 1U;

    for (;;) {
        if (p->is & AHCI_PXIS_FATAL) {
            break;
        }
        if (!(p->ci & 1U)) {
            break;
        }
        if (waited >= timeout_microseconds) {
            ahci_port_recover(device);
            return AHCI_ERROR_TIMEOUT;
        }
        ahci_delay(device->host, AHCI_POLL_STEP_MICROSECONDS);
        waited += AHCI_POLL_STEP_MICROSECONDS;
    }

    kernek_memory_barrier();    /* order data reads after completion */
    is  = p->is;
    tfd = p->tfd;

    if (is & AHCI_PXIS_FATAL) {
        ahci_port_recover(device);
        return (is & AHCI_PXIS_TFES) ? AHCI_ERROR_DEVICE : AHCI_ERROR_BUS;
    }
    if (tfd & (AHCI_TFD_ERR | AHCI_TFD_DF)) {
        ahci_port_recover(device);
        return AHCI_ERROR_DEVICE;
    }
    return AHCI_OK;
}

/* ------------------------------------------------------------------ */
/* IDENTIFY DEVICE                                                     */
/* ------------------------------------------------------------------ */

static kernek_int32 ahci_identify_parse(struct ahci_port *device, const kernek_uint16 *identify_data) {
    kernek_uint32 size = 512;
    kernek_uint32 i;
    kernek_int32 last;

    if (identify_data[0] & 0x8000U) {
        return AHCI_ERROR_UNSUPPORTED;                 /* ATAPI */
    }
    if (!(identify_data[49] & (1U << 8)) || !(identify_data[49] & (1U << 9))) {
        return AHCI_ERROR_UNSUPPORTED;                 /* needs DMA + LBA */
    }

    /* Word 83 is valid when bit 14 = 1 and bit 15 = 0. */
    if ((identify_data[83] & 0xC000U) == 0x4000U) {
        device->lba48     = (identify_data[83] & (1U << 10)) ? 1U : 0U;
        device->flush_ext = (identify_data[83] & (1U << 13)) ? 1U : 0U;
    }

    if (device->lba48) {
        device->sector_count = (kernek_uint64)identify_data[100]
                          | ((kernek_uint64)identify_data[101] << 16)
                          | ((kernek_uint64)identify_data[102] << 32)
                          | ((kernek_uint64)identify_data[103] << 48);
    } else {
        device->sector_count = (kernek_uint64)identify_data[60] | ((kernek_uint64)identify_data[61] << 16);
    }
    if (device->sector_count == 0) {
        return AHCI_ERROR_UNSUPPORTED;
    }

    /* Logical sector size: word 106 valid when bit 14 = 1, bit 15 = 0. */
    if ((identify_data[106] & 0xC000U) == 0x4000U && (identify_data[106] & (1U << 12))) {
        kernek_uint32 words = (kernek_uint32)identify_data[117] | ((kernek_uint32)identify_data[118] << 16);

        if (words != 256 && words != 512 && words != 1024 && words != 2048) {
            return AHCI_ERROR_UNSUPPORTED;
        }
        size = words * 2U;
    }
    device->sector_size = size;
    device->max_sectors_per_command = AHCI_MAX_XFER_BYTES / size;

    /* Model string: 20 words, each byte-swapped. */
    for (i = 0; i < 20; i++) {
        device->model[i * 2U]      = (char)(identify_data[27 + i] >> 8);
        device->model[i * 2U + 1U] = (char)(identify_data[27 + i] & 0xFFU);
    }
    device->model[AHCI_MODEL_LENGTH - 1] = '\0';
    for (last = AHCI_MODEL_LENGTH - 2; last >= 0 && device->model[last] == ' '; last--) {
        device->model[last] = '\0';
    }
    return AHCI_OK;
}

kernek_int32 ahci_identify(struct ahci_port *device) {
    struct ahci_command_table *table = device->command_table;
    kernek_uint16 *identify_data = (kernek_uint16 *)(device->dma_virtual + AHCI_OFFSET_IDENTIFY);
    kernek_uint64 physical = device->dma_physical + AHCI_OFFSET_IDENTIFY;
    kernek_int32 result;

    kernek_memory_zero(identify_data, 512);
    ahci_fis_setup(table, ATA_COMMAND_IDENTIFY, 0, 0, AHCI_ADDR_NONE);

    table->prdt[0].dba  = (kernek_uint32)(physical & 0xFFFFFFFFU);
    table->prdt[0].dbau = (kernek_uint32)(physical >> 32);
    table->prdt[0].rsv  = 0;
    table->prdt[0].dbc  = 512U - 1U;

    result = ahci_issue(device, 1, 0, AHCI_TIMEOUT_COMMAND_MICROSECONDS);
    if (result != AHCI_OK) {
        return result;
    }
    return ahci_identify_parse(device, identify_data);
}

/* ------------------------------------------------------------------ */
/* Read / write / flush                                                */
/* ------------------------------------------------------------------ */

static kernek_int32 ahci_rw_once(struct ahci_port *device, kernek_uint64 lba,
                                 kernek_uint32 count, const kernek_uint8 *buffer,
                                 kernek_uint32 is_write) {
    kernek_uint32 prdtl = 0;
    kernek_uint8 command;
    kernek_int32 result;

    if (device->lba48) {
        command = is_write ? ATA_COMMAND_WRITE_DMA_EXT : ATA_COMMAND_READ_DMA_EXT;
    } else {
        command = is_write ? ATA_COMMAND_WRITE_DMA : ATA_COMMAND_READ_DMA;
    }

    ahci_fis_setup(device->command_table, command, lba, count,
                   device->lba48 ? AHCI_ADDR_LBA48 : AHCI_ADDR_LBA28);

    result = ahci_prdt_build(device, buffer, count * device->sector_size, &prdtl);
    if (result != AHCI_OK) {
        return result;
    }
    return ahci_issue(device, prdtl, is_write, AHCI_TIMEOUT_COMMAND_MICROSECONDS);
}

static kernek_int32 ahci_rw(struct ahci_port *device, kernek_uint64 lba,
                            kernek_uint32 count, const void *buffer,
                            kernek_uint32 is_write) {
    const kernek_uint8 *current = (const kernek_uint8 *)buffer;

    if (!device || !device->online || !buffer || count == 0) {
        return AHCI_ERROR_PARAM;
    }
    if (lba >= device->sector_count || count > device->sector_count - lba) {
        return AHCI_ERROR_RANGE;
    }

    while (count > 0) {
        kernek_uint32 batch = (count > device->max_sectors_per_command) ? device->max_sectors_per_command : count;
        kernek_uint32 attempt;
        kernek_int32 result = AHCI_OK;

        for (attempt = 0; attempt < AHCI_IO_ATTEMPTS; attempt++) {
            result = ahci_rw_once(device, lba, batch, current, is_write);
            if (result == AHCI_OK) {
                break;
            }
            /* Only transient hardware failures are worth retrying. */
            if (result != AHCI_ERROR_TIMEOUT && result != AHCI_ERROR_DEVICE && result != AHCI_ERROR_BUS) {
                break;
            }
        }
        if (result != AHCI_OK) {
            return result;
        }

        lba   += batch;
        count -= batch;
        current   += (kernek_uint64)batch * device->sector_size;
    }
    return AHCI_OK;
}

kernek_int32 ahci_read_sectors(void *dev_ctx, kernek_uint64 lba,
                               kernek_uint32 count, void *buffer) {
    return ahci_rw((struct ahci_port *)dev_ctx, lba, count, buffer, 0);
}

kernek_int32 ahci_write_sectors(void *dev_ctx, kernek_uint64 lba,
                                kernek_uint32 count, const void *buffer) {
    return ahci_rw((struct ahci_port *)dev_ctx, lba, count, buffer, 1);
}

kernek_int32 ahci_flush(void *dev_ctx) {
    struct ahci_port *device = (struct ahci_port *)dev_ctx;

    if (!device || !device->online) {
        return AHCI_ERROR_PARAM;
    }

    ahci_fis_setup(device->command_table,
                   device->flush_ext ? ATA_COMMAND_FLUSH_EXT : ATA_COMMAND_FLUSH,
                   0, 0, AHCI_ADDR_NONE);
    return ahci_issue(device, 0, 0, AHCI_TIMEOUT_FLUSH_MICROSECONDS);
}
