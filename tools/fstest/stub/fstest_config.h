/* Included before anything else in each file system source built on the host:
   it stands in for config.h with an iPod Video's storage options, and takes
   the include guards of the target headers the stubs replace. */
#ifndef FSTEST_CONFIG_H
#define FSTEST_CONFIG_H

#define __CONFIG_H__
#define __STORAGE_H__
#define DEBUG_H
#define __PANIC_H__
#define LOGF_H

#define PLATFORM_NATIVE       (1<<0)
#define PLATFORM_HOSTED       (1<<1)
#define PLATFORM_ANDROID      (1<<2)
#define PLATFORM_SDL          (1<<3)
#define PLATFORM_GAME_CONSOLE (1<<4)
#define CONFIG_PLATFORM       PLATFORM_NATIVE

/* the storage macros as firmware/export/config.h has them */
#define STORAGE_ATA_NUM     0
#define STORAGE_MMC_NUM     1
#define STORAGE_SD_NUM      2
#define STORAGE_NAND_NUM    3
#define STORAGE_RAMDISK_NUM 4
#define STORAGE_USB_NUM     5
#define STORAGE_HOSTFS_NUM  6
#define STORAGE_MS_NUM      7
#define STORAGE_NUM_TYPES   8

/* runtime driver ids, combinable into a mask (event routing,
 * storage_drivers[]); not to be tested against CONFIG_STORAGE */
#define STORAGE_ATA_BIT     (1 << STORAGE_ATA_NUM)
#define STORAGE_MMC_BIT     (1 << STORAGE_MMC_NUM)
#define STORAGE_SD_BIT      (1 << STORAGE_SD_NUM)
#define STORAGE_NAND_BIT    (1 << STORAGE_NAND_NUM)
#define STORAGE_RAMDISK_BIT (1 << STORAGE_RAMDISK_NUM)
#define STORAGE_USB_BIT     (1 << STORAGE_USB_NUM)
 /* meant for APPLICATION targets (implicit for SIMULATOR) */
#define STORAGE_HOSTFS_BIT  (1 << STORAGE_HOSTFS_NUM)
#define STORAGE_MS_BIT      (1 << STORAGE_MS_NUM)

#define STORAGE_SLOT_BITS   4
#define STORAGE_MAX_SLOTS   8
/* type code of a slot: 0 means none / end of the list. type##_NUM is
 * pasted first: STORAGE_##type would form a poisoned name (see below) */
#define STORAGE_CODE(type)  STORAGE_CODE_(type##_NUM)
#define STORAGE_CODE_(num)  (STORAGE_##num + 1)
/* storage driver TYPE (ATA, MMC, SD, ...) at probe position idx */
#define STORAGE(idx, type)  (STORAGE_CODE(type) << (STORAGE_SLOT_BITS * (idx)))
/* type code at probe position idx of CONFIG_STORAGE, 0 past the end */
#define CONFIG_STORAGE_AT(idx) \
    (((CONFIG_STORAGE) >> (STORAGE_SLOT_BITS * (idx))) & 0xf)
/* the STORAGE_x_BIT of the driver at probe position idx, 0 past the end */
#define CONFIG_STORAGE_BIT_AT(idx) \
    ((1 << CONFIG_STORAGE_AT(idx)) >> 1)
/* does the target have storage driver TYPE (ATA, MMC, SD, ...) */
#define CONFIG_STORAGE_HAS(type) \
    (CONFIG_STORAGE_AT(0) == STORAGE_CODE(type) || \
     CONFIG_STORAGE_AT(1) == STORAGE_CODE(type) || \
     CONFIG_STORAGE_AT(2) == STORAGE_CODE(type) || \
     CONFIG_STORAGE_AT(3) == STORAGE_CODE(type) || \
     CONFIG_STORAGE_AT(4) == STORAGE_CODE(type) || \
     CONFIG_STORAGE_AT(5) == STORAGE_CODE(type) || \
     CONFIG_STORAGE_AT(6) == STORAGE_CODE(type) || \
     CONFIG_STORAGE_AT(7) == STORAGE_CODE(type))
/* all the target's drivers as a mask of STORAGE_x_BIT (event routing) */
#define CONFIG_STORAGE_MASK \
    (CONFIG_STORAGE_BIT_AT(0) | CONFIG_STORAGE_BIT_AT(1) | \
     CONFIG_STORAGE_BIT_AT(2) | CONFIG_STORAGE_BIT_AT(3) | \
     CONFIG_STORAGE_BIT_AT(4) | CONFIG_STORAGE_BIT_AT(5) | \
     CONFIG_STORAGE_BIT_AT(6) | CONFIG_STORAGE_BIT_AT(7))

#define CONFIG_STORAGE STORAGE(0, ATA)

#define HAVE_LBA48
#define HAVE_MULTIVOLUME
#define NUM_DRIVES            1
#define NUM_VOLUMES_PER_DRIVE 4
#define NUM_VOLUMES           (NUM_DRIVES * NUM_VOLUMES_PER_DRIVE)
#define NUM_CORES             1
#define CONFIG_CPU            0
#define ROCKBOX_LITTLE_ENDIAN 1
#define HZ                    100
#define CONFIG_RTC            1

#ifndef MEMORYSIZE
#define MEMORYSIZE 32 /* the owner's iPod; the Makefile may say less */
#endif
#define UNICODE32
#define ucschar_t unsigned int

#define ROCKBOX_DIR "/.rockbox"

/* lets fat.c mount a FAT32 volume smaller than the spec's minimum */
#define TEST_FAT

#define IBSS_ATTR
#define IDATA_ATTR
#define ICODE_ATTR
#define SHAREDBSS_ATTR
#define SHAREDDATA_ATTR
#define INIT_ATTR
#define NO_INLINE __attribute__((noinline))

#define IF_COP(...)
#define IF_COP_VOID(...) void
#define IF_PRIO(...)

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <limits.h>

/* debug.h, panic.h, logf.h */
#define DEBUGF(...)  do { } while (0)
#define LDEBUGF(...) do { } while (0)
#define logf(...)    do { } while (0)
void panicf(const char *fmt, ...) __attribute__((noreturn, format(printf, 1, 2)));

/* storage.h: the sectors of the image (host.c) */
#include "mv.h"
int storage_read_sectors(sector_t start, int count, void *buf);
int storage_write_sectors(sector_t start, int count, const void *buf);
int storage_driver_type(int drive);

/* string-extra.h wants it, macOS has none */
void *mempcpy(void *dst, const void *src, size_t n);

#endif /* FSTEST_CONFIG_H */
