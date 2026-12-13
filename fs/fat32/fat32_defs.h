/*
 * fat32_defs.h - constants, attribute flags and error codes.
 *
 * Nothing in here depends on any other FAT32 header.
 */
#ifndef FAT32_DEFS_H
#define FAT32_DEFS_H

#include <kernek_types.h>

/* ---- Limits ------------------------------------------------------------ */

#define FAT32_MAX_FILENAME        256   /* long name buffer, incl. '\0'       */
#define FAT32_SHORT_NAME_BUF      13    /* "NAME....EXT" + '\0'               */

#define FAT32_MIN_SECTOR_SIZE     512
#define FAT32_MAX_SECTOR_SIZE     4096
#define FAT32_MAX_SECTORS_PER_CLUSTER 128

/* A volume with fewer clusters than this is FAT12/FAT16, not FAT32. */
#define FAT32_MIN_CLUSTERS        65525
#define FAT32_MAX_CLUSTERS        0x0FFFFFF5

/* ---- Boot sector ------------------------------------------------------- */

#define FAT32_BOOT_SIG_OFFSET     510
#define FAT32_BOOT_SIGNATURE      0xAA55

/* ---- FAT table entry values (low 28 bits are significant) -------------- */

#define FAT32_ENTRY_MASK          0x0FFFFFFF
#define FAT32_ENTRY_BAD           0x0FFFFFF7
#define FAT32_ENTRY_EOC_MIN       0x0FFFFFF8   /* 0x0FFFFFF8..0x0FFFFFFF = end */

/* Value returned by fat32_next_cluster() when the chain ends. */
#define FAT32_CLUSTER_END         0x0FFFFFFF

/* ---- Directory entries ------------------------------------------------- */

#define FAT32_DIR_ENTRY_SIZE      32
#define FAT32_DIR_END_MARK        0x00   /* this and all following are free   */
#define FAT32_DIR_DELETED_MARK    0xE5

#define FAT32_ATTR_READ_ONLY      0x01
#define FAT32_ATTR_HIDDEN         0x02
#define FAT32_ATTR_SYSTEM         0x04
#define FAT32_ATTR_VOLUME_ID      0x08
#define FAT32_ATTR_DIRECTORY      0x10
#define FAT32_ATTR_ARCHIVE        0x20
#define FAT32_ATTR_LFN            0x0F   /* RO|HIDDEN|SYSTEM|VOLUME_ID        */
#define FAT32_ATTR_LFN_MASK       0x3F   /* compare (attr & mask) == ATTR_LFN */

#define FAT32_LFN_LAST_FLAG       0x40   /* set on the first LFN entry on disk */
#define FAT32_LFN_SEQ_MASK        0x1F
#define FAT32_LFN_MAX_ENTRIES     20     /* 20 * 13 chars >= 255              */
#define FAT32_LFN_CHARS_PER_ENTRY 13

/* ---- Return codes (0 = success, negative = error) ---------------------- */

#define FAT32_OK                  0
#define FAT32_ERR_INVALID_ARG    (-1)   /* NULL pointer, bad parameter        */
#define FAT32_ERR_IO             (-2)   /* sector read callback failed        */
#define FAT32_ERR_BAD_FS         (-3)   /* boot sector / BPB failed validation*/
#define FAT32_ERR_BUF_TOO_SMALL  (-4)   /* work buffer < one cluster          */
#define FAT32_ERR_NOT_FOUND      (-5)
#define FAT32_ERR_NOT_DIR        (-6)
#define FAT32_ERR_IS_DIR         (-7)
#define FAT32_ERR_CORRUPT        (-8)   /* broken / looping cluster chain     */
#define FAT32_ERR_NAME_TOO_LONG  (-9)

/* ---- Directory iteration callback results ------------------------------ */

#define FAT32_ITER_CONTINUE       0
#define FAT32_ITER_STOP           1

#endif /* FAT32_DEFS_H */
