#include "irq.h"
#define CORTEX_BASE 0xE0000000

#define NVIC_IRQ_SET_EN (CORTEX_BASE + 0xE100)
#define NVIC_IRQ_CLR_EN (CORTEX_BASE + 0xE180)
#define NVIC_IRQ_SET_PENDING (CORTEX_BASE + 0xE200)
#define NVIC_IRQ_CLR_PENDING (CORTEX_BASE + 0xE280)

static inline void NVIC_EnableIRQ(kernek_uint32 irq_number)
{
    mmio_write_32(NVIC_IRQ_SET_EN, (1 << irq_number));
    __DSB();
    __ISB();
}

static inline void NVIC_DisableIRQ(kernek_uint32 irq_number)
{
    mmio_write_32(NVIC_IRQ_CLR_EN, (1 << irq_number));
    __DSB();
    __ISB();
}

static inline void NVIC_SetPendingIRQ(kernek_uint32 irq_number)
{
    mmio_write_32(NVIC_IRQ_SET_PENDING, (1 << irq_number));
    __DSB();
    __ISB();
}

static inline void NVIC_ClearPendingIRQ(kernek_uint32 irq_number)
{
    mmio_write_32(NVIC_IRQ_CLR_PENDING, (1 << irq_number));
    __DSB();
    __ISB();
}
static inline void __enable_irq()
{
    asm volatile("cpsie i" : : : "memory");
}

static inline void __disable_irq()
{
    asm volatile("cpsid i" : : : "memory");
}