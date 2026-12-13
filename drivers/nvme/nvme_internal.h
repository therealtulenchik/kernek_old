// nvme_internal.h - Private helpers shared by the driver sources.
// Barriers, MMIO accessors and tiny memory routines (no libc).

#ifndef NVME_INTERNAL_H
#define NVME_INTERNAL_H

#include "nvme_regs.h"

#define NVME_NULL ((void *)0)

// ---------------------------------------------------------------------------
// Barriers. All include a compiler barrier ("memory" clobber).
//   NVME_MB()  : full fence - used before every doorbell write so the
//                command (and PRP list) stores are visible to the device first.
//   NVME_RMB() : read fence - used after seeing the phase tag flip, before
//                reading the rest of the CQE.
// ---------------------------------------------------------------------------
#if defined(__x86_64__) || defined(__i386__)
  #define NVME_MB()         __asm__ volatile("mfence" ::: "memory")
  #define NVME_RMB()        __asm__ volatile("lfence" ::: "memory")
  #define NVME_CPU_RELAX()  __asm__ volatile("pause")
#elif defined(__aarch64__)
  #define NVME_MB()         __asm__ volatile("dsb sy" ::: "memory")
  #define NVME_RMB()        __asm__ volatile("dsb ld" ::: "memory")
  #define NVME_CPU_RELAX()  __asm__ volatile("yield")
#else
  #define NVME_MB()         __sync_synchronize()
  #define NVME_RMB()        __sync_synchronize()
  #define NVME_CPU_RELAX()  __asm__ volatile("" ::: "memory")
#endif

// ---------------------------------------------------------------------------
// MMIO (BAR0). Always volatile, always 32-bit.
// ---------------------------------------------------------------------------
static inline kernek_uint32 nvme_rd32(volatile kernek_uint8 *bar, kernek_uint32 off) {
    return *(volatile kernek_uint32 *)(bar + off);
}

static inline void nvme_wr32(volatile kernek_uint8 *bar, kernek_uint32 off, kernek_uint32 val) {
    *(volatile kernek_uint32 *)(bar + off) = val;
}

// ---------------------------------------------------------------------------
// Tiny memory helpers. Accesses go through volatile pointers so the compiler
// cannot turn the loops back into calls to memset()/memcpy() (which a
// freestanding kernel may not provide) and cannot elide writes to DMA memory.
// ---------------------------------------------------------------------------
static inline void nvme_memzero(void *dst, kernek_uint64 n) {
    volatile kernek_uint8 *d = (volatile kernek_uint8 *)dst;
    while (n--) *d++ = 0;
}

static inline void nvme_memcpy(void *dst, const void *src, kernek_uint64 n) {
    volatile kernek_uint8 *d = (volatile kernek_uint8 *)dst;
    const volatile kernek_uint8 *s = (const volatile kernek_uint8 *)src;
    while (n--) *d++ = *s++;
}

#endif // NVME_INTERNAL_H
