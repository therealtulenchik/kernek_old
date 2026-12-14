#ifndef AHCI_H
#define AHCI_H

#include <kernek_types.h>
#include "ahci_registers.h"

/* Return codes */
#define AHCI_OK                  0
#define AHCI_ERROR_PARAM          (-1)  /* bad argument / port not initialised */
#define AHCI_ERROR_NODEV          (-2)  /* nothing attached, or link never came up */
#define AHCI_ERROR_UNSUPPORTED    (-3)  /* ATAPI, port multiplier, no DMA/LBA, ... */
#define AHCI_ERROR_TIMEOUT        (-4)  /* HBA or device did not respond in time */
#define AHCI_ERROR_DEVICE         (-5)  /* device reported an error (task file) */
#define AHCI_ERROR_BUS            (-6)  /* host bus / interface fatal error */
#define AHCI_ERROR_RANGE          (-7)  /* LBA range outside the device */
#define AHCI_ERROR_DMA            (-8)  /* unmapped buffer or address HBA cannot reach */
#define AHCI_ERROR_ALIGN          (-9)  /* buffer not 2-byte aligned */

/* Per-port DMA region the caller must provide:
 *  - AHCI_DMA_SIZE bytes, AHCI_DMA_ALIGN aligned (virtual and physical)
 *  - physically contiguous
 *  - uncached / coherent with the HBA on non-x86 targets
 *  - below 4 GiB unless the HBA reports 64-bit addressing (CAP.S64A)
 */
#define AHCI_DMA_SIZE            4096U
#define AHCI_DMA_ALIGN           4096U

#define AHCI_PAGE_SIZE           4096U
#define AHCI_MODEL_LENGTH           41

/* Virtual -> physical translation. Must return 0 for an unmapped address. */
typedef kernek_uint64 (*ahci_virtual_to_physical_function)(const void *virtual);

/* Optional microsecond delay. If NULL, a crude pause-loop is used. A real
 * timer-backed callback is strongly recommended for reliable timeouts. */
typedef void (*ahci_delay_function)(kernek_uint32 microseconds);

struct ahci_host {
    struct ahci_hba *hba;
    ahci_delay_function    delay_microseconds;
    kernek_uint32    cap;
    kernek_uint32    ports_implemented;   /* bitmask of implemented ports (PI) */
    kernek_uint32    slot_count;
    kernek_uint32    supports_64bit_dma;        /* HBA supports 64-bit DMA addresses */
};

struct ahci_port {
    struct ahci_host       *host;
    struct ahci_hba_port   *registers;
    kernek_uint32           port_no;
    kernek_uint32           online;

    kernek_uint8           *dma_virtual;
    kernek_uint64           dma_physical;
    struct ahci_command_header *command_list;    /* slot 0 is the only slot used */
    struct ahci_command_table  *command_table;
    ahci_virtual_to_physical_function             virtual_to_physical;

    kernek_uint64           sector_count;
    kernek_uint32           sector_size;
    kernek_uint32           max_sectors_per_command;
    kernek_uint32           lba48;
    kernek_uint32           flush_ext;
    char                    model[AHCI_MODEL_LENGTH];
};

/* Take over the controller (BIOS/OS handoff, AHCI mode, interrupts off). */
kernek_int32 ahci_host_init(struct ahci_host *host, struct ahci_hba *hba,
                            ahci_delay_function delay_microseconds);

/* Bring up one port and identify the attached disk. Returns AHCI_ERROR_NODEV
 * for empty ports, so callers can simply loop over host->ports_implemented. */
kernek_int32 ahci_port_init(struct ahci_port *device, struct ahci_host *host,
                            kernek_uint32 port_no, void *dma_virtual,
                            kernek_uint64 dma_physical, ahci_virtual_to_physical_function virtual_to_physical);

/* Flush the drive cache and stop the port. */
void ahci_port_shutdown(struct ahci_port *device);

/* Block device callbacks: dev_ctx is a struct ahci_port *. */
kernek_int32 ahci_read_sectors(void *dev_ctx, kernek_uint64 lba,
                               kernek_uint32 count, void *buffer);
kernek_int32 ahci_write_sectors(void *dev_ctx, kernek_uint64 lba,
                                kernek_uint32 count, const void *buffer);
kernek_int32 ahci_flush(void *dev_ctx);

#endif
