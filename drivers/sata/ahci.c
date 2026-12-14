#include "ahci.h"
#include "ahci_private.h"
#include <kernek_cpu.h>
#include <kernek_memory.h>

/* ------------------------------------------------------------------ */
/* Timing helpers                                                      */
/* ------------------------------------------------------------------ */

void ahci_delay(struct ahci_host *host, kernek_uint32 microseconds) {
    kernek_uint32 i;
    kernek_uint32 n;

    if (host->delay_microseconds) {
        host->delay_microseconds(microseconds);
        return;
    }

    n = microseconds * AHCI_FALLBACK_SPINS_PER_MICROSECOND;
    for (i = 0; i < n; i++) {
        kernek_cpu_relax();
    }
}

/* Poll until (*reg & mask) == value or the timeout expires. */
kernek_int32 ahci_wait(struct ahci_host *host, volatile kernek_uint32 *reg,
                       kernek_uint32 mask, kernek_uint32 value,
                       kernek_uint32 timeout_microseconds) {
    kernek_uint32 waited = 0;

    for (;;) {
        if ((*reg & mask) == value) {
            return AHCI_OK;
        }
        if (waited >= timeout_microseconds) {
            return AHCI_ERROR_TIMEOUT;
        }
        ahci_delay(host, AHCI_POLL_STEP_MICROSECONDS);
        waited += AHCI_POLL_STEP_MICROSECONDS;
    }
}

/* ------------------------------------------------------------------ */
/* Command engine / FIS receive control                                */
/* ------------------------------------------------------------------ */

static kernek_int32 ahci_command_stop(struct ahci_port *device) {
    struct ahci_hba_port *port_registers = device->registers;
    kernek_uint32 command = port_registers->command;

    if (command & (AHCI_PXCMD_ST | AHCI_PXCMD_CR)) {
        port_registers->command = command & ~AHCI_PXCMD_ST;
        return ahci_wait(device->host, &port_registers->command, AHCI_PXCMD_CR, 0, AHCI_TIMEOUT_ENGINE_MICROSECONDS);
    }
    return AHCI_OK;
}

static kernek_int32 ahci_fis_stop(struct ahci_port *device) {
    struct ahci_hba_port *port_registers = device->registers;
    kernek_uint32 command = port_registers->command;

    if (command & (AHCI_PXCMD_FRE | AHCI_PXCMD_FR)) {
        port_registers->command = command & ~AHCI_PXCMD_FRE;
        return ahci_wait(device->host, &port_registers->command, AHCI_PXCMD_FR, 0, AHCI_TIMEOUT_ENGINE_MICROSECONDS);
    }
    return AHCI_OK;
}

static void ahci_fis_start(struct ahci_port *device) {
    struct ahci_hba_port *port_registers = device->registers;

    port_registers->command = port_registers->command | AHCI_PXCMD_FRE;
}

static kernek_int32 ahci_command_start(struct ahci_port *device) {
    struct ahci_hba_port *port_registers = device->registers;
    kernek_int32 result;

    result = ahci_wait(device->host, &port_registers->command, AHCI_PXCMD_CR, 0, AHCI_TIMEOUT_ENGINE_MICROSECONDS);
    if (result != AHCI_OK) {
        return result;
    }

    /* ST may only be set while BSY and DRQ are clear; override if stuck. */
    if (port_registers->tfd & (AHCI_TFD_BSY | AHCI_TFD_DRQ)) {
        if (device->host->cap & AHCI_CAP_SCLO) {
            port_registers->command = port_registers->command | AHCI_PXCMD_CLO;
            result = ahci_wait(device->host, &port_registers->command, AHCI_PXCMD_CLO, 0, AHCI_TIMEOUT_ENGINE_MICROSECONDS);
            if (result != AHCI_OK) {
                return result;
            }
        }
    }

    port_registers->command = port_registers->command | AHCI_PXCMD_FRE;
    port_registers->command = port_registers->command | AHCI_PXCMD_ST;
    return AHCI_OK;
}

/* ------------------------------------------------------------------ */
/* Link management                                                     */
/* ------------------------------------------------------------------ */

/* Precondition: ST is (being) cleared. Issues a COMRESET and waits for PHY. */
static kernek_int32 ahci_port_comreset(struct ahci_port *device) {
    struct ahci_hba_port *port_registers = device->registers;
    kernek_int32 result;

    port_registers->command = port_registers->command & ~AHCI_PXCMD_ST;

    port_registers->sctl = AHCI_SCTL_DET_RESET | AHCI_SCTL_IPM_NOPM;
    ahci_delay(device->host, AHCI_COMRESET_MICROSECONDS);
    port_registers->sctl = AHCI_SCTL_IPM_NOPM;

    result = ahci_wait(device->host, &port_registers->ssts, AHCI_SSTS_DET_MASK,
                  AHCI_SSTS_DET_PRESENT, AHCI_TIMEOUT_LINK_MICROSECONDS);
    port_registers->serr = AHCI_ALL_ONES;
    return (result == AHCI_OK) ? AHCI_OK : AHCI_ERROR_NODEV;
}

/* Restart a port after a timeout or fatal error. */
void ahci_port_recover(struct ahci_port *device) {
    struct ahci_hba_port *port_registers = device->registers;

    (void)ahci_command_stop(device);
    port_registers->serr = AHCI_ALL_ONES;
    port_registers->is = AHCI_ALL_ONES;

    if ((port_registers->tfd & (AHCI_TFD_BSY | AHCI_TFD_DRQ)) || (port_registers->command & AHCI_PXCMD_CR)) {
        if (ahci_port_comreset(device) == AHCI_OK) {
            (void)ahci_wait(device->host, &port_registers->tfd, AHCI_TFD_BSY | AHCI_TFD_DRQ, 0,
                            AHCI_TIMEOUT_READY_MICROSECONDS);
        }
    }

    (void)ahci_command_start(device);
}

static void ahci_port_power_up(struct ahci_port *device) {
    struct ahci_hba_port *port_registers = device->registers;
    kernek_uint32 command = port_registers->command;
    kernek_uint32 ipm;

    if (command & AHCI_PXCMD_CPD) {
        command |= AHCI_PXCMD_POD;
    }
    command |= AHCI_PXCMD_SUD;
    port_registers->command = command;

    port_registers->sctl = AHCI_SCTL_IPM_NOPM;

    /* Wake the interface if firmware left it in a low-power state. */
    ipm = (port_registers->ssts >> AHCI_SSTS_IPM_SHIFT) & AHCI_SSTS_IPM_MASK;
    if (ipm == AHCI_SSTS_IPM_PARTIAL || ipm == AHCI_SSTS_IPM_SLUMBER) {
        if (ahci_wait(device->host, &port_registers->command, AHCI_PXCMD_ICC_MASK, 0, AHCI_TIMEOUT_ICC_MICROSECONDS) == AHCI_OK) {
            port_registers->command = (port_registers->command & ~AHCI_PXCMD_ICC_MASK) | AHCI_PXCMD_ICC_ACTIVE;
        }
    }
}

static kernek_int32 ahci_port_link_up(struct ahci_port *device) {
    struct ahci_hba_port *port_registers = device->registers;
    kernek_uint32 waited = 0;
    kernek_uint32 det;

    for (;;) {
        det = port_registers->ssts & AHCI_SSTS_DET_MASK;
        if (det == AHCI_SSTS_DET_PRESENT) {
            return AHCI_OK;
        }
        if (det == 0 && waited >= AHCI_TIMEOUT_DETECT_MICROSECONDS) {
            return AHCI_ERROR_NODEV;
        }
        if (waited >= AHCI_TIMEOUT_LINK_MICROSECONDS) {
            break;
        }
        ahci_delay(device->host, 1000);
        waited += 1000;
    }

    /* Device detected but PHY not established: hard reset the link. */
    return ahci_port_comreset(device);
}

/* ------------------------------------------------------------------ */
/* Host initialisation                                                 */
/* ------------------------------------------------------------------ */

static void ahci_handoff(struct ahci_host *host) {
    struct ahci_hba *hba = host->hba;

    if (hba->vs < AHCI_VS_1_2 || !(hba->cap2 & AHCI_CAP2_BOH)) {
        return;
    }

    hba->bohc = (hba->bohc & ~AHCI_BOHC_OOC) | AHCI_BOHC_OOS;

    /* Best effort: some firmware never clears BOS; carry on regardless. */
    (void)ahci_wait(host, &hba->bohc, AHCI_BOHC_BOS, 0, AHCI_TIMEOUT_HANDOFF_MICROSECONDS);
    if (hba->bohc & AHCI_BOHC_BB) {
        (void)ahci_wait(host, &hba->bohc, AHCI_BOHC_BB, 0, AHCI_TIMEOUT_HANDOFF_BB_MICROSECONDS);
    }
}

kernek_int32 ahci_host_init(struct ahci_host *host, struct ahci_hba *hba,
                            ahci_delay_function delay_microseconds) {
    if (!host || !hba) {
        return AHCI_ERROR_PARAM;
    }

    kernek_memory_zero(host, sizeof(*host));
    host->hba = hba;
    host->delay_microseconds = delay_microseconds;

    hba->ghc = hba->ghc | AHCI_GHC_AE;
    if (!(hba->ghc & AHCI_GHC_AE)) {
        return AHCI_ERROR_UNSUPPORTED;
    }

    ahci_handoff(host);

    /* Polled driver: keep global interrupts off, drop anything pending. */
    hba->ghc = (hba->ghc | AHCI_GHC_AE) & ~AHCI_GHC_IE;
    hba->is = AHCI_ALL_ONES;

    host->cap        = hba->cap;
    host->ports_implemented = hba->pi;
    host->slot_count  = ((host->cap >> AHCI_CAP_NCS_SHIFT) & AHCI_CAP_NCS_MASK) + 1U;
    host->supports_64bit_dma      = (host->cap & AHCI_CAP_S64A) ? 1U : 0U;

    if (host->ports_implemented == 0) {
        return AHCI_ERROR_NODEV;
    }
    return AHCI_OK;
}

/* ------------------------------------------------------------------ */
/* Port initialisation                                                 */
/* ------------------------------------------------------------------ */

kernek_int32 ahci_port_init(struct ahci_port *device, struct ahci_host *host,
                            kernek_uint32 port_no, void *dma_virtual,
                            kernek_uint64 dma_physical, ahci_virtual_to_physical_function virtual_to_physical) {
    struct ahci_hba_port *port_registers;
    kernek_uint64 physical;
    kernek_int32 result;

    if (!device || !host || !host->hba || !dma_virtual || !virtual_to_physical) {
        return AHCI_ERROR_PARAM;
    }
    if (port_no >= AHCI_MAX_PORTS || !(host->ports_implemented & (1U << port_no))) {
        return AHCI_ERROR_PARAM;
    }
    if ((dma_physical & (AHCI_DMA_ALIGN - 1U)) || ((kernek_uint64)dma_virtual & (AHCI_DMA_ALIGN - 1U))) {
        return AHCI_ERROR_ALIGN;
    }
    if (!host->supports_64bit_dma && ((dma_physical + AHCI_DMA_SIZE - 1U) >> 32)) {
        return AHCI_ERROR_DMA;
    }

    kernek_memory_zero(device, sizeof(*device));
    device->host     = host;
    device->port_no  = port_no;
    device->registers     = &host->hba->ports[port_no];
    device->dma_virtual = (kernek_uint8 *)dma_virtual;
    device->dma_physical = dma_physical;
    device->virtual_to_physical      = virtual_to_physical;
    port_registers = device->registers;

    kernek_memory_zero(dma_virtual, AHCI_DMA_SIZE);
    device->command_list  = (struct ahci_command_header *)(device->dma_virtual + AHCI_OFFSET_COMMAND_LIST);
    device->command_table = (struct ahci_command_table *)(device->dma_virtual + AHCI_OFFSET_COMMAND_TABLE);

    /* Slot 0 points at our single command table. */
    physical = dma_physical + AHCI_OFFSET_COMMAND_TABLE;
    device->command_list[0].ctba  = (kernek_uint32)(physical & 0xFFFFFFFFU);
    device->command_list[0].ctbau = (kernek_uint32)(physical >> 32);

    /* Engines must be idle before CLB/FB may be programmed. */
    result = ahci_command_stop(device);
    if (result != AHCI_OK) {
        return result;
    }
    result = ahci_fis_stop(device);
    if (result != AHCI_OK) {
        return result;
    }

    physical = dma_physical + AHCI_OFFSET_COMMAND_LIST;
    port_registers->clb  = (kernek_uint32)(physical & 0xFFFFFFFFU);
    port_registers->clbu = (kernek_uint32)(physical >> 32);
    physical = dma_physical + AHCI_OFFSET_FIS;
    port_registers->fb   = (kernek_uint32)(physical & 0xFFFFFFFFU);
    port_registers->fbu  = (kernek_uint32)(physical >> 32);

    port_registers->ie   = 0;
    port_registers->serr = AHCI_ALL_ONES;
    port_registers->is   = AHCI_ALL_ONES;

    /* FIS receive must be on before the device sends its signature FIS. */
    ahci_fis_start(device);
    ahci_port_power_up(device);

    result = ahci_port_link_up(device);
    if (result != AHCI_OK) {
        return result;
    }
    port_registers->serr = AHCI_ALL_ONES;

    result = ahci_wait(host, &port_registers->tfd, AHCI_TFD_BSY | AHCI_TFD_DRQ, 0, AHCI_TIMEOUT_READY_MICROSECONDS);
    if (result != AHCI_OK) {
        /* One hard reset attempt before giving up on a wedged device. */
        if (ahci_port_comreset(device) != AHCI_OK) {
            return AHCI_ERROR_NODEV;
        }
        result = ahci_wait(host, &port_registers->tfd, AHCI_TFD_BSY | AHCI_TFD_DRQ, 0, AHCI_TIMEOUT_READY_MICROSECONDS);
        if (result != AHCI_OK) {
            return result;
        }
    }

    if (port_registers->sig != AHCI_SIG_ATA) {
        return AHCI_ERROR_UNSUPPORTED;    /* ATAPI, enclosure, port multiplier */
    }

    port_registers->is = AHCI_ALL_ONES;
    result = ahci_command_start(device);
    if (result != AHCI_OK) {
        return result;
    }

    result = ahci_identify(device);
    if (result != AHCI_OK) {
        (void)ahci_command_stop(device);
        return result;
    }

    device->online = 1;
    return AHCI_OK;
}

void ahci_port_shutdown(struct ahci_port *device) {
    if (!device || !device->online) {
        return;
    }

    (void)ahci_flush(device);
    (void)ahci_command_stop(device);
    (void)ahci_fis_stop(device);
    device->online = 0;
}
