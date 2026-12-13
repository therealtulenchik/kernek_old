// nvme_ctrl.c - Controller bring-up: reset, enable, identify, queue creation.

#include "nvme_admin.h"
#include "nvme_internal.h"

// Wait (bounded) until CSTS.RDY == want. Aborts early on CSTS.CFS when enabling.
static kernek_int32 nvme_wait_ready(nvme_dev_t *dev, kernek_uint32 want) {
    kernek_uint64 spins = dev->ready_spins;

    while (spins--) {
        kernek_uint32 csts = nvme_rd32(dev->bar, NVME_REG_CSTS);
        if (((csts & NVME_CSTS_RDY) ? 1U : 0U) == want) return NVME_OK;
        if (want && (csts & NVME_CSTS_CFS)) return NVME_ERR_FATAL;
        NVME_CPU_RELAX();
    }
    return NVME_ERR_TIMEOUT;
}

// Read Identify Namespace data from the scratch page and fill the dev fields.
static kernek_int32 nvme_parse_namespace(nvme_dev_t *dev) {
    const nvme_id_ns_t *ns = (const nvme_id_ns_t *)nvme_dma_virt(dev, NVME_PG_SCRATCH);
    NVME_RMB();

    if (ns->nsze == 0) return NVME_ERR_UNSUPPORTED;     // inactive namespace

    kernek_uint32 idx = ns->flbas & 0x0FU;              // formatted LBA format (low 4 bits)
    kernek_uint32 lbads = ns->lbaf[idx].lbads;

    if (lbads < 9U || lbads > 12U) return NVME_ERR_UNSUPPORTED;   // 512 B .. 4 KiB only
    if (ns->lbaf[idx].ms != 0)     return NVME_ERR_UNSUPPORTED;   // no per-block metadata

    dev->ns_blocks   = ns->nsze;
    dev->block_shift = lbads;
    dev->block_size  = 1U << lbads;
    return NVME_OK;
}

kernek_int32 nvme_init(nvme_dev_t *dev, void *bar0, const nvme_dma_t *dma,
                       nvme_virt_to_phys_fn v2p) {
    kernek_int32 rc;

    if (!dev || !bar0 || !dma || !dma->virt || !v2p) return NVME_ERR_PARAM;
    if (dma->phys == 0 || (dma->phys & NVME_PAGE_MASK)) return NVME_ERR_PARAM;

    nvme_memzero(dev, sizeof(*dev));
    dev->bar          = (volatile kernek_uint8 *)bar0;
    dev->virt_to_phys = v2p;
    dev->dma          = *dma;

    // ---- Capabilities ------------------------------------------------------
    kernek_uint32 cap_lo = nvme_rd32(dev->bar, NVME_REG_CAP);
    kernek_uint32 cap_hi = nvme_rd32(dev->bar, NVME_REG_CAP + 4U);

    if (!NVME_CAP_CSS_NVM(cap_hi))      return NVME_ERR_UNSUPPORTED; // no NVM command set
    if (NVME_CAP_MPSMIN(cap_hi) != 0)   return NVME_ERR_UNSUPPORTED; // needs pages > 4 KiB

    kernek_uint32 mqes  = NVME_CAP_MQES(cap_lo) + 1U;                // real max entries
    kernek_uint32 depth = NVME_QUEUE_DEPTH;
    if (depth > mqes) depth = mqes;
    if (depth < 2U)   return NVME_ERR_UNSUPPORTED;

    dev->db_stride = 4U << NVME_CAP_DSTRD(cap_hi);

    kernek_uint32 to_units = NVME_CAP_TO(cap_lo);
    if (to_units == 0) to_units = 1;
    dev->ready_spins = (kernek_uint64)to_units * NVME_SPINS_PER_TO_UNIT;

    // ---- 1. Reset: CC.EN = 0, wait CSTS.RDY = 0 ----------------------------
    kernek_uint32 cc = nvme_rd32(dev->bar, NVME_REG_CC);
    if (cc & NVME_CC_EN) nvme_wr32(dev->bar, NVME_REG_CC, cc & ~NVME_CC_EN);

    rc = nvme_wait_ready(dev, 0);
    if (rc != NVME_OK) return rc;

    nvme_wr32(dev->bar, NVME_REG_INTMS, 0xFFFFFFFFU);   // we poll: mask all vectors

    // ---- 2. Admin queues: zero all DMA memory, program AQA/ASQ/ACQ ----------
    nvme_memzero(dev->dma.virt, NVME_DMA_SIZE);

    nvme_queue_init(&dev->admin_q, 0,
                    nvme_dma_virt(dev, NVME_PG_ADMIN_SQ), nvme_dma_virt(dev, NVME_PG_ADMIN_CQ),
                    (kernek_uint16)depth, dev->bar, dev->db_stride);
    nvme_queue_init(&dev->io_q, 1,
                    nvme_dma_virt(dev, NVME_PG_IO_SQ), nvme_dma_virt(dev, NVME_PG_IO_CQ),
                    (kernek_uint16)depth, dev->bar, dev->db_stride);

    kernek_uint64 asq = nvme_dma_phys(dev, NVME_PG_ADMIN_SQ);
    kernek_uint64 acq = nvme_dma_phys(dev, NVME_PG_ADMIN_CQ);

    nvme_wr32(dev->bar, NVME_REG_AQA, ((depth - 1U) << 16) | (depth - 1U));  // ACQS | ASQS (0-based)
    nvme_wr32(dev->bar, NVME_REG_ASQ,      (kernek_uint32)(asq & 0xFFFFFFFFU));
    nvme_wr32(dev->bar, NVME_REG_ASQ + 4U, (kernek_uint32)(asq >> 32));
    nvme_wr32(dev->bar, NVME_REG_ACQ,      (kernek_uint32)(acq & 0xFFFFFFFFU));
    nvme_wr32(dev->bar, NVME_REG_ACQ + 4U, (kernek_uint32)(acq >> 32));
    NVME_MB();   // zeroed queue memory + registers settled before enabling

    // ---- 3. Enable: CC.EN = 1, wait CSTS.RDY = 1 ---------------------------
    cc = NVME_CC_EN | NVME_CC_CSS_NVM | NVME_CC_MPS_4K | NVME_CC_AMS_RR |
         NVME_CC_IOSQES_64 | NVME_CC_IOCQES_16;
    nvme_wr32(dev->bar, NVME_REG_CC, cc);

    rc = nvme_wait_ready(dev, 1);
    if (rc != NVME_OK) return rc;

    // ---- 4. Identify controller: transfer size limit -----------------------
    rc = nvme_admin_identify(dev, NVME_IDENTIFY_CTRL, 0);
    if (rc != NVME_OK) return rc;

    const nvme_id_ctrl_t *id = (const nvme_id_ctrl_t *)nvme_dma_virt(dev, NVME_PG_SCRATCH);
    NVME_RMB();
    kernek_uint32 mdts = id->mdts;
    // Cap at 512 pages (2 MiB): that is what one PRP list page can describe.
    dev->max_xfer = (mdts == 0 || mdts >= 9U) ? (512U * NVME_PAGE_SIZE) : (NVME_PAGE_SIZE << mdts);

    // ---- 5. Identify namespace 1: block size and capacity ------------------
    dev->nsid = 1;
    rc = nvme_admin_identify(dev, NVME_IDENTIFY_NS, dev->nsid);
    if (rc != NVME_OK) return rc;
    rc = nvme_parse_namespace(dev);
    if (rc != NVME_OK) return rc;

    // ---- 6. I/O queue pair --------------------------------------------------
    rc = nvme_admin_set_num_queues(dev);
    if (rc != NVME_OK) return rc;
    rc = nvme_admin_create_io_queues(dev);
    if (rc != NVME_OK) return rc;

    dev->initialized = 1;
    return NVME_OK;
}

kernek_int32 nvme_shutdown(nvme_dev_t *dev) {
    if (!dev || !dev->initialized) return NVME_ERR_PARAM;

    kernek_int32 rc = nvme_flush(dev);   // best effort; shutdown proceeds regardless
    dev->initialized = 0;

    kernek_uint32 cc = nvme_rd32(dev->bar, NVME_REG_CC);
    nvme_wr32(dev->bar, NVME_REG_CC, (cc & ~NVME_CC_SHN_MASK) | NVME_CC_SHN_NORMAL);

    kernek_uint64 spins = NVME_SHUTDOWN_SPINS;
    while (spins--) {
        kernek_uint32 csts = nvme_rd32(dev->bar, NVME_REG_CSTS);
        if ((csts & NVME_CSTS_SHST_MASK) == NVME_CSTS_SHST_DONE) return rc;
        NVME_CPU_RELAX();
    }
    return NVME_ERR_TIMEOUT;
}
