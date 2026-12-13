/*
 * fat32_disk.h - on-disk structures (exact byte layout of the FAT32 format).
 *
 * All structs are packed and little-endian, as stored on disk. This code
 * assumes a little-endian CPU (x86, x86_64, little-endian ARM/RISC-V).
 *
 * IMPORTANT: never cast a raw buffer pointer to one of these types and
 * dereference it - the buffer may be misaligned. Always copy the bytes into
 * a local struct first (fat32_memcpy) and read fields from the local copy.
 */
#ifndef FAT32_DISK_H
#define FAT32_DISK_H

#include <kernek_types.h>

/* BIOS Parameter Block + FAT32 extended header (boot sector, 90 bytes). */
typedef struct {
    kernek_uint8  jmp_boot[3];
    kernek_uint8  oem_name[8];
    kernek_uint16 bytes_per_sector;
    kernek_uint8  sectors_per_cluster;
    kernek_uint16 reserved_sector_count;
    kernek_uint8  num_fats;
    kernek_uint16 root_entry_count;      /* must be 0 on FAT32 */
    kernek_uint16 total_sectors_16;      /* 0 on FAT32 (usually) */
    kernek_uint8  media;
    kernek_uint16 fat_size_16;           /* must be 0 on FAT32 */
    kernek_uint16 sectors_per_track;
    kernek_uint16 num_heads;
    kernek_uint32 hidden_sectors;
    kernek_uint32 total_sectors_32;

    /* FAT32 extended fields */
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

/* Standard 8.3 directory entry (32 bytes). */
typedef struct {
    kernek_uint8  name[11];              /* 8 name + 3 extension, space padded */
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

/* Long File Name directory entry (32 bytes, 13 UCS-2 characters each). */
typedef struct {
    kernek_uint8  order;                 /* sequence number | 0x40 if last */
    kernek_uint16 name1[5];
    kernek_uint8  attr;                  /* always 0x0F */
    kernek_uint8  type;
    kernek_uint8  checksum;              /* checksum of the matching 8.3 name */
    kernek_uint16 name2[6];
    kernek_uint16 fst_clus_lo;           /* always 0 */
    kernek_uint16 name3[2];
} __attribute__((packed)) fat32_lfn_entry_t;

/* Compile-time layout checks (a negative array size is a compile error). */
typedef char fat32_assert_bpb_size[(sizeof(fat32_bpb_t) == 90) ? 1 : -1];
typedef char fat32_assert_dir_size[(sizeof(fat32_dir_entry_t) == 32) ? 1 : -1];
typedef char fat32_assert_lfn_size[(sizeof(fat32_lfn_entry_t) == 32) ? 1 : -1];

#endif /* FAT32_DISK_H */
