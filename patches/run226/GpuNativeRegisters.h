#pragma once
#include <stdint.h>

static inline bool gpuNativeWritableRegisters(unsigned first, unsigned count)
{
    if (!count) return false;
    return (first >= 0x2000 && first < 0x10000 && count <= 0x10000 - first) ||
        (first >= 0x82a && first < 0x82e && count <= 0x82e - first) ||
        (first >= 0x830 && first < 0x835 && count <= 0x835 - first);
}

static inline bool gpuNativeReadableRegisters(unsigned first, unsigned count)
{
    return gpuNativeWritableRegisters(first, count) ||
        (count && first >= 0x8e7 && first < 0x8e9 && count <= 0x8e9 - first) ||
        (count && first >= 0x380 && first < 0x396 && count <= 0x396 - first);
}
