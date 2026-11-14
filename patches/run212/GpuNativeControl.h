#pragma once
#include <stdint.h>

static inline bool gpuNativeControlPacket(unsigned opcode, const volatile uint32_t *data, unsigned words)
{
    if (!data && words) return false;
    switch (opcode) {
    case 0x17:
        return words == 1 && (data[0] & 3) && !(data[0] & ~UINT32_C(0x88000003));
    case 0x1b:
        return words == 2 ? data[0] == 2 && data[1] <= 0xffff :
            words == 1 && (data[0] == 1 || data[0] == 3 || data[0] == 4);
    case 0x3a:
        return words == 0;
    case 0x55:
        return words == 3 && !(data[2] & ~UINT32_C(0x003fffff)) && (data[2] >> 20) < 3 &&
            ((data[2] & 0xfffff) ? !(data[0] & 3) && (data[0] || data[1]) : !data[0] && !data[1]);
    case 0x59:
        return words == 1 && data[0] == 1;
    case 0x6d:
        return words == 3 && (data[0] == 1 || data[0] == 2 || data[0] == 4) &&
            data[1] >= 0x2000 && data[1] < 0x10000;
    default:
        return true;
    }
}
