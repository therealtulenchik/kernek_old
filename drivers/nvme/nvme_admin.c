// nvme_admin.c - Admin commands: Identify, Set Features, Create I/O queues.

#include "nvme_admin.h"
#include "nvme_internal.h"

kernek_int32 nvme_admin_identify(nvme_dev_t *dev, kernek_uint32 cns, kernek_uint32 nsid) {
    nvme_sqe_t cmd;
    nvme_memzero(&cmd, sizeof(cmd));

    cmd.opcode = NVME_ADMIN_IDENTIFY;
    cmd.nsid   = nsid;
    cmd.prp1   = nvme_dma_phys(dev, NVME_PG_SCRATCH);   // 4096-byte result, one page
    cmd.cdw10  = cns;

    return nvme_queue_submit(&dev->admin_q, &cmd, NVME_CMD_SPINS);
}

kernek_int32 nvme_admin_set_num_queues(nvme_dev_t *dev) {
    nvme_sqe_t cmd;
    nvme_memzero(&cmd, sizeof(cmd));

    cmd.opcode = NVME_ADMIN_SET_FEATURES;
    cmd.cdw10  = NVME_FEAT_NUM_QUEUES;
    cmd.cdw11  = 0;   // NSQR = 0, NCQR = 0 (0-based: one SQ and one CQ)

    return nvme_queue_submit(&dev->admin_q, &cmd, NVME_CMD_SPINS);
}

kernek_int32 nvme_admin_create_io_queues(nvme_dev_t *dev) {
    nvme_sqe_t cmd;
    kernek_int32 rc;
    kernek_uint32 size_qid = ((kernek_uint32)(dev->io_q.depth - 1U) << 16) | dev->io_q.qid;

    // Completion queue first: the SQ refers to it.
    nvme_memzero(&cmd, sizeof(cmd));
    cmd.opcode = NVME_ADMIN_CREATE_IOCQ;
    cmd.prp1   = nvme_dma_phys(dev, NVME_PG_IO_CQ);
    cmd.cdw10  = size_qid;          // QSIZE (0-based) | QID
    cmd.cdw11  = 1U;                // PC = 1 (contiguous), IEN = 0 (polled), IV = 0
    rc = nvme_queue_submit(&dev->admin_q, &cmd, NVME_CMD_SPINS);
    if (rc != NVME_OK) return rc;

    nvme_memzero(&cmd, sizeof(cmd));
    cmd.opcode = NVME_ADMIN_CREATE_IOSQ;
    cmd.prp1   = nvme_dma_phys(dev, NVME_PG_IO_SQ);
    cmd.cdw10  = size_qid;                                  // QSIZE | QID
    cmd.cdw11  = ((kernek_uint32)dev->io_q.qid << 16) | 1U; // CQID | QPRIO = 0 | PC = 1
    return nvme_queue_submit(&dev->admin_q, &cmd, NVME_CMD_SPINS);
}
