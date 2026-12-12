// WRITTEN BY AI!!!

#include "fat32.h"

// Internal freestanding utilities
static void k_memcpy(void *dst, const void *src, kernek_uint64 n) {
    kernek_uint8 *d = (kernek_uint8 *)dst;
    const kernek_uint8 *s = (const kernek_uint8 *)src;
    while (n--) *d++ = *s++;
}

static void k_memset(void *dst, kernek_uint8 val, kernek_uint64 n) {
    kernek_uint8 *d = (kernek_uint8 *)dst;
    while (n--) *d++ = val;
}

static char to_upper(char c) {
    if (c >= 'a' && c <= 'z') return (char)(c - ('a' - 'A'));
    return c;
}

static kernek_int32 str_eq_nocase(const char *a, const char *b) {
    while (*a && *b) {
        if (to_upper(*a) != to_upper(*b)) return 0;
        a++;
        b++;
    }
    return (*a == 0 && *b == 0);
}

// Convert cluster number to LBA sector address
static kernek_uint64 cluster_to_lba(const fat32_fs_t *fs, kernek_uint32 cluster) {
    return fs->data_start_lba + (kernek_uint64)(cluster - 2) * fs->sectors_per_cluster;
}

// Fetch the next cluster in the chain from the FAT table
static kernek_uint32 get_next_cluster(fat32_fs_t *fs, kernek_uint32 current_cluster, void *sector_buf) {
    kernek_uint32 fat_offset = current_cluster * 4;
    kernek_uint64 fat_sector = fs->fat_start_lba + (fat_offset / fs->bytes_per_sector);
    kernek_uint32 ent_offset = fat_offset % fs->bytes_per_sector;

    if (fs->read_sectors(fs->dev_ctx, fat_sector, 1, sector_buf) != 0) {
        return FAT32_EOC;
    }

    kernek_uint32 table_val = *(kernek_uint32 *)((kernek_uint8 *)sector_buf + ent_offset);
    return table_val & 0x0FFFFFFF; // Upper 4 bits are reserved
}

// Convert 11-byte 8.3 filename into standard null-terminated string
static void parse_short_name(const kernek_uint8 raw[11], char *out_name) {
    kernek_int32 pos = 0;
    for (kernek_int32 i = 0; i < 8; i++) {
        if (raw[i] == ' ') break;
        out_name[pos++] = (char)raw[i];
    }
    if (raw[8] != ' ') {
        out_name[pos++] = '.';
        for (kernek_int32 i = 8; i < 11; i++) {
            if (raw[i] == ' ') break;
            out_name[pos++] = (char)raw[i];
        }
    }
    out_name[pos] = '\0';
}

// Extract characters from a single LFN entry (simplified to ASCII)
static void extract_lfn_part(const fat32_lfn_entry_t *lfn, char *lfn_buf) {
    kernek_int32 idx = ((lfn->order & 0x3F) - 1) * 13;
    if (idx < 0 || idx + 13 >= FAT32_MAX_FILENAME) return;

    kernek_uint16 chars[13];
    for (kernek_int32 i = 0; i < 5; i++) chars[i] = lfn->name1[i];
    for (kernek_int32 i = 0; i < 6; i++) chars[5 + i] = lfn->name2[i];
    for (kernek_int32 i = 0; i < 2; i++) chars[11 + i] = lfn->name3[i];

    for (kernek_int32 i = 0; i < 13; i++) {
        if (chars[i] == 0x0000 || chars[i] == 0xFFFF) {
            lfn_buf[idx + i] = '\0';
            break;
        }
        lfn_buf[idx + i] = (char)(chars[i] & 0xFF);
    }
}

// Mount FAT32 partition (sector_buf must be at least 512 bytes)
kernek_int32 fat32_mount(fat32_fs_t *fs, void *dev_ctx, fat32_read_sectors_fn read_fn, kernek_uint64 partition_lba, void *sector_buf) {
    if (!fs || !read_fn || !sector_buf) return -1;

    if (read_fn(dev_ctx, partition_lba, 1, sector_buf) != 0) {
        return -2;
    }

    fat32_bpb_t *bpb = (fat32_bpb_t *)sector_buf;
    if (bpb->bytes_per_sector == 0 || bpb->sectors_per_cluster == 0 || bpb->fat_size_32 == 0) {
        return -3; // Invalid FAT32 BPB
    }

    fs->dev_ctx             = dev_ctx;
    fs->read_sectors        = read_fn;
    fs->partition_lba       = partition_lba;
    fs->bytes_per_sector    = bpb->bytes_per_sector;
    fs->sectors_per_cluster = bpb->sectors_per_cluster;
    fs->bytes_per_cluster   = fs->bytes_per_sector * fs->sectors_per_cluster;
    fs->fat_start_lba       = partition_lba + bpb->reserved_sector_count;
    fs->data_start_lba      = fs->fat_start_lba + ((kernek_uint64)bpb->num_fats * bpb->fat_size_32);
    fs->root_cluster        = bpb->root_cluster;

    return 0;
}

// Find a file or directory inside a single directory cluster chain (cluster_buf >= bytes_per_cluster)
kernek_int32 fat32_find_in_dir(fat32_fs_t *fs, kernek_uint32 dir_cluster, const char *target_name, fat32_file_info_t *out_info, void *cluster_buf) {
    kernek_uint32 cluster = dir_cluster;
    char lfn_name[FAT32_MAX_FILENAME];
    kernek_uint8 has_lfn = 0;

    k_memset(lfn_name, 0, FAT32_MAX_FILENAME);

    while (cluster < FAT32_EOC && cluster >= 2) {
        kernek_uint64 lba = cluster_to_lba(fs, cluster);
        if (fs->read_sectors(fs->dev_ctx, lba, fs->sectors_per_cluster, cluster_buf) != 0) {
            return -1;
        }

        kernek_uint32 entries_count = fs->bytes_per_cluster / sizeof(fat32_dir_entry_t);
        fat32_dir_entry_t *entries = (fat32_dir_entry_t *)cluster_buf;

        for (kernek_uint32 i = 0; i < entries_count; i++) {
            kernek_uint8 first_byte = entries[i].name[0];
            if (first_byte == 0x00) return -2; // End of directory entries
            if (first_byte == 0xE5) {          // Deleted entry
                has_lfn = 0;
                continue;
            }

            if (entries[i].attr == FAT32_ATTR_LFN) {
                if (first_byte & 0x40) {
                    k_memset(lfn_name, 0, FAT32_MAX_FILENAME);
                }
                extract_lfn_part((fat32_lfn_entry_t *)&entries[i], lfn_name);
                has_lfn = 1;
                continue;
            }

            if (entries[i].attr & FAT32_ATTR_VOLUME_ID) {
                has_lfn = 0;
                continue;
            }

            char current_name[FAT32_MAX_FILENAME];
            if (has_lfn && lfn_name[0] != '\0') {
                k_memcpy(current_name, lfn_name, FAT32_MAX_FILENAME);
            } else {
                parse_short_name(entries[i].name, current_name);
            }
            has_lfn = 0;

            if (str_eq_nocase(current_name, target_name)) {
                if (out_info) {
                    k_memcpy(out_info->name, current_name, FAT32_MAX_FILENAME);
                    out_info->first_cluster = ((kernek_uint32)entries[i].fst_clus_hi << 16) | entries[i].fst_clus_lo;
                    out_info->size          = entries[i].file_size;
                    out_info->attr          = entries[i].attr;
                }
                return 0;
            }
        }

        cluster = get_next_cluster(fs, cluster, cluster_buf);
    }

    return -2; // Not found
}

// Open file by full path (e.g. "/EFI/BOOT/kernek.elf")
kernek_int32 fat32_open_path(fat32_fs_t *fs, const char *path, fat32_file_info_t *out_info, void *cluster_buf) {
    if (!fs || !path || !out_info || !cluster_buf) return -1;

    kernek_uint32 current_cluster = fs->root_cluster;
    char component[FAT32_MAX_FILENAME];
    const char *p = path;

    while (*p == '/') p++;

    while (*p != '\0') {
        kernek_int32 len = 0;
        while (*p != '\0' && *p != '/' && len < FAT32_MAX_FILENAME - 1) {
            component[len++] = *p++;
        }
        component[len] = '\0';
        while (*p == '/') p++;

        if (fat32_find_in_dir(fs, current_cluster, component, out_info, cluster_buf) != 0) {
            return -2;
        }

        if (*p != '\0' && !(out_info->attr & FAT32_ATTR_DIRECTORY)) {
            return -3; // Intermediate path component is not a directory
        }

        current_cluster = out_info->first_cluster;
    }

    return 0;
}

// Read entire file into out_buffer
kernek_int32 fat32_read_file(fat32_fs_t *fs, const fat32_file_info_t *file, void *out_buffer, kernek_uint32 max_bytes, void *cluster_buf) {
    if (!fs || !file || !out_buffer || !cluster_buf) return -1;
    if (file->attr & FAT32_ATTR_DIRECTORY) return -2;

    kernek_uint32 bytes_to_read = (file->size < max_bytes) ? file->size : max_bytes;
    kernek_uint32 bytes_read = 0;
    kernek_uint32 cluster = file->first_cluster;
    kernek_uint8 *dst = (kernek_uint8 *)out_buffer;

    while (bytes_read < bytes_to_read && cluster < FAT32_EOC && cluster >= 2) {
        kernek_uint64 lba = cluster_to_lba(fs, cluster);
        if (fs->read_sectors(fs->dev_ctx, lba, fs->sectors_per_cluster, cluster_buf) != 0) {
            return -3;
        }

        kernek_uint32 chunk = bytes_to_read - bytes_read;
        if (chu#include <fs/fat32/fat32.h>

// Internal freestanding utilities
static void k_memcpy(void *dst, const void *src, kernek_uint64 n) {
    kernek_uint8 *d = (kernek_uint8 *)dst;
    const kernek_uint8 *s = (const kernek_uint8 *)src;
    while (n--) *d++ = *s++;
}

static void k_memset(void *dst, kernek_uint8 val, kernek_uint64 n) {
    kernek_uint8 *d = (kernek_uint8 *)dst;
    while (n--) *d++ = val;
}

static char to_upper(char c) {
    if (c >= 'a' && c <= 'z') return (char)(c - ('a' - 'A'));
    return c;
}

static kernek_int32 str_eq_nocase(const char *a, const char *b) {
    while (*a && *b) {
        if (to_upper(*a) != to_upper(*b)) return 0;
        a++;
        b++;
    }
    return (*a == 0 && *b == 0);
}

// Convert cluster number to LBA sector address
static kernek_uint64 cluster_to_lba(const fat32_fs_t *fs, kernek_uint32 cluster) {
    return fs->data_start_lba + (kernek_uint64)(cluster - 2) * fs->sectors_per_cluster;
}

// Fetch the next cluster in the chain from the FAT table
static kernek_uint32 get_next_cluster(fat32_fs_t *fs, kernek_uint32 current_cluster, void *sector_buf) {
    kernek_uint32 fat_offset = current_cluster * 4;
    kernek_uint64 fat_sector = fs->fat_start_lba + (fat_offset / fs->bytes_per_sector);
    kernek_uint32 ent_offset = fat_offset % fs->bytes_per_sector;

    if (fs->read_sectors(fs->dev_ctx, fat_sector, 1, sector_buf) != 0) {
        return FAT32_EOC;
    }

    kernek_uint32 table_val = *(kernek_uint32 *)((kernek_uint8 *)sector_buf + ent_offset);
    return table_val & 0x0FFFFFFF; // Upper 4 bits are reserved
}

// Convert 11-byte 8.3 filename into standard null-terminated string
static void parse_short_name(const kernek_uint8 raw[11], char *out_name) {
    kernek_int32 pos = 0;
    for (kernek_int32 i = 0; i < 8; i++) {
        if (raw[i] == ' ') break;
        out_name[pos++] = (char)raw[i];
    }
    if (raw[8] != ' ') {
        out_name[pos++] = '.';
        for (kernek_int32 i = 8; i < 11; i++) {
            if (raw[i] == ' ') break;
            out_name[pos++] = (char)raw[i];
        }
    }
    out_name[pos] = '\0';
}

// Extract characters from a single LFN entry (simplified to ASCII)
static void extract_lfn_part(const fat32_lfn_entry_t *lfn, char *lfn_buf) {
    kernek_int32 idx = ((lfn->order & 0x3F) - 1) * 13;
    if (idx < 0 || idx + 13 >= FAT32_MAX_FILENAME) return;

    kernek_uint16 chars[13];
    for (kernek_int32 i = 0; i < 5; i++) chars[i] = lfn->name1[i];
    for (kernek_int32 i = 0; i < 6; i++) chars[5 + i] = lfn->name2[i];
    for (kernek_int32 i = 0; i < 2; i++) chars[11 + i] = lfn->name3[i];

    for (kernek_int32 i = 0; i < 13; i++) {
        if (chars[i] == 0x0000 || chars[i] == 0xFFFF) {
            lfn_buf[idx + i] = '\0';
            break;
        }
        lfn_buf[idx + i] = (char)(chars[i] & 0xFF);
    }
}

// Mount FAT32 partition (sector_buf must be at least 512 bytes)
kernek_int32 fat32_mount(fat32_fs_t *fs, void *dev_ctx, fat32_read_sectors_fn read_fn, kernek_uint64 partition_lba, void *sector_buf) {
    if (!fs || !read_fn || !sector_buf) return -1;

    if (read_fn(dev_ctx, partition_lba, 1, sector_buf) != 0) {
        return -2;
    }

    fat32_bpb_t *bpb = (fat32_bpb_t *)sector_buf;
    if (bpb->bytes_per_sector == 0 || bpb->sectors_per_cluster == 0 || bpb->fat_size_32 == 0) {
        return -3; // Invalid FAT32 BPB
    }

    fs->dev_ctx             = dev_ctx;
    fs->read_sectors        = read_fn;
    fs->partition_lba       = partition_lba;
    fs->bytes_per_sector    = bpb->bytes_per_sector;
    fs->sectors_per_cluster = bpb->sectors_per_cluster;
    fs->bytes_per_cluster   = fs->bytes_per_sector * fs->sectors_per_cluster;
    fs->fat_start_lba       = partition_lba + bpb->reserved_sector_count;
    fs->data_start_lba      = fs->fat_start_lba + ((kernek_uint64)bpb->num_fats * bpb->fat_size_32);
    fs->root_cluster        = bpb->root_cluster;

    return 0;
}

// Find a file or directory inside a single directory cluster chain (cluster_buf >= bytes_per_cluster)
kernek_int32 fat32_find_in_dir(fat32_fs_t *fs, kernek_uint32 dir_cluster, const char *target_name, fat32_file_info_t *out_info, void *cluster_buf) {
    kernek_uint32 cluster = dir_cluster;
    char lfn_name[FAT32_MAX_FILENAME];
    kernek_uint8 has_lfn = 0;

    k_memset(lfn_name, 0, FAT32_MAX_FILENAME);

    while (cluster < FAT32_EOC && cluster >= 2) {
        kernek_uint64 lba = cluster_to_lba(fs, cluster);
        if (fs->read_sectors(fs->dev_ctx, lba, fs->sectors_per_cluster, cluster_buf) != 0) {
            return -1;
        }

        kernek_uint32 entries_count = fs->bytes_per_cluster / sizeof(fat32_dir_entry_t);
        fat32_dir_entry_t *entries = (fat32_dir_entry_t *)cluster_buf;

        for (kernek_uint32 i = 0; i < entries_count; i++) {
            kernek_uint8 first_byte = entries[i].name[0];
            if (first_byte == 0x00) return -2; // End of directory entries
            if (first_byte == 0xE5) {          // Deleted entry
                has_lfn = 0;
                continue;
            }

            if (entries[i].attr == FAT32_ATTR_LFN) {
                if (first_byte & 0x40) {
                    k_memset(lfn_name, 0, FAT32_MAX_FILENAME);
                }
                extract_lfn_part((fat32_lfn_entry_t *)&entries[i], lfn_name);
                has_lfn = 1;
                continue;
            }

            if (entries[i].attr & FAT32_ATTR_VOLUME_ID) {
                has_lfn = 0;
                continue;
            }

            char current_name[FAT32_MAX_FILENAME];
            if (has_lfn && lfn_name[0] != '\0') {
                k_memcpy(current_name, lfn_name, FAT32_MAX_FILENAME);
            } else {
                parse_short_name(entries[i].name, current_name);
            }
            has_lfn = 0;

            if (str_eq_nocase(current_name, target_name)) {
                if (out_info) {
                    k_memcpy(out_info->name, current_name, FAT32_MAX_FILENAME);
                    out_info->first_cluster = ((kernek_uint32)entries[i].fst_clus_hi << 16) | entries[i].fst_clus_lo;
                    out_info->size          = entries[i].file_size;
                    out_info->attr          = entries[i].attr;
                }
                return 0;
            }
        }

        cluster = get_next_cluster(fs, cluster, cluster_buf);
    }

    return -2; // Not found
}

// Open file by full path (e.g. "/EFI/BOOT/kernek.elf")
kernek_int32 fat32_open_path(fat32_fs_t *fs, const char *path, fat32_file_info_t *out_info, void *cluster_buf) {
    if (!fs || !path || !out_info || !cluster_buf) return -1;

    kernek_uint32 current_cluster = fs->root_cluster;
    char component[FAT32_MAX_FILENAME];
    const char *p = path;

    while (*p == '/') p++;

    while (*p != '\0') {
        kernek_int32 len = 0;
        while (*p != '\0' && *p != '/' && len < FAT32_MAX_FILENAME - 1) {
            component[len++] = *p++;
        }
        component[len] = '\0';
        while (*p == '/') p++;

        if (fat32_find_in_dir(fs, current_cluster, component, out_info, cluster_buf) != 0) {
            return -2;
        }

        if (*p != '\0' && !(out_info->attr & FAT32_ATTR_DIRECTORY)) {
            return -3; // Intermediate path component is not a directory
        }

        current_cluster = out_info->first_cluster;
    }

    return 0;
}

// Read entire file into out_buffer
kernek_int32 fat32_read_file(fat32_fs_t *fs, const fat32_file_info_t *file, void *out_buffer, kernek_uint32 max_bytes, void *cluster_buf) {
    if (!fs || !file || !out_buffer || !cluster_buf) return -1;
    if (file->attr & FAT32_ATTR_DIRECTORY) return -2;

    kernek_uint32 bytes_to_read = (file->size < max_bytes) ? file->size : max_bytes;
    kernek_uint32 bytes_read = 0;
    kernek_uint32 cluster = file->first_cluster;
    kernek_uint8 *dst = (kernek_uint8 *)out_buffer;

    while (bytes_read < bytes_to_read && cluster < FAT32_EOC && cluster >= 2) {
        kernek_uint64 lba = cluster_to_lba(fs, cluster);
        if (fs->read_sectors(fs->dev_ctx, lba, fs->sectors_per_cluster, cluster_buf) != 0) {
            return -3;
        }

        kernek_uint32 chunk = bytes_to_read - bytes_read;
        if (chunk > fs->bytes_per_cluster) {
            chunk = fs->bytes_per_cluster;
        }

        k_memcpy(dst + bytes_read, cluster_buf, chunk);
        bytes_read += chunk;

        if (bytes_read < bytes_to_read) {
            cluster = get_next_cluster(fs, cluster, cluster_buf);
        }
    }

    return (kernek_int32)bytes_read;
}
nk > fs->bytes_per_cluster) {
            chunk = fs->bytes_per_cluster;
        }

        k_memcpy(dst + bytes_read, cluster_buf, chunk);
        bytes_read += chunk;

        if (bytes_read < bytes_to_read) {
            cluster = get_next_cluster(fs, cluster, cluster_buf);
        }
    }

    return (kernek_int32)bytes_read;
}
