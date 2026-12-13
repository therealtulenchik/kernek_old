#ifndef MMIO_H
#define MMIO_H

#include <kernek_types.h>

// ATOMIC ACCES TO REGISTERS
static inline void mmio_write32(kernek_uint32 addr, kernek_int32 value);
static inline kernek_int32 mmio_read32(kernek_uint32 addr);
static inline void setBits(kernek_uint32 addr, kernek_int32 value);
static inline void invertBits(kernek_uint32 addr, kernek_int32 value);
static inline void clearBits(kernek_uint32 addr, kernek_int32 value);

// RUNTIME BARIERS
static inline void __DMB();
static inline void __DSB();
static inline void __ISB();

#endif