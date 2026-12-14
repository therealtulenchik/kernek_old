#ifndef AHCI_REGISTERS_H
#define AHCI_REGISTERS_H

#include <kernek_types.h>

/* ------------------------------------------------------------------ */
/* Generic Host Control                                                */
/* ------------------------------------------------------------------ */
#define AHCI_MAX_PORTS          32U
#define AHCI_ALL_ONES           0xFFFFFFFFU

#define AHCI_VS_1_2             0x00010200U

#define AHCI_CAP_NCS_SHIFT      8
#define AHCI_CAP_NCS_MASK       0x1FU
#define AHCI_CAP_SCLO           (1U << 24)  /* Supports Command List Override */
#define AHCI_CAP_SSS            (1U << 27)  /* Supports Staggered Spin-up */
#define AHCI_CAP_S64A           (1U << 31)  /* Supports 64-bit addressing */

#define AHCI_GHC_HR             (1U << 0)   /* HBA reset */
#define AHCI_GHC_IE             (1U << 1)   /* Global interrupt enable */
#define AHCI_GHC_AE             (1U << 31)  /* AHCI enable */

#define AHCI_CAP2_BOH           (1U << 0)   /* BIOS/OS handoff supported */

#define AHCI_BOHC_BOS           (1U << 0)   /* BIOS owned semaphore */
#define AHCI_BOHC_OOS           (1U << 1)   /* OS owned semaphore */
#define AHCI_BOHC_OOC           (1U << 3)   /* OS ownership change (RWC) */
#define AHCI_BOHC_BB            (1U << 4)   /* BIOS busy */

/* ------------------------------------------------------------------ */
/* Port registers                                                      */
/* ------------------------------------------------------------------ */
#define AHCI_PXCMD_ST           (1U << 0)   /* Start */
#define AHCI_PXCMD_SUD          (1U << 1)   /* Spin-up device */
#define AHCI_PXCMD_POD          (1U << 2)   /* Power-on device */
#define AHCI_PXCMD_CLO          (1U << 3)   /* Command list override */
#define AHCI_PXCMD_FRE          (1U << 4)   /* FIS receive enable */
#define AHCI_PXCMD_FR           (1U << 14)  /* FIS receive running */
#define AHCI_PXCMD_CR           (1U << 15)  /* Command list running */
#define AHCI_PXCMD_CPD          (1U << 20)  /* Cold presence detection */
#define AHCI_PXCMD_ICC_MASK     (0xFU << 28)
#define AHCI_PXCMD_ICC_ACTIVE   (1U << 28)

#define AHCI_PXIS_HBDS          (1U << 28)  /* Host bus data error */
#define AHCI_PXIS_HBFS          (1U << 29)  /* Host bus fatal error */
#define AHCI_PXIS_IFS           (1U << 27)  /* Interface fatal error */
#define AHCI_PXIS_TFES          (1U << 30)  /* Task file error */
#define AHCI_PXIS_FATAL         (AHCI_PXIS_HBDS | AHCI_PXIS_HBFS | \
                                 AHCI_PXIS_IFS | AHCI_PXIS_TFES)

#define AHCI_TFD_ERR            0x01U
#define AHCI_TFD_DRQ            0x08U
#define AHCI_TFD_DF             0x20U
#define AHCI_TFD_BSY            0x80U

#define AHCI_SSTS_DET_MASK      0x0FU
#define AHCI_SSTS_DET_PRESENT   3U          /* Device present, PHY established */
#define AHCI_SSTS_IPM_SHIFT     8
#define AHCI_SSTS_IPM_MASK      0x0FU
#define AHCI_SSTS_IPM_PARTIAL   2U
#define AHCI_SSTS_IPM_SLUMBER   6U

#define AHCI_SCTL_DET_RESET     0x1U        /* Perform COMRESET */
#define AHCI_SCTL_IPM_NOPM      0x300U      /* Disallow partial/slumber */

#define AHCI_SIG_ATA            0x00000101U
#define AHCI_SIG_ATAPI          0xEB140101U
#define AHCI_SIG_SEMB           0xC33C0101U
#define AHCI_SIG_PM             0x96690101U

/* ------------------------------------------------------------------ */
/* FIS / command structures                                            */
/* ------------------------------------------------------------------ */
#define AHCI_FIS_TYPE_H2D       0x27U
#define AHCI_FIS_H2D_C          0x80U       /* Command bit in flags byte */

#define AHCI_COMMAND_CFL_H2D        5U          /* 20-byte H2D FIS = 5 dwords */
#define AHCI_COMMAND_W              (1U << 6)   /* Write direction */

#define AHCI_PRDT_MAX           32U
#define AHCI_PRD_MAX_BYTES      0x400000U   /* 4 MiB per PRD entry */
#define AHCI_COMMAND_TABLE_HEADER_SIZE 128U

/* HBA port register block (0x80 bytes each). */
struct ahci_hba_port {
    volatile kernek_uint32 clb;
    volatile kernek_uint32 clbu;
    volatile kernek_uint32 fb;
    volatile kernek_uint32 fbu;
    volatile kernek_uint32 is;
    volatile kernek_uint32 ie;
    volatile kernek_uint32 command;
    volatile kernek_uint32 rsv0;
    volatile kernek_uint32 tfd;
    volatile kernek_uint32 sig;
    volatile kernek_uint32 ssts;
    volatile kernek_uint32 sctl;
    volatile kernek_uint32 serr;
    volatile kernek_uint32 sact;
    volatile kernek_uint32 ci;
    volatile kernek_uint32 sntf;
    volatile kernek_uint32 fbs;
    volatile kernek_uint32 devslp;
    volatile kernek_uint32 rsv1[10];
    volatile kernek_uint32 vendor[4];
};

/* HBA memory registers (ABAR / PCI BAR5). */
struct ahci_hba {
    volatile kernek_uint32 cap;
    volatile kernek_uint32 ghc;
    volatile kernek_uint32 is;
    volatile kernek_uint32 pi;
    volatile kernek_uint32 vs;
    volatile kernek_uint32 ccc_ctl;
    volatile kernek_uint32 ccc_ports;
    volatile kernek_uint32 em_loc;
    volatile kernek_uint32 em_ctl;
    volatile kernek_uint32 cap2;
    volatile kernek_uint32 bohc;
    volatile kernek_uint8  rsv[0xA0 - 0x2C];
    volatile kernek_uint8  vendor[0x100 - 0xA0];
    struct ahci_hba_port   ports[AHCI_MAX_PORTS];
};

/* Register FIS, host to device (20 bytes). Plain bytes only, no bitfields. */
struct ahci_fis_h2d {
    kernek_uint8 fis_type;
    kernek_uint8 flags;        /* bit 7 = C, bits 3:0 = PM port */
    kernek_uint8 command;
    kernek_uint8 featurel;
    kernek_uint8 lba0;
    kernek_uint8 lba1;
    kernek_uint8 lba2;
    kernek_uint8 device;
    kernek_uint8 lba3;
    kernek_uint8 lba4;
    kernek_uint8 lba5;
    kernek_uint8 featureh;
    kernek_uint8 countl;
    kernek_uint8 counth;
    kernek_uint8 icc;
    kernek_uint8 control;
    kernek_uint8 rsv[4];
};

/* Command list entry (32 bytes). */
struct ahci_command_header {
    kernek_uint16          flags;   /* CFL[4:0], A, W, P, R, B, C, PMP[15:12] */
    kernek_uint16          prdtl;
    volatile kernek_uint32 prdbc;   /* written by the HBA */
    kernek_uint32          ctba;
    kernek_uint32          ctbau;
    kernek_uint32          rsv[4];
};

/* Physical region descriptor (16 bytes). */
struct ahci_prdt_entry {
    kernek_uint32 dba;
    kernek_uint32 dbau;
    kernek_uint32 rsv;
    kernek_uint32 dbc;              /* bits 21:0 = byte count - 1, bit 31 = IRQ */
};

/* Command table: 128-byte header followed by the PRDT. */
struct ahci_command_table {
    kernek_uint8           cfis[64];
    kernek_uint8           acmd[16];
    kernek_uint8           rsv[48];
    struct ahci_prdt_entry prdt[AHCI_PRDT_MAX];
};

_Static_assert(sizeof(struct ahci_hba_port) == 0x80, "ahci_hba_port size");
_Static_assert(__builtin_offsetof(struct ahci_hba, ports) == 0x100, "ahci_hba ports offset");
_Static_assert(__builtin_offsetof(struct ahci_hba, bohc) == 0x28, "ahci_hba bohc offset");
_Static_assert(sizeof(struct ahci_hba) == 0x1100, "ahci_hba size");
_Static_assert(sizeof(struct ahci_fis_h2d) == 20, "ahci_fis_h2d size");
_Static_assert(sizeof(struct ahci_command_header) == 32, "ahci_command_header size");
_Static_assert(sizeof(struct ahci_prdt_entry) == 16, "ahci_prdt_entry size");
_Static_assert(sizeof(struct ahci_command_table) == 128 + 16 * AHCI_PRDT_MAX, "ahci_command_table size");

#endif
