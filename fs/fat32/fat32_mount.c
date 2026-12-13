/*
 * fat32_mount.c - boot sector parsing and validation.
 *
 * Every field that is later used as a divisor, a shift base or an array
 * bound is checked here, so a corrupted or non-FAT32 disk is rejected
 * before any other code touches it.
 */
#include "fat32_internal.h"

kernek_int32 fat32_mount(fat32_fs_t *fs, void *dev_ctx,
                         fat32_read_sectors_fn read_fn,
                         kernek_uint64 partition_lba,
                         void *work_buf, kernek_uint32 work_buf_size) {
    fat32_bpb_t bpb;

    if (!fs || !read_fn || !work_buf) return FAT32_ERR_INVALID_ARG;
    if (work_buf_size < FAT32_MIN_SECTOR_SIZE) return FAT32_ERR_BUF_TOO_SMALL;

    /* 1. Read the boot sector. */
    if (read_fn(dev_ctx, partition_lba, 1, work_buf) != 0) return FAT32_ERR_IO;

    const kernek_uint8 *raw = (const kernek_uint8 *)work_buf;

    /* 2. Boot signature 0x55 0xAA at bytes 510..511. */
    if (fat32_rd16(raw + FAT32_BOOT_SIG_OFFSET) != FAT32_BOOT_SIGNATURE) {
        return FAT32_ERR_BAD_FS;
    }

    /* Copy into a local struct: the buffer may be misaligned. */
    fat32_memcpy(&bpb, raw, sizeof(bpb));

    /* 3. Geometry sanity checks. */
    kernek_uint32 bps = bpb.bytes_per_sector;
    kernek_uint32 spc = bpb.sectors_per_cluster;

    if (!fat32_is_pow2(bps) || bps < FAT32_MIN_SECTOR_SIZE || bps > FAT32_MAX_SECTOR_SIZE)
        return FAT32_ERR_BAD_FS;
    if (!fat32_is_pow2(spc) || spc > FAT32_MAX_SECTORS_PER_CLUSTER)
        return FAT32_ERR_BAD_FS;
    if (bpb.reserved_sector_count == 0)
        return FAT32_ERR_BAD_FS;
    if (bpb.num_fats == 0 || bpb.num_fats > 4)
        return FAT32_ERR_BAD_FS;

    /* FAT12/16 fields must be zero on FAT32. */
    if (bpb.root_entry_count != 0 || bpb.fat_size_16 != 0 || bpb.fat_size_32 == 0)
        return FAT32_ERR_BAD_FS;

    /* 4. Volume size and region layout (64-bit math, no overflow). */
    kernek_uint64 total_sectors = bpb.total_sectors_16 ? bpb.total_sectors_16
                                                       : bpb.total_sectors_32;
    if (total_sectors == 0) return FAT32_ERR_BAD_FS;

    kernek_uint64 fat_sectors = (kernek_uint64)bpb.num_fats * bpb.fat_size_32;
    kernek_uint64 data_start_rel = (kernek_uint64)bpb.reserved_sector_count + fat_sectors;
    if (data_start_rel >= total_sectors) return FAT32_ERR_BAD_FS;

    kernek_uint64 cluster_count64 = (total_sectors - data_start_rel) / spc;
    if (cluster_count64 < FAT32_MIN_CLUSTERS || cluster_count64 > FAT32_MAX_CLUSTERS)
        return FAT32_ERR_BAD_FS;
    kernek_uint32 cluster_count = (kernek_uint32)cluster_count64;

    /* The FAT must be large enough to describe every cluster (entries 0..N+1). */
    if (((kernek_uint64)cluster_count + 2) * 4 > (kernek_uint64)bpb.fat_size_32 * bps)
        return FAT32_ERR_BAD_FS;

    /* Root directory cluster must be a real data cluster. */
    if (bpb.root_cluster < 2 || bpb.root_cluster >= cluster_count + 2)
        return FAT32_ERR_BAD_FS;

    /* 5. The work buffer must hold one full cluster. */
    kernek_uint32 bytes_per_cluster = bps * spc;     /* <= 4096 * 128, fits */
    if (work_buf_size < bytes_per_cluster) return FAT32_ERR_BUF_TOO_SMALL;

    /* 6. Everything checked - commit to the fs object. */
    fs->dev_ctx             = dev_ctx;
    fs->read_sectors        = read_fn;
    fs->work_buf            = work_buf;
    fs->work_buf_size       = work_buf_size;
    fs->bytes_per_sector    = bps;
    fs->sectors_per_cluster = spc;
    fs->bytes_per_cluster   = bytes_per_cluster;
    fs->cluster_count       = cluster_count;
    fs->root_cluster        = bpb.root_cluster;
    fs->fat_start_lba       = partition_lba + bpb.reserved_sector_count;
    fs->data_start_lba      = fs->fat_start_lba + fat_sectors;

    return FAT32_OK;
}
