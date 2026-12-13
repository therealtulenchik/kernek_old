/*
 * fat32.h - public API of the read-only FAT32 driver.
 *
 * Design rules:
 *   - freestanding: no libc, only <kernek_types.h>
 *   - no dynamic allocation: the caller hands one work buffer to
 *     fat32_mount() and it is used for every later call
 *   - NOT thread-safe / re-entrant: all calls on one fat32_fs_t share the
 *     same work buffer, so serialize them (or use one fs object per thread)
 *
 * Typical use:
 *
 *     static kernek_uint8 work[8192];            // >= bytes_per_cluster
 *     fat32_fs_t fs;
 *     fat32_file_info_t f;
 *     kernek_uint32 got;
 *
 *     fat32_mount(&fs, disk, my_read, part_lba, work, sizeof(work));
 *     fat32_open_path(&fs, "/EFI/BOOT/kernek.elf", &f);
 *     fat32_read_file(&fs, &f, 0, dst, f.size, &got);
 */
#ifndef FAT32_H
#define FAT32_H

#include <kernek_types.h>
#include "fat32_defs.h"

/*
 * Block device callback: read `count` sectors starting at `lba` into
 * `buffer`. Must return 0 on success. The sector size used by the device
 * must match the FAT32 volume's bytes_per_sector (usually 512).
 */
typedef kernek_int32 (*fat32_read_sectors_fn)(void *dev_ctx, kernek_uint64 lba,
                                              kernek_uint32 count, void *buffer);

/* Mounted volume. Filled by fat32_mount(); treat as opaque afterwards. */
typedef struct {
    void                 *dev_ctx;
    fat32_read_sectors_fn read_sectors;

    void                 *work_buf;        /* caller-provided, >= 1 cluster   */
    kernek_uint32         work_buf_size;

    kernek_uint32         bytes_per_sector;
    kernek_uint32         sectors_per_cluster;
    kernek_uint32         bytes_per_cluster;
    kernek_uint32         cluster_count;   /* number of data clusters         */
    kernek_uint32         root_cluster;

    kernek_uint64         fat_start_lba;   /* absolute LBA of FAT #1          */
    kernek_uint64         data_start_lba;  /* absolute LBA of cluster 2       */
} fat32_fs_t;

/* One directory entry / opened file. */
typedef struct {
    char          name[FAT32_MAX_FILENAME];       /* long name if present     */
    char          short_name[FAT32_SHORT_NAME_BUF]; /* "NAME.EXT"             */
    kernek_uint32 first_cluster;                  /* 0 for empty files        */
    kernek_uint32 size;                           /* bytes (0 for directories)*/
    kernek_uint8  attr;                           /* FAT32_ATTR_* flags       */
} fat32_file_info_t;

/*
 * Directory iteration callback. Called once per visible entry (volume labels,
 * deleted entries and raw LFN entries are skipped). Return FAT32_ITER_CONTINUE
 * or FAT32_ITER_STOP.
 *
 * WARNING: the callback runs while the driver is using the work buffer. It
 * must NOT call any fat32_* function on the same fs. Copy the entry out and
 * use it after fat32_dir_foreach() returns.
 */
typedef kernek_int32 (*fat32_dir_visit_fn)(const fat32_file_info_t *entry, void *ctx);

/*
 * Mount the FAT32 volume that starts at `partition_lba`.
 * `work_buf` must be at least max(device sector size, bytes_per_cluster)
 * bytes; the driver keeps the pointer. Returns FAT32_OK or a FAT32_ERR_*.
 */
kernek_int32 fat32_mount(fat32_fs_t *fs, void *dev_ctx,
                         fat32_read_sectors_fn read_fn,
                         kernek_uint64 partition_lba,
                         void *work_buf, kernek_uint32 work_buf_size);

/* Call `visit` for each entry of the directory starting at `dir_cluster`. */
kernek_int32 fat32_dir_foreach(fat32_fs_t *fs, kernek_uint32 dir_cluster,
                               fat32_dir_visit_fn visit, void *ctx);

/*
 * Find `name` (case-insensitive; matches the long name or the 8.3 name) in
 * one directory. `out` may be 0 for a pure existence check.
 * Returns FAT32_OK or FAT32_ERR_NOT_FOUND / other error.
 */
kernek_int32 fat32_dir_find(fat32_fs_t *fs, kernek_uint32 dir_cluster,
                            const char *name, fat32_file_info_t *out);

/*
 * Resolve an absolute path such as "/EFI/BOOT/kernek.elf". "/" yields the
 * root directory. `out` contents are unspecified on error.
 */
kernek_int32 fat32_open_path(fat32_fs_t *fs, const char *path,
                             fat32_file_info_t *out);

/*
 * Read up to `length` bytes starting at byte `offset` of the file.
 * The number of bytes actually copied is stored in *bytes_read (0 at or past
 * EOF). On error *bytes_read still reports how much was copied before it.
 */
kernek_int32 fat32_read_file(fat32_fs_t *fs, const fat32_file_info_t *file,
                             kernek_uint32 offset,
                             void *out_buffer, kernek_uint32 length,
                             kernek_uint32 *bytes_read);

#endif /* FAT32_H */
