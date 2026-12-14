#include <kernek_types.h>
#include <kernek_compare.h>

kernek_int8 kernek_compare_string(kernek_string a, kernek_string b) {
    while (*a && (*a == *b)) {
        a++;
        b++;
    }
    return (*a == *b);
}

kernek_int8 kernek_compare_int(kernek_int32 a, kernek_int32 b) {
    return (a == b);
}

kernek_int8 kernek_compare_uint(kernek_uint32 a, kernek_uint32 b) {
    return (a == b);
}