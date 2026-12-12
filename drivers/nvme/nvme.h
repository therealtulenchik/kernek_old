// WRITTEN BY AI!!!

#ifndef NVME_H
#define NVME_H

#include <kernek_types.h>

#define NVME_PAGE_SIZE         4096
#define NVME_SECTOR_SIZE       512
#define NVME_QUEUE_DEPTH       16

// Controller Configuration (CC) register bits
#define NVME_CC_EN             (1U << 0)
#define NVME_CC_CSS_NVM        (0U << 4)
#define NVME_CC_MPS_4K         (0U << 7)  // 2^(12 + 0) = 4096 bytes
#define NVME_CC_AMS_RR         (0U << 11) // Round Robin
#define NVME_CC_SHN_NONE       (0U << 14)
#define NVME_CC_IOSQES_64      (6U << 16) // 2^6 = 64 bytes per SQ entry
#define NVME_CC_IOCQES_16      (4U << 20) // 2^4 = 16 bytes per CQ entry

// Controller Status (CSTS) register bits
#define NVME_CSTS_RDY          (1U << 0)
#define NVME_CSTS_CFS          (1U << 1)  // Controller Fatal Status

// Admin Opcodes
#define NVME_ADMIN_CREATE_IOSQ 0x01
#define NVME_ADMIN_CREATE_IOCQ 0x05
#define NVME_ADMIN_IDENTIFY    0x06

// NVM I/O Opcodes
#define NVME_CMD_WRITE         0x01
#define NVME_CMD_READ          0x02

// Virtual-to-Physical address translation callback
typedef kernek_uint64 (*nvme_virt_to_phys_fn)(void *virt_addr);

// NVMe Controller MMIO Registers (BAR0)
typedef volatile struct {
    kernek_uint64 cap;     // 0x00: Controller Capabilities
    kernek_uint32 vs;      // 0x08: Version
    kernek_uint32 intms;   // 0x0C: Interrupt Mask Set
    kernek_uint32 intmc;   // 0x10: Interrupt Mask Clear
    kernek_uint32 cc;      // 0x14: Controller Configuration
    kernek_uint32 rsv0;    // 0x18: Reserved
    kernek_uint32 csts;    // 0x1C: Controller Status
    kernek_uint32 nssr;    // 0x20: NVM Subsystem Reset
    kernek_uint32 aqa;     // 0x24: Admin Queue Attributes
    kernek_uint64 asq;     // 0x28: Admin Submission Queue Base Address
    kernek_uint64 acq;     // 0x30: Admin Completion Queue Base Address
} __attribute__((packed)) nvme_regs_t;

// Submission Queue Entry (64 bytes)
typedef struct {
    kernek_uint8  opcode;
    kernek_uint8  flags;
    kernek_uint16 cid;     // Command Identifier
    kernek_uint32 nsid;    // Namespace ID
    kernek_uint64 rsv0;
    kernek_uint64 mptr;    // Metadata Pointer
    kernek_uint64 prp1;    // Physical Region Page 1
    kernek_uint64 prp2;    // Physical Region Page 2
    kernek_uint32 cdw10;
    kernek_uint32 cdw11;
    kernek_uint32 cdw12;
    kernek_uint32 cdw13;
    kernek_uint32 cdw14;
    kernek_uint32 cdw15;
} __attribute__((packed)) nvme_sq_entry_t;

// Completion Queue Entry (16 bytes)
typedef struct {
    kernek_uint32 dw0;     // Command-specific result
    kernek_uint32 rsv0;
    kernek_uint16 sq_head; // SQ Head Pointer
    kernek_uint16 sq_id;   // SQ Identifier
    kernek_uint16 cid;     // Command Identifier
    kernek_uint16 status;  // Status Field (bit 0 = Phase Tag, bits 1..15 = Status)
} __attribute__((packed)) nvme_cq_entry_t;

// Queue pair state
typedef struct {
    nvme_sq_entry_t        *sq;
    nvme_cq_entry_t        *cq;
    volatile kernek_uint32 *sq_doorbell;
    volatile kernek_uint32 *cq_doorbell;
    kernek_uint16           depth;
    kernek_uint16           sq_tail;
    kernek_uint16           cq_head;
    kernek_uint8            cq_phase;
    kernek_uint16           next_cid;
} nvme_queue_t;

// NVMe Controller device context
typedef struct {
    nvme_regs_t          *regs;
    kernek_uint32         db_stride; // Doorbell stride in bytes
    nvme_queue_t          admin_q;
    nvme_queue_t          io_q;
    kernek_uint32         nsid;      // Active Namespace ID (usually 1)
    nvme_virt_to_phys_fn  virt_to_phys;
} nvme_dev_t;

// Public driver API
// dma_mem_virt must be at least 20KB (5 pages) physically contiguous and 4KB-aligned
kernek_int32 nvme_init(nvme_dev_t *dev, nvme_regs_t *bar0_regs, void *dma_mem_virt, kernek_uint64 dma_mem_phys, nvme_virt_to_phys_fn v2p_fn);
kernek_int32 nvme_read_sectors(void *dev_ctx, kernek_uint64 lba, kernek_uint32 count, void *buffer);
kernek_int32 nvme_write_sectors(void *dev_ctx, kernek_uint64 lba, kernek_uint32 count, const void *buffer);

#endif