#ifndef AHCI_PRIVATE_H
#define AHCI_PRIVATE_H

#include "ahci.h"

/* Layout of the per-port DMA region. */
#define AHCI_OFFSET_COMMAND_LIST       0x0000U     /* 1 KiB aligned, 32 headers */
#define AHCI_OFFSET_FIS            0x0400U     /* 256 B aligned, received FIS */
#define AHCI_OFFSET_COMMAND_TABLE      0x0500U     /* 128 B aligned, slot 0 table */
#define AHCI_OFFSET_IDENTIFY          0x0800U     /* IDENTIFY DEVICE data (512 B) */

_Static_assert(AHCI_OFFSET_COMMAND_TABLE + sizeof(struct ahci_command_table) <= AHCI_OFFSET_IDENTIFY,
               "command table overlaps identify buffer");
_Static_assert(AHCI_OFFSET_IDENTIFY + 512U <= AHCI_DMA_SIZE, "identify buffer outside DMA region");

/* Timeouts, in microseconds. */
#define AHCI_POLL_STEP_MICROSECONDS       10U
#define AHCI_TIMEOUT_ENGINE_MICROSECONDS       500000U     /* CR / FR to clear */
#define AHCI_TIMEOUT_HANDOFF_MICROSECONDS      1000000U    /* BIOS releases ownership */
#define AHCI_TIMEOUT_HANDOFF_BB_MICROSECONDS   2000000U    /* BIOS busy cleanup */
#define AHCI_TIMEOUT_ICC_MICROSECONDS          10000U
#define AHCI_TIMEOUT_DETECT_MICROSECONDS       200000U     /* give up on DET == 0 after this */
#define AHCI_TIMEOUT_LINK_MICROSECONDS         1000000U    /* PHY communication */
#define AHCI_TIMEOUT_READY_MICROSECONDS        10000000U   /* BSY/DRQ clear after link-up */
#define AHCI_TIMEOUT_BUSY_MICROSECONDS         1000000U    /* idle check before issuing */
#define AHCI_TIMEOUT_COMMAND_MICROSECONDS          30000000U   /* data / identify command */
#define AHCI_TIMEOUT_FLUSH_MICROSECONDS        30000000U
#define AHCI_COMRESET_MICROSECONDS        2000U       /* spec: hold >= 1 ms */

/* Used only when the caller supplies no delay callback. */
#define AHCI_FALLBACK_SPINS_PER_MICROSECOND  100U

/* Transfer limits */
#define AHCI_MAX_XFER_BYTES     65536U
#define AHCI_IO_ATTEMPTS        3U

/* Helpers implemented in ahci.c */
void         ahci_delay(struct ahci_host *host, kernek_uint32 microseconds);
kernek_int32 ahci_wait(struct ahci_host *host, volatile kernek_uint32 *reg,
                       kernek_uint32 mask, kernek_uint32 value,
                       kernek_uint32 timeout_microseconds);
void         ahci_port_recover(struct ahci_port *device);

/* Implemented in ahci_cmd.c */
kernek_int32 ahci_identify(struct ahci_port *device);

#endif
