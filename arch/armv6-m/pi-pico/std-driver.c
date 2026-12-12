#include "std-driver.h"

kernek_uint8 read_pin(kernek_int32 id)
{
    return (GPIO_IN >> 15) & 1;
}