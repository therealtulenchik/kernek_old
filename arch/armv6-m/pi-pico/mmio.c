#include "mmio.h"

#define XOR_OFFSET 0x1000
#define SET_OFFSET 0x2000
#define CLR_OFFSET 0x3000

static inline void mmio_write32(kernek_uint32 addr, kernek_int32 value)
{
    *(volatile kernek_uint32 *)addr = value;
}
static inline kernek_int32 mmio_read32(kernek_uint32 addr)
{
    return *(volatile kernek_uint32 *)addr;
}
static inline void setBits(kernek_uint32 addr, kernek_int32 value)
{
    mmio_write32(addr + SET_OFFSET, value);
}
static inline void invertBits(kernek_uint32 addr, kernek_int32 value)
{
    mmio_write32(addr + XOR_OFFSET, value);
}
static inline void clearBits(kernek_uint32 addr, kernek_int32 value)
{
    mmio_write32(addr + CLR_OFFSET, value);
}

static inline void __DMB()
{
    asm volatile("dmb" : : : "memory");
}

static inline void __DSB()
{
    asm volatile("dsb" : : : "memory");
}

static inline void __ISB()
{
    asm volatile("isb" : : : "memory");
}