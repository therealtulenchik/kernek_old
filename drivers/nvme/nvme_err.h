// nvme_err.h - Driver return codes.
// Every driver function returns NVME_OK (0) on success or a negative code.

#ifndef NVME_ERR_H
#define NVME_ERR_H

#define NVME_OK                0
#define NVME_ERR_PARAM        (-1)  // Bad argument / out-of-range LBA
#define NVME_ERR_TIMEOUT      (-2)  // Bounded poll expired (queue is then marked failed)
#define NVME_ERR_FATAL        (-3)  // CSTS.CFS (controller fatal status)
#define NVME_ERR_UNSUPPORTED  (-4)  // Controller/namespace feature we don't support
#define NVME_ERR_CMD          (-5)  // Controller completed command with an error status
#define NVME_ERR_ADDR         (-6)  // Virt->phys failed or buffer not usable for DMA
#define NVME_ERR_PROTO        (-7)  // Unexpected completion (CID mismatch) / queue failed

#endif // NVME_ERR_H
