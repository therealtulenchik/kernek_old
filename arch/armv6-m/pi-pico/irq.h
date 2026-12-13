#ifndef IRQ_H
#define IRQ_H
#include <kernek_types.h>

static inline void NVIC_EnableIRQ(kernek_uint32 irq_number);
static inline void NVIC_DisableIRQ(kernek_uint32 irq_number);
static inline void NVIC_SetPendingIRQ(kernek_uint32 irq_number);
static inline void NVIC_ClearPendingIRQ(kernek_uint32 irq_number);

static inline void __enable_irq();
static inline void __disable_irq();

#endif