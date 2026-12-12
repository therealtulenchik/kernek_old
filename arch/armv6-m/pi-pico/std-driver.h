#ifndef PICO_STD_DRIVER_H
#define PICO_STD_DRIVER_H

#include "include/kernek_types.h"

#define GPIO_IN (*(volatile kernek_int32 *)0xD0000004)

kernek_uint8 read_pin(kernek_int32 id);

void init_pin(kernek_int32 id);

#endif