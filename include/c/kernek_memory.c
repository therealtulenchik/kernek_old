#include <kernek_memory.h>

// Volatile byte stores keep the compiler from turning these loops back into
// a call to memset(), which does not exist in a freestanding kernel.
void kernek_memory_set(void *destination, kernek_uint8 value, kernek_uint64 count) {
    volatile kernek_uint8 *bytes = (volatile kernek_uint8 *)destination;

    while (count--) {
        *bytes++ = value;
    }
}

void kernek_memory_zero(void *destination, kernek_uint64 count) {
    kernek_memory_set(destination, 0, count);
}
