/*
 * fat32_dir.c - directory iteration, long file name (LFN) assembly, lookup.
 *
 * Long names are stored on disk as a run of LFN entries *before* the 8.3
 * entry they belong to, last part first:
 *
 *     [LFN #3 | 0x40] [LFN #2] [LFN #1] [8.3 entry]
 *
 * Every LFN entry carries a checksum of the 8.3 name; we only accept the long
 * name if the sequence is complete and the checksum matches, otherwise we
 * fall back to the short name (this is what happens when a tool that does not
 * understand LFN renames a file).
 *
 * Only ASCII is supported: UCS-2 characters >= 0x80 become '?'.
 */
#include "fat32_internal.h"

/* ---- Long name accumulator --------------------------------------------- */

typedef struct {
    char         name[FAT32_MAX_FILENAME];
    kernek_uint8 checksum;   /* checksum all parts must agree on             */
    kernek_uint8 expect;     /* sequence number of the next part (counts down;
                                0 = all parts received)                      */
    kernek_uint8 active;     /* 1 while a valid run is being collected       */
} lfn_state_t;

static void lfn_reset(lfn_state_t *lfn) {
    lfn->active = 0;
    lfn->expect = 0;
}

/* Feed one on-disk LFN entry into the accumulator. */
static void lfn_feed(lfn_state_t *lfn, const fat32_lfn_entry_t *e) {
    kernek_uint8 seq = e->order & FAT32_LFN_SEQ_MASK;

    if (seq == 0 || seq > FAT32_LFN_MAX_ENTRIES) {
        lfn_reset(lfn);
        return;
    }

    if (e->order & FAT32_LFN_LAST_FLAG) {
        /* First entry of a new run: start collecting. */
        fat32_memset(lfn->name, 0, sizeof(lfn->name));
        lfn->checksum = e->checksum;
        lfn->active   = 1;
    } else if (!lfn->active || seq != lfn->expect || e->checksum != lfn->checksum) {
        /* Out-of-order or foreign entry: discard what we had. */
        lfn_reset(lfn);
        return;
    }
    lfn->expect = (kernek_uint8)(seq - 1);

    /* Gather the 13 UCS-2 characters of this part. */
    kernek_uint16 chars[FAT32_LFN_CHARS_PER_ENTRY];
    for (kernek_uint32 i = 0; i < 5; i++) chars[i]      = e->name1[i];
    for (kernek_uint32 i = 0; i < 6; i++) chars[5 + i]  = e->name2[i];
    for (kernek_uint32 i = 0; i < 2; i++) chars[11 + i] = e->name3[i];

    kernek_uint32 base = (kernek_uint32)(seq - 1) * FAT32_LFN_CHARS_PER_ENTRY;
    for (kernek_uint32 i = 0; i < FAT32_LFN_CHARS_PER_ENTRY; i++) {
        kernek_uint16 c = chars[i];
        if (c == 0x0000 || c == 0xFFFF) break;               /* terminator/padding */
        if (base + i >= FAT32_MAX_FILENAME - 1) break;       /* keep room for '\0' */
        lfn->name[base + i] = (c < 0x80) ? (char)c : '?';
    }
}

/* ---- 8.3 name helpers --------------------------------------------------- */

/* Checksum of the 11-byte short name, as stored in LFN entries. */
static kernek_uint8 short_name_checksum(const kernek_uint8 *name) {
    kernek_uint8 sum = 0;
    for (kernek_uint32 i = 0; i < 11; i++) {
        sum = (kernek_uint8)(((sum & 1) ? 0x80 : 0) + (sum >> 1) + name[i]);
    }
    return sum;
}

/* "FOO     TXT" -> "FOO.TXT" */
static void short_name_to_str(const kernek_uint8 *raw, char *out) {
    kernek_uint32 pos = 0;

    for (kernek_uint32 i = 0; i < 8 && raw[i] != ' '; i++) out[pos++] = (char)raw[i];

    if (raw[8] != ' ') {
        out[pos++] = '.';
        for (kernek_uint32 i = 8; i < 11 && raw[i] != ' '; i++) out[pos++] = (char)raw[i];
    }
    out[pos] = '\0';                       /* at most 8 + 1 + 3 + 1 = 13 bytes */
}

/* ---- Entry -> fat32_file_info_t ----------------------------------------- */

static void build_info(const fat32_fs_t *fs, const fat32_dir_entry_t *de,
                       const lfn_state_t *lfn, fat32_file_info_t *info) {
    short_name_to_str(de->name, info->short_name);

    int lfn_ok = lfn->active && lfn->expect == 0 && lfn->name[0] != '\0'
              && lfn->checksum == short_name_checksum(de->name);

    fat32_strlcpy(info->name, lfn_ok ? lfn->name : info->short_name, FAT32_MAX_FILENAME);

    info->first_cluster = ((kernek_uint32)de->fst_clus_hi << 16) | de->fst_clus_lo;
    info->size          = de->file_size;
    info->attr          = de->attr;

    /* ".." of a first-level directory points to cluster 0 meaning "root". */
    if ((info->attr & FAT32_ATTR_DIRECTORY) && info->first_cluster == 0) {
        info->first_cluster = fs->root_cluster;
    }
}

/* ---- Public: iterate a directory ---------------------------------------- */

kernek_int32 fat32_dir_foreach(fat32_fs_t *fs, kernek_uint32 dir_cluster,
                               fat32_dir_visit_fn visit, void *ctx) {
    if (!fs || !visit) return FAT32_ERR_INVALID_ARG;
    if (!fat32_cluster_is_valid(fs, dir_cluster)) return FAT32_ERR_INVALID_ARG;

    lfn_state_t       lfn;
    fat32_file_info_t info;
    lfn_reset(&lfn);

    kernek_uint32 entries_per_cluster = fs->bytes_per_cluster / FAT32_DIR_ENTRY_SIZE;
    kernek_uint32 cluster = dir_cluster;

    /* A chain can never be longer than the number of clusters; this bound
     * stops us if a corrupted FAT contains a loop. */
    for (kernek_uint32 hops = 0; hops < fs->cluster_count; hops++) {
        kernek_int32 rc = fat32_read_cluster(fs, cluster);
        if (rc != FAT32_OK) return rc;

        for (kernek_uint32 i = 0; i < entries_per_cluster; i++) {
            fat32_dir_entry_t de;
            fat32_memcpy(&de, (const kernek_uint8 *)fs->work_buf
                              + (kernek_uint64)i * FAT32_DIR_ENTRY_SIZE, sizeof(de));

            if (de.name[0] == FAT32_DIR_END_MARK) return FAT32_OK;   /* end of dir */

            if (de.name[0] == FAT32_DIR_DELETED_MARK) {
                lfn_reset(&lfn);
                continue;
            }

            if ((de.attr & FAT32_ATTR_LFN_MASK) == FAT32_ATTR_LFN) {
                fat32_lfn_entry_t le;
                fat32_memcpy(&le, &de, sizeof(le));
                lfn_feed(&lfn, &le);
                continue;
            }

            if (de.attr & FAT32_ATTR_VOLUME_ID) {       /* volume label */
                lfn_reset(&lfn);
                continue;
            }

            build_info(fs, &de, &lfn, &info);
            lfn_reset(&lfn);

            if (visit(&info, ctx) == FAT32_ITER_STOP) return FAT32_OK;
        }

        /* Done with this cluster's data; the FAT lookup may reuse the buffer. */
        kernek_uint32 next;
        rc = fat32_next_cluster(fs, cluster, &next);
        if (rc != FAT32_OK) return rc;
        if (next == FAT32_CLUSTER_END) return FAT32_OK;
        cluster = next;
    }

    return FAT32_ERR_CORRUPT;                            /* looping chain */
}

/* ---- Public: find one entry by name ------------------------------------- */

typedef struct {
    const char        *target;
    fat32_file_info_t *out;      /* may be 0 */
    kernek_int32       found;
} find_ctx_t;

static kernek_int32 find_visit(const fat32_file_info_t *entry, void *ctx) {
    find_ctx_t *f = (find_ctx_t *)ctx;

    if (fat32_streq_nocase(entry->name, f->target) ||
        fat32_streq_nocase(entry->short_name, f->target)) {
        if (f->out) fat32_memcpy(f->out, entry, sizeof(*entry));
        f->found = 1;
        return FAT32_ITER_STOP;
    }
    return FAT32_ITER_CONTINUE;
}

kernek_int32 fat32_dir_find(fat32_fs_t *fs, kernek_uint32 dir_cluster,
                            const char *name, fat32_file_info_t *out) {
    if (!fs || !name) return FAT32_ERR_INVALID_ARG;

    find_ctx_t ctx;
    ctx.target = name;
    ctx.out    = out;
    ctx.found  = 0;

    kernek_int32 rc = fat32_dir_foreach(fs, dir_cluster, find_visit, &ctx);
    if (rc != FAT32_OK) return rc;
    return ctx.found ? FAT32_OK : FAT32_ERR_NOT_FOUND;
}
