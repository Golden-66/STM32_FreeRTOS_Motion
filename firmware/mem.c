#include <stddef.h>

void* memcpy(void* destination, const void* source, size_t count) {
    unsigned char* out = destination;
    const unsigned char* in = source;
    for (size_t i = 0; i < count; ++i) out[i] = in[i];
    return destination;
}

void* memset(void* destination, int value, size_t count) {
    unsigned char* out = destination;
    for (size_t i = 0; i < count; ++i) out[i] = (unsigned char)value;
    return destination;
}

char* strncpy(char* destination, const char* source, size_t count) {
    size_t i = 0;
    for (; i < count && source[i]; ++i) destination[i] = source[i];
    for (; i < count; ++i) destination[i] = 0;
    return destination;
}
