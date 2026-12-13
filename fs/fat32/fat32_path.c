/*
 * fat32_path.c - resolve "/a/b/c" style paths to a file_info.
 */
#include "fat32_internal.h"

kernek_int32 fat32_open_path(fat32_fs_t *fs, const char *path,
                             fat32_file_info_t *out) {
    if (!fs || !path || !out) return FAT32_ERR_INVALID_ARG;

    char component[FAT32_MAX_FILENAME];
    const char *p = path;

    /* Start at the root directory. */
    fat32_strlcpy(out->name, "/", FAT32_MAX_FILENAME);
    out->short_name[0]  = '\0';
    out->first_cluster  = fs->root_cluster;
    out->size           = 0;
    out->attr           = FAT32_ATTR_DIRECTORY;

    while (*p == '/') p++;

    while (*p != '\0') {
        /* Everything we descend through must be a directory. */
        if (!(out->attr & FAT32_ATTR_DIRECTORY)) return FAT32_ERR_NOT_DIR;

        /* Split off the next component. */
        kernek_uint32 len = 0;
        while (*p != '\0' && *p != '/') {
            if (len >= FAT32_MAX_FILENAME - 1) return FAT32_ERR_NAME_TOO_LONG;
            component[len++] = *p++;
        }
        component[len] = '\0';
        while (*p == '/') p++;

        kernek_int32 rc = fat32_dir_find(fs, out->first_cluster, component, out);
        if (rc != FAT32_OK) return rc;
    }

    return FAT32_OK;
}
