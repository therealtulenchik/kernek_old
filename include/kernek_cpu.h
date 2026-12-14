#ifndef KERNEK_CPU_H
#define KERNEK_CPU_H

// Supported architectures: x86_64, aarch64, arm

// Spin-wait hint, also acts as a compiler barrier.
static inline void kernek_cpu_relax(void) {
#if defined(__x86_64__)
    __asm__ volatile ("pause" : : : "memory");
#elif defined(__aarch64__) || defined(__arm__)
    __asm__ volatile ("yield" : : : "memory");
#else
#error "kernek_cpu.h: unsupported architecture"
#endif
}

// Full memory barrier (CPU + compiler). Use before writing a doorbell or
// command-issue register after filling structures the device reads by DMA,
// and before reading data the device has just written.
static inline void kernek_memory_barrier(void) {
#if defined(__x86_64__)
    __asm__ volatile ("mfence" : : : "memory");
#elif defined(__aarch64__) || defined(__arm__)
    __asm__ volatile ("dsb sy" : : : "memory");
#else
#error "kernek_cpu.h: unsupported architecture"
#endif
}

#endif