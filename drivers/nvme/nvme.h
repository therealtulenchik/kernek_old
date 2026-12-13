// nvme.h - Okunek NVMe driver: public API and device context.
//
// Freestanding, polled, single-namespace, zero dynamic allocation.
//
// File map:
//   nvme_regs.h      hardware registers / opcodes / packed structures
//   nvme_err.h       return codes
//   nvme_queue.*     SQ/CQ pair: submit + poll, phase tag, doorbells
//   nvme_admin.*     admin commands: Identify, Set Features, Create IO queues
//   nvme_ctrl.c      reset/enable sequence, nvme_init(), nvme_shutdown()
//   nvme_io.c        block read/write (PRP1/PRP2/PRP list), flush, 512B API

#ifndef NVME_H
#define NVME_H

#include <kernek_types.h>
#include "nvme_regs.h"
#include "nvme_err.h"
#include "nvme_queue.h"

// Queue depth used for the admin queue and the single I/O queue pair.
// Must fit in one page of SQ memory (page / 64 B = 64 entries).
#define NVME_QUEUE_DEPTH     16U

// ---------------------------------------------------------------------------
// Tunable bounded-polling limits (iterations of a CPU pause, no timer needed).
// A pause is roughly 10-140 cycles depending on the CPU: tune for your boards.
// ---------------------------------------------------------------------------
#define NVME_SPINS_PER_TO_UNIT  20000000ULL   // per CAP.TO unit (500 ms)
#define NVME_CMD_SPINS          200000000ULL  // per admin/I-O command
#define NVME_SHUTDOWN_SPINS     200000000ULL

// ---------------------------------------------------------------------------
// Caller-provided DMA memory.
// ONE physically contiguous, 4 KiB-aligned region of NVME_DMA_PAGES pages,
// described by both its virtual and physical address. Layout (page index):
//   0 Admin SQ | 1 Admin CQ | 2 I/O SQ | 3 I/O CQ | 4 PRP list | 5 Scratch
// Scratch holds Identify data during init and is the bounce page afterwards.
// The memory must be mapped so device DMA is coherent with CPU accesses
// (normal write-back on x86; uncached or cache-maintained on other arches).
// ---------------------------------------------------------------------------
#define NVME_DMA_PAGES       6U
#define NVME_DMA_SIZE        (NVME_DMA_PAGES * NVME_PAGE_SIZE)

typedef struct {
    void          *virt;   // 4 KiB-aligned
    kernek_uint64  phys;   // 4 KiB-aligned
} nvme_dma_t;

// Virtual-to-physical translation callback. Return 0 on failure.
// It is called per page of the caller's I/O buffers, so buffers need not be
// physically contiguous.
typedef kernek_uint64 (*nvme_virt_to_phys_fn)(void *virt_addr);

// ---------------------------------------------------------------------------
// Device context (allocate it statically; the driver never allocates).
// ---------------------------------------------------------------------------
typedef struct {
    volatile kernek_uint8 *bar;          // BAR0 (mapped uncached)
    nvme_virt_to_phys_fn   virt_to_phys;
    nvme_dma_t             dma;
    kernek_uint32          db_stride;    // doorbell stride in bytes
    kernek_uint64          ready_spins;  // CSTS.RDY wait limit (from CAP.TO)
    nvme_queue_t           admin_q;
    nvme_queue_t           io_q;

    kernek_uint32          nsid;         // active namespace (1)
    kernek_uint64          ns_blocks;    // namespace size in device blocks
    kernek_uint32          block_size;   // device block size in bytes (512..4096)
    kernek_uint32          block_shift;  // log2(block_size)
    kernek_uint32          max_xfer;     // max bytes per command (MDTS, <= 2 MiB)
    kernek_uint8           initialized;
} nvme_dev_t;

// ---------------------------------------------------------------------------
// Lifecycle
// ---------------------------------------------------------------------------
// Reset the controller, set up admin + I/O queues, identify namespace 1.
// bar0 must be the mapped (uncached) BAR0 base. PCI bus mastering and memory
// space must already be enabled by the caller.
kernek_int32 nvme_init(nvme_dev_t *dev, void *bar0, const nvme_dma_t *dma,
                       nvme_virt_to_phys_fn v2p);

// Flush and request a normal shutdown (CC.SHN). The device must be
// re-initialised with nvme_init() before further use.
kernek_int32 nvme_shutdown(nvme_dev_t *dev);

// ---------------------------------------------------------------------------
// Block I/O - 512-byte sectors, drop-in for filesystem callbacks
// (return 0 on success, negative NVME_ERR_* on failure).
// Buffers must be 4-byte aligned. Works on 512 B, 1 KiB, 2 KiB and 4 KiB
// native devices (sub-block accesses use a bounce page).
// ---------------------------------------------------------------------------
kernek_int32 nvme_read_sectors(void *dev_ctx, kernek_uint64 lba, kernek_uint32 count, void *buffer);
kernek_int32 nvme_write_sectors(void *dev_ctx, kernek_uint64 lba, kernek_uint32 count, const void *buffer);
kernek_int32 nvme_flush(void *dev_ctx);

// Total size in 512-byte sectors (0 if not initialised).
kernek_uint64 nvme_sector_count(const nvme_dev_t *dev);

#endif // NVME_H
