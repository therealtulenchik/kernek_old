// WRITTEN BY AI!!!

#ifndef AHCI_H
#define AHCI_H

#include <kernek_types.h>

#define AHCI_MAX_PORTS         32
#define AHCI_SECTOR_SIZE       512
#define AHCI_PAGE_SIZE         4096
#define AHCI_MAX_PRDT_ENTRIES  16

// Port signature values
#define SATA_SIG_ATA           0x00000101 // SATA drive
#define SATA_SIG_ATAPI         0xEB140101 // SATAPI drive
#define SATA_SIG_SEMB          0xC33C0101 // Enclosure management bridge
#define SATA_SIG_PM            0x96690101 // Port multiplier

// Global Host Control & BIOS/OS Handoff bits
#define HBA_GHC_AE             (1U << 31) // AHCI Enable
#define HBA_CAP2_BOH           (1U << 0)  // BIOS/OS Handoff supported
#define HBA_BOHC_BOS           (1U << 0)  // BIOS Owned Semaphore
#define HBA_BOHC_OOS           (1U << 1)  // OS Owned Semaphore
#define HBA_BOHC_BB            (1U << 4)  // BIOS Busy

// HBA port status & command bits
#define HBA_PxCMD_ST           0x0001
#define HBA_PxCMD_FRE          0x0010
#define HBA_PxCMD_FR           0x4000
#define HBA_PxCMD_CR           0x8000
#define HBA_PORT_IPM_ACTIVE    1
#define HBA_PORT_DET_PRESENT   3

// ATA commands
#define ATA_CMD_READ_DMA_EX    0x25
#define ATA_CMD_WRITE_DMA_EX   0x35
#define ATA_DEV_BUSY           0x80
#define ATA_DEV_DRQ            0x08

// FIS types
#define FIS_TYPE_REG_H2D       0x27 // Register FIS - host to device

// Virtual-to-Physical address translation callback (from kernel VMM)
typedef kernek_uint64 (*ahci_virt_to_phys_fn)(void *virt_addr);

// Register FIS - Host to Device (20 bytes)
typedef struct {
    kernek_uint8  fis_type;
    kernek_uint8  pmport:4;
    kernek_uint8  rsv0:3;
    kernek_uint8  c:1;
    kernek_uint8  command;
    kernek_uint8  featurel;

    kernek_uint8  lba0;
    kernek_uint8  lba1;
    kernek_uint8  lba2;
    kernek_uint8  device;

    kernek_uint8  lba3;
    kernek_uint8  lba4;
    kernek_uint8  lba5;
    kernek_uint8  featureh;

    kernek_uint8  countl;
    kernek_uint8  counth;
    kernek_uint8  icc;
    kernek_uint8  control;

    kernek_uint8  rsv1[4];
} __attribute__((packed)) fis_reg_h2d_t;

// HBA Port Registers (MMIO, 0x80 bytes per port)
typedef volatile struct {
    kernek_uint32 clb;
    kernek_uint32 clbu;
    kernek_uint32 fb;
    kernek_uint32 fbu;
    kernek_uint32 is;
    kernek_uint32 ie;
    kernek_uint32 cmd;
    kernek_uint32 rsv0;
    kernek_uint32 tfd;
    kernek_uint32 sig;
    kernek_uint32 ssts;
    kernek_uint32 sctl;
    kernek_uint32 serr;
    kernek_uint32 sact;
    kernek_uint32 ci;
    kernek_uint32 sntf;
    kernek_uint32 fbs;
    kernek_uint32 rsv1[11];
    kernek_uint32 vendor[4];
} hba_port_t;

// HBA Generic Host Control Registers (MMIO BAR5)
typedef volatile struct {
    kernek_uint32 cap;
    kernek_uint32 ghc;
    kernek_uint32 is;
    kernek_uint32 pi;
    kernek_uint32 vs;
    kernek_uint32 ccc_ctl;
    kernek_uint32 ccc_pts;
    kernek_uint32 em_loc;
    kernek_uint32 em_ctl;
    kernek_uint32 cap2;
    kernek_uint32 bohc;
    kernek_uint8  rsv[0xA0 - 0x2C];
    kernek_uint8  vendor[0x100 - 0xA0];
    hba_port_t    ports[AHCI_MAX_PORTS];
} hba_mem_t;

// Command Header (32 bytes)
typedef struct {
    kernek_uint8  cfl:5;
    kernek_uint8  a:1;
    kernek_uint8  w:1;
    kernek_uint8  p:1;
    kernek_uint8  r:1;
    kernek_uint8  b:1;
    kernek_uint8  c:1;
    kernek_uint8  rsv0:1;
    kernek_uint8  pmp:4;
    kernek_uint16 prdtl;
    volatile kernek_uint32 prdbc;
    kernek_uint32 ctba;
    kernek_uint32 ctbau;
    kernek_uint32 rsv1[4];
} __attribute__((packed)) hba_cmd_header_t;

// Physical Region Descriptor Table Entry (16 bytes)
typedef struct {
    kernek_uint32 dba;
    kernek_uint32 dbau;
    kernek_uint32 rsv0;
    kernek_uint32 dbc:22;
    kernek_uint32 rsv1:9;
    kernek_uint32 i:1;
} __attribute__((packed)) hba_prdt_entry_t;

// Command Table (128 bytes header + 16 PRDT entries * 16 bytes = 384 bytes)
typedef struct {
    kernek_uint8     cfis[64];
    kernek_uint8     acmd[16];
    kernek_uint8     rsv[48];
    hba_prdt_entry_t prdt_entry[AHCI_MAX_PRDT_ENTRIES];
} __attribute__((packed)) hba_cmd_tbl_t;

// Driver device context for a single SATA port
typedef struct {
    hba_port_t           *port;
    hba_cmd_header_t     *cmd_list;
    void                 *fis_base;
    hba_cmd_tbl_t        *cmd_tables[32];
    ahci_virt_to_phys_fn  virt_to_phys;
} ahci_port_dev_t;

// Public driver API
kernek_int32 ahci_init_controller(hba_mem_t *abar);
kernek_int32 ahci_init_port(ahci_port_dev_t *dev, hba_port_t *port, void *dma_mem_virt, kernek_uint64 dma_mem_phys, ahci_virt_to_phys_fn v2p_fn);
kernek_int32 ahci_read_sectors(void *dev_ctx, kernek_uint64 lba, kernek_uint32 count, void *buffer);
kernek_int32 ahci_write_sectors(void *dev_ctx, kernek_uint64 lba, kernek_uint32 count, const void *buffer);

#endif