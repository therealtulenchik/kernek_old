// nvme_regs.h - NVMe hardware definitions (registers, opcodes, packed structs).
// Pure constants and layouts: no driver state and no code in this file.

#ifndef NVME_REGS_H
#define NVME_REGS_H

#include <kernek_types.h>

// ---------------------------------------------------------------------------
// Memory page size used by the controller (CC.MPS = 0 -> 4 KiB).
// This is the *controller* page size, independent of the OS page size.
// ---------------------------------------------------------------------------
#define NVME_PAGE_SIZE   4096U
#define NVME_PAGE_MASK   (NVME_PAGE_SIZE - 1U)

// Logical sector size exposed to filesystems by nvme_read/write_sectors().
#define NVME_SECTOR_SIZE 512U

// ---------------------------------------------------------------------------
// Controller registers (BAR0 byte offsets).
// Registers are accessed with 32-bit loads/stores only; the 64-bit registers
// (CAP, ASQ, ACQ) are accessed as two dwords, low dword first.
// ---------------------------------------------------------------------------
#define NVME_REG_CAP        0x00U   // 64-bit Controller Capabilities
#define NVME_REG_VS         0x08U
#define NVME_REG_INTMS      0x0CU   // Interrupt Mask Set
#define NVME_REG_INTMC      0x10U   // Interrupt Mask Clear
#define NVME_REG_CC         0x14U   // Controller Configuration
#define NVME_REG_CSTS       0x1CU   // Controller Status
#define NVME_REG_AQA        0x24U   // Admin Queue Attributes
#define NVME_REG_ASQ        0x28U   // 64-bit Admin SQ base
#define NVME_REG_ACQ        0x30U   // 64-bit Admin CQ base
#define NVME_REG_DOORBELLS  0x1000U // First doorbell

// CAP, low dword (CAP bits 31:0)
#define NVME_CAP_MQES(lo)     ((kernek_uint32)((lo) & 0xFFFFU))        // max queue entries - 1
#define NVME_CAP_TO(lo)       ((kernek_uint32)(((lo) >> 24) & 0xFFU))  // ready timeout, 500 ms units
// CAP, high dword (CAP bits 63:32)
#define NVME_CAP_DSTRD(hi)    ((kernek_uint32)((hi) & 0xFU))           // doorbell stride = 4 << DSTRD
#define NVME_CAP_CSS_NVM(hi)  ((kernek_uint32)(((hi) >> 5) & 1U))      // CAP bit 37: NVM command set
#define NVME_CAP_MPSMIN(hi)   ((kernek_uint32)(((hi) >> 16) & 0xFU))   // min page = 4K << MPSMIN

// Controller Configuration (CC)
#define NVME_CC_EN            (1U << 0)
#define NVME_CC_CSS_NVM       (0U << 4)
#define NVME_CC_MPS_4K        (0U << 7)
#define NVME_CC_AMS_RR        (0U << 11)
#define NVME_CC_SHN_MASK      (3U << 14)
#define NVME_CC_SHN_NORMAL    (1U << 14)
#define NVME_CC_IOSQES_64     (6U << 16)   // 2^6 = 64-byte SQ entries
#define NVME_CC_IOCQES_16     (4U << 20)   // 2^4 = 16-byte CQ entries

// Controller Status (CSTS)
#define NVME_CSTS_RDY         (1U << 0)
#define NVME_CSTS_CFS         (1U << 1)
#define NVME_CSTS_SHST_MASK   (3U << 2)
#define NVME_CSTS_SHST_DONE   (2U << 2)    // shutdown processing complete

// ---------------------------------------------------------------------------
// Opcodes and identifiers
// ---------------------------------------------------------------------------
#define NVME_ADMIN_CREATE_IOSQ  0x01U
#define NVME_ADMIN_CREATE_IOCQ  0x05U
#define NVME_ADMIN_IDENTIFY     0x06U
#define NVME_ADMIN_SET_FEATURES 0x09U

#define NVME_CMD_FLUSH          0x00U
#define NVME_CMD_WRITE          0x01U
#define NVME_CMD_READ           0x02U

#define NVME_IDENTIFY_NS        0x00U   // CNS values
#define NVME_IDENTIFY_CTRL      0x01U

#define NVME_FEAT_NUM_QUEUES    0x07U

// ---------------------------------------------------------------------------
// Completion status field helpers (CQE bits 31:16 of DW3)
//   bit 0 = phase tag, bits 8:1 = status code, bits 11:9 = status code type
// ---------------------------------------------------------------------------
#define NVME_CQE_PHASE(st)    ((kernek_uint8)((st) & 1U))
#define NVME_CQE_STATUS(st)   ((kernek_uint16)((st) >> 1))   // 0 == success

// ---------------------------------------------------------------------------
// Submission Queue Entry (64 bytes)
// ---------------------------------------------------------------------------
typedef struct {
    kernek_uint8  opcode;
    kernek_uint8  flags;     // FUSE / PSDT: always 0 (PRP transfers)
    kernek_uint16 cid;       // Command identifier
    kernek_uint32 nsid;
    kernek_uint64 rsvd;      // CDW2-3
    kernek_uint64 mptr;      // Metadata pointer (unused)
    kernek_uint64 prp1;
    kernek_uint64 prp2;
    kernek_uint32 cdw10;
    kernek_uint32 cdw11;
    kernek_uint32 cdw12;
    kernek_uint32 cdw13;
    kernek_uint32 cdw14;
    kernek_uint32 cdw15;
} __attribute__((packed)) nvme_sqe_t;

// ---------------------------------------------------------------------------
// Completion Queue Entry (16 bytes)
// ---------------------------------------------------------------------------
typedef struct {
    kernek_uint32 result;    // DW0: command specific
    kernek_uint32 rsvd;
    kernek_uint16 sq_head;
    kernek_uint16 sq_id;
    kernek_uint16 cid;
    kernek_uint16 status;    // bit 0 phase tag, bits 15:1 status
} __attribute__((packed)) nvme_cqe_t;

// ---------------------------------------------------------------------------
// Identify Controller (CNS 01h) - only the fields we use, padded to 4096 B
// ---------------------------------------------------------------------------
typedef struct {
    kernek_uint16 vid;
    kernek_uint16 ssvid;
    kernek_uint8  sn[20];
    kernek_uint8  mn[40];
    kernek_uint8  fr[8];
    kernek_uint8  rab;
    kernek_uint8  ieee[3];
    kernek_uint8  cmic;
    kernek_uint8  mdts;      // max transfer = 2^MDTS * min page size (0 = no limit)
    kernek_uint16 cntlid;
    kernek_uint32 ver;
    kernek_uint8  rsvd1[432];
    kernek_uint32 nn;        // number of namespaces (offset 516)
    kernek_uint8  rsvd2[3576];
} __attribute__((packed)) nvme_id_ctrl_t;

// ---------------------------------------------------------------------------
// Identify Namespace (CNS 00h) - padded to 4096 B
// ---------------------------------------------------------------------------
typedef struct {
    kernek_uint16 ms;        // metadata bytes per block
    kernek_uint8  lbads;     // log2(block data size)
    kernek_uint8  rp;
} __attribute__((packed)) nvme_lbaf_t;

typedef struct {
    kernek_uint64 nsze;      // namespace size in logical blocks
    kernek_uint64 ncap;
    kernek_uint64 nuse;
    kernek_uint8  nsfeat;
    kernek_uint8  nlbaf;     // number of LBA formats - 1
    kernek_uint8  flbas;     // bits 3:0 = index of the formatted LBA format
    kernek_uint8  rsvd1[101];
    nvme_lbaf_t   lbaf[16];  // offset 128
    kernek_uint8  rsvd2[3904];
} __attribute__((packed)) nvme_id_ns_t;

// Hardware layout checks: a wrong size here silently corrupts every command.
_Static_assert(sizeof(nvme_sqe_t)     == 64,   "SQE must be 64 bytes");
_Static_assert(sizeof(nvme_cqe_t)     == 16,   "CQE must be 16 bytes");
_Static_assert(sizeof(nvme_id_ctrl_t) == 4096, "Identify Controller must be 4096 bytes");
_Static_assert(sizeof(nvme_id_ns_t)   == 4096, "Identify Namespace must be 4096 bytes");
_Static_assert(__builtin_offsetof(nvme_sqe_t, prp1)    == 24,  "SQE.prp1 offset");
_Static_assert(__builtin_offsetof(nvme_sqe_t, cdw10)   == 40,  "SQE.cdw10 offset");
_Static_assert(__builtin_offsetof(nvme_cqe_t, status)  == 14,  "CQE.status offset");
_Static_assert(__builtin_offsetof(nvme_id_ctrl_t, mdts) == 77, "ID_CTRL.mdts offset");
_Static_assert(__builtin_offsetof(nvme_id_ctrl_t, nn)  == 516, "ID_CTRL.nn offset");
_Static_assert(__builtin_offsetof(nvme_id_ns_t, flbas) == 26,  "ID_NS.flbas offset");
_Static_assert(__builtin_offsetof(nvme_id_ns_t, lbaf)  == 128, "ID_NS.lbaf offset");

#endif // NVME_REGS_H
