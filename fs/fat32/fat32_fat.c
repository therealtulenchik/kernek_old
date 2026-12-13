/*
 * fat32_fat.c - cluster numbering, cluster reads and FAT chain lookups.
 */
#include "fat32_internal.h"

kernek_int32 fat32_cluster_is_valid(const fat32_fs_t *fs, kernek_uint32 cluster) {
    /* Data clusters are numbered 2 .. cluster_count + 1. */
    return cluster >= 2 && cluster < fs->cluster_count + 2;
}

kernek_uint64 fat32_cluster_to_lba(const fat32_fs_t *fs, kernek_uint32 cluster) {
    return fs->data_start_lba
         + (kernek_uint64)(cluster - 2) * fs->sectors_per_cluster;
}

kernek_int32 fat32_read_cluster(fat32_fs_t *fs, kernek_uint32 cluster) {
    if (!fat32_cluster_is_valid(fs, cluster)) return FAT32_ERR_CORRUPT;

    if (fs->read_sectors(fs->dev_ctx, fat32_cluster_to_lba(fs, cluster),
                         fs->sectors_per_cluster, fs->work_buf) != 0) {
        return FAT32_ERR_IO;
    }
    return FAT32_OK;
}

kernek_int32 fat32_next_cluster(fat32_fs_t *fs, kernek_uint32 cluster,
                                kernek_uint32 *next) {
    if (!fat32_cluster_is_valid(fs, cluster)) return FAT32_ERR_CORRUPT;

    /* Each FAT32 entry is 4 bytes. cluster < 2^28, so this cannot overflow. */
    kernek_uint32 fat_offset = cluster * 4;
    kernek_uint64 fat_sector = fs->fat_start_lba + (fat_offset / fs->bytes_per_sector);
    kernek_uint32 ent_offset = fat_offset % fs->bytes_per_sector;

    if (fs->read_sectors(fs->dev_ctx, fat_sector, 1, fs->work_buf) != 0) {
        return FAT32_ERR_IO;
    }

    /* bytes_per_sector is a power of two >= 512, so a 4-byte entry never
     * straddles a sector boundary. */
    kernek_uint32 entry =
        fat32_rd32((const kernek_uint8 *)fs->work_buf + ent_offset) & FAT32_ENTRY_MASK;

    if (entry >= FAT32_ENTRY_EOC_MIN) {
        *next = FAT32_CLUSTER_END;
        return FAT32_OK;
    }
    if (!fat32_cluster_is_valid(fs, entry)) {
        return FAT32_ERR_CORRUPT;          /* free (0), reserved, or bad (0x0FFFFFF7) */
    }

    *next = entry;
    return FAT32_OK;
}
