#pragma once
#include <stdint.h>

template <class Port>
static bool gpuNativeRegisterRead(Port &port, const volatile uint32_t *data, unsigned words)
{
    if (words != 3) return false;
    const unsigned first = data[0] & 0x3ffff;
    unsigned count = (data[0] >> 18) & 0xfff;
    if (!count) count = 1;
    if (data[0] & (1U << 30)) count = (count + 1) & ~1U;
    if (!((first >= 0x2000 && first < 0x10000 && count <= 0x10000 - first) ||
        (first >= 0x8e7 && first < 0x8e9 && count <= 0x8e9 - first))) return false;
    const uint64_t address = uint64_t(data[1]) | (uint64_t(data[2]) << 32);
    return port.range(address, uint64_t(count) * 4, true);
}

