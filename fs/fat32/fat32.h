// WRITTEN BY AI!!!

#ifndef FAT32_H
#define FAT32_H

#include <kernek_types.h>

#define FAT32_MAX_FILENAME 256
#define FAT32_EOC          0x0FFFFFF8 // End of Clusterchain

// File and directory attributes
#define FAT32_ATTR_READ_ONLY 0x01
#define FAT32_ATTR_HIDDEN    0x02
#define FAT32_ATTR_SYSTEM    0x04
#define FAT32_ATTR_VOLUME_ID 0x08
#define FAT32_ATTR_DIRECTORY 0x10
#define FAT32_ATTR_ARCHIVE   0x20
#define FAT32_ATTR_LFN       0x0F

// Sector read callback function (must return 0 on success)
typedef kernek_int32 (*fat32_read_sectors_fn)(void *dev_ctx, kernek_uint64 lba, kernek_uint32 count, void *buffer);

// BIOS Parameter Block (FAT32 Boot Sector)
typedef struct {
    kernek_uint8  jmp_boot[3];
    kernek_uint8  oem_name[8];
    kernek_uint16 bytes_per_sector;
    kernek_uint8  sectors_per_cluster;
    kernek_uint16 reserved_sector_count;
    kernek_uint8  num_fats;
    kernek_uint16 root_entry_count;     // 0 for FAT32
    kernek_uint16 total_sectors_16;     // 0 for FAT32
    kernek_uint8  media;
    kernek_uint16 fat_size_16;          // 0 for FAT32
    kernek_uint16 sectors_per_track;
    kernek_uint16 num_heads;
    kernek_uint32 hidden_sectors;
    kernek_uint32 total_sectors_32;

    // Extended FAT32 header
    kernek_uint32 fat_size_32;
    kernek_uint16 ext_flags;
    kernek_uint16 fs_version;
    kernek_uint32 root_cluster;
    kernek_uint16 fs_info;
    kernek_uint16 backup_boot_sector;
    kernek_uint8  reserved[12];
    kernek_uint8  drive_number;
    kernek_uint8  reserved1;
    kernek_uint8  boot_signature;
    kernek_uint32 volume_id;
    kernek_uint8  volume_label[11];
    kernek_uint8  fs_type[8];
} __attribute__((packed)) fat32_bpb_t;

// Standard 8.3 directory entry (32 bytes)
typedef struct {
    kernek_uint8  name[11];
    kernek_uint8  attr;
    kernek_uint8  nt_res;
    kernek_uint8  crt_time_tenth;
    kernek_uint16 crt_time;
    kernek_uint16 crt_date;
    kernek_uint16 lst_acc_date;
    kernek_uint16 fst_clus_hi;
    kernek_uint16 wrt_time;
    kernek_uint16 wrt_date;
    kernek_uint16 fst_clus_lo;
    kernek_uint32 file_size;
} __attribute__((packed)) fat32_dir_entry_t;

// Long File Name (LFN) directory entry (32 bytes)
typedef struct {
    kernek_uint8  order;
    kernek_uint16 name1[5];
    kernek_uint8  attr;
    kernek_uint8  type;
    kernek_uint8  checksum;
    kernek_uint16 name2[6];
    kernek_uint16 fst_clus_lo;
    kernek_uint16 name3[2];
} __attribute__((packed)) fat32_lfn_entry_t;

// Mounted FAT32 filesystem context
typedef struct {
    void *dev_ctx;
    fat32_read_sectors_fn read_sectors;
    kernek_uint64 partition_lba;

    kernek_uint32 bytes_per_sector;
    kernek_uint32 sectors_per_cluster;
    kernek_uint32 bytes_per_cluster;
    kernek_uint64 fat_start_lba;
    kernek_uint64 data_start_lba;
    kernek_uint32 root_cluster;
} fat32_fs_t;

// Opened file or directory descriptor
typedef struct {
    char          name[FAT32_MAX_FILENAME];
    kernek_uint32 first_cluster;
    kernek_uint32 size;
    kernek_uint8  attr;
} fat32_file_info_t;

// Public driver functions
kernek_int32 fat32_mount(fat32_fs_t *fs, void *dev_ctx, fat32_read_sectors_fn read_fn, kernek_uint64 partition_lba, void *sector_buf);
kernek_int32 fat32_find_in_dir(fat32_fs_t *fs, kernek_uint32 dir_cluster, const char *target_name, fat32_file_info_t *out_info, void *cluster_buf);
kernek_int32 fat32_open_path(fat32_fs_t *fs, const char *path, fat32_file_info_t *out_info, void *cluster_buf);
kernek_int32 fat32_read_file(fat32_fs_t *fs, const fat32_file_info_t *file, void *out_buffer, kernek_uint32 max_bytes, void *cluster_buf);

#endif