#ifndef KERNEK_MEMORY_H
#define KERNEK_MEMORY_H

#include <kernek_types.h>

/* Freestanding memory helpers shared by all drivers. */
void kernek_memory_set(void *destination, kernek_uint8 value, kernek_uint64 count);
void kernek_memory_zero(void *destination, kernek_uint64 count);

#endif
