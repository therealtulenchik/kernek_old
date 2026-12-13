// nvme_queue.c - Queue pair setup and synchronous submit/poll.

#include "nvme_queue.h"
#include "nvme_internal.h"

void nvme_queue_init(nvme_queue_t *q, kernek_uint16 qid, void *sq_mem, void *cq_mem,
                     kernek_uint16 depth, volatile kernek_uint8 *bar, kernek_uint32 db_stride) {
    nvme_memzero(q, sizeof(*q));

    q->sq    = (volatile kernek_uint8 *)sq_mem;
    q->cq    = (volatile nvme_cqe_t *)cq_mem;
    q->qid   = qid;
    q->depth = depth;
    q->phase = 1;   // Queue memory is zeroed, so the first valid CQE has phase = 1

    q->sq_db = (volatile kernek_uint32 *)(bar + NVME_REG_DOORBELLS + (2U * qid)      * db_stride);
    q->cq_db = (volatile kernek_uint32 *)(bar + NVME_REG_DOORBELLS + (2U * qid + 1U) * db_stride);
}

kernek_int32 nvme_queue_submit(nvme_queue_t *q, const nvme_sqe_t *cmd, kernek_uint64 spins) {
    if (q->failed) return NVME_ERR_PROTO;

    // 1. Copy the command into the next SQ slot, stamping our own CID.
    nvme_sqe_t local = *cmd;
    kernek_uint16 cid = q->next_cid++;
    local.cid = cid;
    nvme_memcpy((void *)(q->sq + (kernek_uint32)q->sq_tail * sizeof(nvme_sqe_t)),
                &local, sizeof(nvme_sqe_t));

    q->sq_tail++;
    if (q->sq_tail >= q->depth) q->sq_tail = 0;

    // 2. Make the SQE (and any PRP list written earlier) visible to the device
    //    BEFORE the doorbell write that tells it to fetch them.
    NVME_MB();
    *q->sq_db = q->sq_tail;

    // 3. Poll the CQ head slot until its phase tag matches the expected phase.
    volatile nvme_cqe_t *cqe = &q->cq[q->cq_head];
    kernek_uint16 status = 0;
    kernek_uint8  done   = 0;

    while (spins--) {
        status = cqe->status;
        if (NVME_CQE_PHASE(status) == q->phase) { done = 1; break; }
        NVME_CPU_RELAX();
    }
    if (!done) {
        q->failed = 1;
        return NVME_ERR_TIMEOUT;
    }

    // 4. Phase tag seen: only now read the remaining CQE fields.
    NVME_RMB();
    kernek_uint16 got_cid = cqe->cid;
    q->last_result = cqe->result;
    q->last_status = NVME_CQE_STATUS(status);

    // 5. Consume the entry: advance head, flip the expected phase on wrap,
    //    then tell the controller via the CQ head doorbell.
    q->cq_head++;
    if (q->cq_head >= q->depth) {
        q->cq_head = 0;
        q->phase ^= 1U;
    }
    NVME_MB();
    *q->cq_db = q->cq_head;

    if (got_cid != cid) {          // Only one command is ever in flight
        q->failed = 1;
        return NVME_ERR_PROTO;
    }
    return (q->last_status == 0) ? NVME_OK : NVME_ERR_CMD;
}
