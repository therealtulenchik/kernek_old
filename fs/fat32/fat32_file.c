/*
 * fat32_file.c - reading file contents by following the cluster chain.
 */
#include "fat32_internal.h"

kernek_int32 fat32_read_file(fat32_fs_t *fs, const fat32_file_info_t *file,
                             kernek_uint32 offset,
                             void *out_buffer, kernek_uint32 length,
                             kernek_uint32 *bytes_read) {
    if (!fs || !file || !out_buffer || !bytes_read) return FAT32_ERR_INVALID_ARG;
    *bytes_read = 0;

    if (file->attr & FAT32_ATTR_DIRECTORY) return FAT32_ERR_IS_DIR;

    /* Nothing to do at/after EOF (also covers empty files). */
    if (offset >= file->size || length == 0) return FAT32_OK;

    /* Clamp to the end of the file. */
    kernek_uint32 remaining = file->size - offset;
    if (length > remaining) length = remaining;

    kernek_uint32 cluster = file->first_cluster;
    if (!fat32_cluster_is_valid(fs, cluster)) return FAT32_ERR_CORRUPT;

    /* Skip whole clusters that lie before `offset`. */
    kernek_uint32 skip   = offset / fs->bytes_per_cluster;
    kernek_uint32 within = offset % fs->bytes_per_cluster;

    for (kernek_uint32 i = 0; i < skip; i++) {
        kernek_uint32 next;
        kernek_int32 rc = fat32_next_cluster(fs, cluster, &next);
        if (rc != FAT32_OK) return rc;
        if (next == FAT32_CLUSTER_END) return FAT32_ERR_CORRUPT;  /* chain shorter than size */
        cluster = next;
    }

    /* Copy cluster by cluster through the work buffer. */
    kernek_uint8 *dst  = (kernek_uint8 *)out_buffer;
    kernek_uint32 done = 0;

    while (done < length) {
        kernek_int32 rc = fat32_read_cluster(fs, cluster);
        if (rc != FAT32_OK) return rc;

        kernek_uint32 chunk = fs->bytes_per_cluster - within;
        if (chunk > length - done) chunk = length - done;

        fat32_memcpy(dst + done, (const kernek_uint8 *)fs->work_buf + within, chunk);
        done += chunk;
        within = 0;
        *bytes_read = done;                 /* progress is valid even if we fail later */

        if (done < length) {
            kernek_uint32 next;
            rc = fat32_next_cluster(fs, cluster, &next);
            if (rc != FAT32_OK) return rc;
            if (next == FAT32_CLUSTER_END) return FAT32_ERR_CORRUPT;
            cluster = next;
        }
    }

    return FAT32_OK;
}
