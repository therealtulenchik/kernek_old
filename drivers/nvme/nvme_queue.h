// nvme_queue.h - Submission/Completion queue pair management.
//
// The driver issues one command at a time per queue (synchronous, polled),
// so a queue can never fill up and no interrupts are needed.

#ifndef NVME_QUEUE_H
#define NVME_QUEUE_H

#include "nvme_regs.h"
#include "nvme_err.h"

typedef struct {
    volatile kernek_uint8  *sq;          // SQ memory (depth * 64 bytes)
    volatile nvme_cqe_t    *cq;          // CQ memory (depth * 16 bytes)
    volatile kernek_uint32 *sq_db;       // SQ tail doorbell
    volatile kernek_uint32 *cq_db;       // CQ head doorbell
    kernek_uint16 qid;
    kernek_uint16 depth;                 // entries (>= 2)
    kernek_uint16 sq_tail;
    kernek_uint16 cq_head;
    kernek_uint16 next_cid;
    kernek_uint8  phase;                 // expected phase tag of the next CQE
    kernek_uint8  failed;                // set after timeout/protocol error
    kernek_uint16 last_status;           // status field of the last completion (0 = ok)
    kernek_uint32 last_result;           // DW0 of the last completion
} nvme_queue_t;

// Prepare a queue pair. sq_mem/cq_mem must be zeroed, page-aligned DMA memory.
// Doorbell addresses follow CAP.DSTRD: SQ tail = 0x1000 + (2*qid) * stride,
// CQ head = 0x1000 + (2*qid + 1) * stride.
void nvme_queue_init(nvme_queue_t *q, kernek_uint16 qid, void *sq_mem, void *cq_mem,
                     kernek_uint16 depth, volatile kernek_uint8 *bar, kernek_uint32 db_stride);

// Submit one command and poll for its completion (at most `spins` iterations).
// Returns NVME_OK, NVME_ERR_TIMEOUT, NVME_ERR_CMD (see q->last_status) or
// NVME_ERR_PROTO. After TIMEOUT/PROTO the queue is marked failed and every
// further submit returns immediately; re-run nvme_init() to reset the controller.
kernek_int32 nvme_queue_submit(nvme_queue_t *q, const nvme_sqe_t *cmd, kernek_uint64 spins);

#endif // NVME_QUEUE_H
