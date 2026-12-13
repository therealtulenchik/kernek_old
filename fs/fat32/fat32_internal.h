/*
 * fat32_internal.h - private helpers shared by the driver's .c files.
 * Not part of the public API; do not include from outside the driver.
 */
#ifndef FAT32_INTERNAL_H
#define FAT32_INTERNAL_H

#include "fat32.h"
#include "fat32_disk.h"

/*
 * Build note: compile with -ffreestanding. If your compiler turns the loops
 * below into calls to memcpy/memset, add -fno-tree-loop-distribute-patterns
 * (GCC) or provide memcpy/memset in the kernel.
 */

/* ---- Little-endian byte readers (safe on any alignment) ---------------- */

static inline kernek_uint16 fat32_rd16(const kernek_uint8 *p) {
    return (kernek_uint16)((kernek_uint16)p[0] | ((kernek_uint16)p[1] << 8));
}

static inline kernek_uint32 fat32_rd32(const kernek_uint8 *p) {
    return (kernek_uint32)p[0]
         | ((kernek_uint32)p[1] << 8)
         | ((kernek_uint32)p[2] << 16)
         | ((kernek_uint32)p[3] << 24);
}

/* ---- Tiny freestanding string/memory helpers --------------------------- */

static inline void fat32_memcpy(void *dst, const void *src, kernek_uint64 n) {
    kernek_uint8 *d = (kernek_uint8 *)dst;
    const kernek_uint8 *s = (const kernek_uint8 *)src;
    while (n--) *d++ = *s++;
}

static inline void fat32_memset(void *dst, kernek_uint8 val, kernek_uint64 n) {
    kernek_uint8 *d = (kernek_uint8 *)dst;
    while (n--) *d++ = val;
}

static inline char fat32_toupper(char c) {
    return (c >= 'a' && c <= 'z') ? (char)(c - ('a' - 'A')) : c;
}

/* Case-insensitive (ASCII) string equality. */
static inline kernek_int32 fat32_streq_nocase(const char *a, const char *b) {
    while (*a && *b) {
        if (fat32_toupper(*a) != fat32_toupper(*b)) return 0;
        a++;
        b++;
    }
    return *a == 0 && *b == 0;
}

/* Copy at most dst_size-1 chars and always terminate. */
static inline void fat32_strlcpy(char *dst, const char *src, kernek_uint32 dst_size) {
    kernek_uint32 i = 0;
    if (dst_size == 0) return;
    while (i + 1 < dst_size && src[i]) {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

static inline kernek_int32 fat32_is_pow2(kernek_uint32 x) {
    return x != 0 && (x & (x - 1)) == 0;
}

/* ---- Cluster / FAT access (fat32_fat.c) -------------------------------- */

/* 1 if `cluster` is a legal data cluster number for this volume, else 0. */
kernek_int32 fat32_cluster_is_valid(const fat32_fs_t *fs, kernek_uint32 cluster);

/* Absolute LBA of the first sector of a (valid) cluster. */
kernek_uint64 fat32_cluster_to_lba(const fat32_fs_t *fs, kernek_uint32 cluster);

/* Read a whole cluster into fs->work_buf. */
kernek_int32 fat32_read_cluster(fat32_fs_t *fs, kernek_uint32 cluster);

/*
 * Look up the next cluster in the chain. On success *next is either a valid
 * cluster or FAT32_CLUSTER_END. Free/bad/out-of-range entries -> CORRUPT.
 * NOTE: this overwrites fs->work_buf (it reads a FAT sector into it).
 */
kernek_int32 fat32_next_cluster(fat32_fs_t *fs, kernek_uint32 cluster,
                                kernek_uint32 *next);

#endif /* FAT32_INTERNAL_H */
