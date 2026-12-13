// nvme_admin.h - Admin commands (internal to the driver).

#ifndef NVME_ADMIN_H
#define NVME_ADMIN_H

#include "nvme.h"

// DMA layout helpers: page indices inside the caller-provided region.
#define NVME_PG_ADMIN_SQ  0U
#define NVME_PG_ADMIN_CQ  1U
#define NVME_PG_IO_SQ     2U
#define NVME_PG_IO_CQ     3U
#define NVME_PG_PRP_LIST  4U
#define NVME_PG_SCRATCH   5U

static inline void *nvme_dma_virt(const nvme_dev_t *dev, kernek_uint32 page) {
    return (void *)((kernek_uint8 *)dev->dma.virt + page * NVME_PAGE_SIZE);
}

static inline kernek_uint64 nvme_dma_phys(const nvme_dev_t *dev, kernek_uint32 page) {
    return dev->dma.phys + (kernek_uint64)page * NVME_PAGE_SIZE;
}

// Identify (result lands in the scratch page).
kernek_int32 nvme_admin_identify(nvme_dev_t *dev, kernek_uint32 cns, kernek_uint32 nsid);

// Request 1 I/O SQ + 1 I/O CQ.
kernek_int32 nvme_admin_set_num_queues(nvme_dev_t *dev);

// Create the I/O completion queue, then the I/O submission queue bound to it.
kernek_int32 nvme_admin_create_io_queues(nvme_dev_t *dev);

#endif // NVME_ADMIN_H
