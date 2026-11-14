#pragma once
#include "GpuNativeControl.h"
#include "GpuNativeRegisters.h"
#include "GpuNativeRegisterRead.h"

static inline uint64_t gpuNativeAddress(const volatile uint32_t *data, unsigned index)
{
    return uint64_t(data[index]) | uint64_t(data[index + 1]) << 32;
}

template <class Port>
static bool gpuNativePoll(Port &port, unsigned kind, uint64_t address)
{
    if (kind == 0) return address <= UINT32_MAX && gpuNativeReadableRegisters(unsigned(address), 1);
    if (kind == 1) return port.range(address, 4, false);
    return kind == 2 ? address < 8 : kind == 3 && address < 8;
}

template <class Port>
static bool gpuNativeEvent(Port &port, const volatile uint32_t *data, unsigned words)
{
    if (!words || (data[0] & ~UINT32_C(0x897f70ff))) return false;
    const unsigned source = (data[0] >> 20) & 7;
    if (source > 4) return false;
    if (!(data[0] & (1U << 27))) {
        return words == 1 || (words == 3 && (data[0] & (1U << 19)) &&
            port.range(gpuNativeAddress(data, 1), 4, false));
    }
    if (data[0] & (1U << 24)) {
        if (data[0] & 0x7000) return false;
        const unsigned expected = source == 0 ? 3 : source == 1 ? 4 : 2;
        return source < 4 && words == expected && data[1] < 8;
    }
    if (words < 3) return false;
    if (data[0] & 0x7000)
        return words == 3 && port.range(gpuNativeAddress(data, 1), 24, true);
    unsigned bytes = source == 0 ? 4 : 8;
    const unsigned expected = source == 0 ? 4 : source == 1 || source == 4 ? 5 : 3;
    if (words != expected) return false;
    if (source == 4) {
        if (!gpuNativeReadableRegisters(data[3], data[4])) return false;
        bytes = data[4] * 4;
    }
    return port.range(gpuNativeAddress(data, 1), bytes, true);
}

template <class Port>
static bool gpuNativeResources(Port &port, const volatile uint32_t *data, unsigned words)
{
    if (words < 2 || data[0] > (words - 2) / 2) return false;
    const unsigned second = 1 + data[0] * 2;
    const unsigned brCount = data[second] & 0xffffff;
    if ((data[second] & ~UINT32_C(0x87ffffff)) || brCount != (words - second - 1) / 2 ||
        (words - second - 1) % 2) return false;
    for (unsigned index = 1; index < words; index += 2) {
        if (index == second) { index--; continue; }
        const uint64_t value = gpuNativeAddress(data, index);
        const unsigned encoding = unsigned(value >> 62);
        if (encoding != 0 && !(index < second && encoding == 2)) return false;
        const uint64_t address = value & UINT64_C(0x3ffffffffffffffe);
        if (!port.range(address, 4, (value & 1) != 0)) return false;
    }
    return true;
}

template <class Port>
static bool gpuNativeIndirectDraw(Port &port, const volatile uint32_t *data, unsigned words)
{
    if (words < 6 || (data[1] & ~UINT32_C(0x003fff0f))) return false;
    const unsigned operation = data[1] & 15;
    const bool indexed = operation == 4 || operation == 7;
    const bool counted = operation == 6 || operation == 7;
    if (operation != 2 && operation != 4 && operation != 6 && operation != 7) return false;
    if (words != (indexed ? counted ? 11U : 9U : counted ? 8U : 6U)) return false;
    const unsigned indexSize = (data[0] >> 10) & 3;
    if (indexSize > 2) return false;
    if (indexed && data[5] && !port.range(gpuNativeAddress(data, 3), uint64_t(data[5]) << indexSize, false)) return false;
    const unsigned indirect = indexed ? 6 : 3;
    if (counted && !port.range(gpuNativeAddress(data, indirect + 2), 4, false)) return false;
    const uint64_t count = data[2], stride = data[words - 1], element = indexed ? 20 : 16;
    return !count || (!(stride & 3) && (count == 1 || stride >= element) &&
        port.range(gpuNativeAddress(data, indirect), (count - 1) * stride + element, false));
}

template <class Port>
static bool gpuNativePacket(Port &port, unsigned opcode, const volatile uint32_t *data, unsigned words)
{
    if ((!data && words) || !gpuNativeControlPacket(opcode, data, words)) return false;
    switch (opcode) {
    case 0x10: return true;
    case 0x12: case 0x13: case 0x26: case 0x3a: return words == 0;
    case 0x17: case 0x1b: case 0x55: case 0x59: case 0x6d: return true;
    case 0x14:
        if (words < 3 || (data[0] & ~0x13U) || (data[0] & 3) > 2) return false;
        if (data[0] & 16) return words == 3 && data[1] < 8 && data[2] == 0 && (data[0] & 3) == 2;
        return words == ((data[0] & 3) == 2 ? 3U : (data[0] & 3) == 1 ? 5U : 4U) &&
            port.range(gpuNativeAddress(data, 1), (data[0] & 3) == 0 ? 4 : 8, false);
    case 0x18: return gpuNativeResources(port, data, words);
    case 0x19: case 0x1a: case 0x1d: case 0x23: case 0x63: case 0x64: case 0x6c:
        return words == 1 && data[0] <= 1;
    case 0x1c: return words == 1 && !(data[0] & ~0xf00000ffU) && (data[0] >> 28) <= 2;
    case 0x21:
        if (words != 3 || (data[0] & ~0xff8bffffU)) return false;
        if (data[0] & (1U << 19)) { if ((data[0] & 0x3ffff) >= 8) return false; }
        else if (!gpuNativeWritableRegisters(data[0] & 0x3ffff, 1)) return false;
        return (!(data[0] & (1U << 31)) || gpuNativeReadableRegisters(data[1], 1)) &&
            (!(data[0] & (1U << 30)) || gpuNativeReadableRegisters(data[2], 1));
    case 0x24: {
        if (words != 6) return false;
        const uint64_t address = gpuNativeAddress(data, 2);
        return address <= UINT64_MAX - data[4] && port.range(address + data[4], 4, false);
    }
    case 0x28: return words == 3 && port.range(gpuNativeAddress(data, 1), 16, false);
    case 0x29:
        return words == 6 && ((data[0] >> 10) & 3) < 3 &&
            (!data[3] || port.range(gpuNativeAddress(data, 1), uint64_t(data[3]) << ((data[0] >> 10) & 3), false)) &&
            port.range(gpuNativeAddress(data, 4), 20, false);
    case 0x2a: return gpuNativeIndirectDraw(port, data, words);
    case 0x2c: return words == 1 && (data[0] == 0 || data[0] == 1 || data[0] == 3);
    case 0x2e: {
        if ((words != 4 && words != 5) || (data[0] & ~0x17ffffffU) ||
            words != ((data[0] & (1U << 28)) ? 5U : 4U)) return false;
        const unsigned start = words == 5 ? 2 : 1;
        for (unsigned index = start; index < words; index++) if (data[index] & 3) return false;
        return true;
    }
    case 0x31: return words == 1 && data[0] == 0;
    case 0x32: case 0x34: {
        if (words < 3) return false;
        const unsigned source = (data[0] >> 16) & 3, units = data[0] >> 22;
        if (source == 0) return data[1] == 0 && data[2] == 0;
        if (source == 2) return words == 3 && (!units || port.range(gpuNativeAddress(data, 1), uint64_t(units) * 4, false));
        return words == 3;
    }
    case 0x33: return words == 4 && data[0] == 0;
    case 0x35: return words == 1;
    case 0x38:
        if (words == 4) return true;
        return words == 7 && ((data[0] >> 10) & 3) < 3 &&
            (!data[6] || port.range(gpuNativeAddress(data, 4), uint64_t(data[6]) << ((data[0] >> 10) & 3), false));
    case 0x39:
        if (words == 3) return (data[0] & (1U << 31)) && !(data[0] & ~0x82000000U);
        return words == 1 && !(data[0] & 0x80080000U) &&
            ((data[0] & (1U << 18)) ? (data[0] & 0x3ffff) < 48 : gpuNativeReadableRegisters(data[0] & 0x3ffff, 1));
    case 0x3c:
        return words == 6 && !(data[0] & ~0x3fU) && (data[0] & 7) <= 6 &&
            gpuNativePoll(port, (data[0] >> 4) & 3, gpuNativeAddress(data, 1));
    case 0x3d: return words >= 3 && port.range(gpuNativeAddress(data, 0), uint64_t(words - 2) * 4, true);
    case 0x3e: return gpuNativeRegisterRead(port, data, words);
    case 0x3f: return words == 3 && data[2] && !(data[2] & ~0xfffffU);
    case 0x41: return words == 4 && data[0] == 0 && !(data[3] & 3) && port.range(gpuNativeAddress(data, 1), 12, false);
    case 0x42: {
        if (words != 3) return false;
        unsigned count = (data[0] >> 19) & 0x7ff;
        if (!count) count = 1;
        return gpuNativeWritableRegisters(data[0] & 0x3ffff, count) &&
            port.range(gpuNativeAddress(data, 1), uint64_t(count) * 4, false);
    }
    case 0x43:
        if (words % 3) return false;
        for (unsigned index = 0; index < words; index += 3) if (data[index] & ~0x3f77ffffU) return false;
        return true;
    case 0x44: return words == 6 && port.range(gpuNativeAddress(data, 0), 4, false) &&
        port.range(gpuNativeAddress(data, 2), 4, false);
    case 0x45:
        return words == 8 && !(data[0] & ~0x17fU) && (data[0] & 7) <= 6 &&
            gpuNativePoll(port, (data[0] >> 4) & 7, gpuNativeAddress(data, 1)) &&
            ((data[0] & 0x100) ? bool(port.range(gpuNativeAddress(data, 5), 4, true)) :
                data[6] == 0 && gpuNativeWritableRegisters(data[5], 1));
    case 0x46: return gpuNativeEvent(port, data, words);
    case 0x47: {
        if (words != 2 && words != 3) return false;
        const unsigned mode = data[0] >> 28;
        if (mode == 1 || mode == 3 || mode == 5)
            return words == 2 && !(data[1] & ~0xffffffU) && !(data[0] & (mode == 1 ? 0x0f03ffffU : 0x017fffffU));
        if (mode != 2 && mode != 4) return false;
        if (words != 3 || (data[2] & ~0xffffffU) || (data[0] & 0x0e7c0000U)) return false;
        if ((data[0] & (1U << 24)) ? (data[0] & 0x3ffff) >= 8 :
            !gpuNativeReadableRegisters(data[0] & 0x3ffff, 1)) return false;
        return mode == 4 || ((data[1] & (1U << 24)) ? (data[1] & ~0x01000007U) == 0 : gpuNativeReadableRegisters(data[1], 1));
    }
    case 0x49:
        return words == 4 && data[0] && data[0] <= 48 && data[1] < 48 && data[0] <= 48 - data[1] &&
            port.range(gpuNativeAddress(data, 2), uint64_t(data[0]) * 4, false);
    case 0x4a: case 0x4d: {
        if (words != 1 || (data[0] & ~(opcode == 0x4a ? 0x0f73ffffU : 0x0777ffffU))) return false;
        const unsigned count = ((data[0] >> 24) & 7) + 1, scratch = (data[0] >> 20) & 7;
        return count <= 8 - scratch && (opcode == 0x4a ? gpuNativeReadableRegisters(data[0] & 0x3ffff, count) :
            gpuNativeWritableRegisters(data[0] & 0x3ffff, count));
    }
    case 0x4c: return words >= 2 && !(data[0] & ~0x700000U) && words - 1 <= 8 - ((data[0] >> 20) & 7);
    case 0x4e: return words == 3 && (data[0] == 0x50 || data[0] == 0x150) && port.range(gpuNativeAddress(data, 1), 8, false);
    case 0x56:
        if (!words || words % 3) return false;
        for (unsigned index = 0; index < words; index += 3)
            if (data[index] < 8 || data[index] > 10 || !port.range(gpuNativeAddress(data, index + 1), 4, true)) return false;
        return true;
    case 0x5c:
        if (words % 2) return false;
        for (unsigned index = 0; index < words; index += 2) if (!gpuNativeWritableRegisters(data[index], 1)) return false;
        return true;
    case 0x62: return words == 2 && port.range(gpuNativeAddress(data, 0), 8, true);
    case 0x65: return words == 1 && (data[0] & (1U << 8) ? !(data[0] & ~0x101U) : !(data[0] & ~0xffU));
    case 0x73: {
        if ((words != 5 && words != 7 && words != 9) || (data[0] & ~0xe0000007U)) return false;
        const unsigned sources = (words - 3) / 2;
        if ((data[0] & 7) >> sources) return false;
        const unsigned bytes = (data[0] & (1U << 29)) ? 8 : 4;
        if (!port.range(gpuNativeAddress(data, 1), bytes, true)) return false;
        for (unsigned index = 3; index < words; index += 2) if (!port.range(gpuNativeAddress(data, index), bytes, false)) return false;
        return true;
    }
    case 0x75:
        return words == 5 && data[0] && port.range(gpuNativeAddress(data, 1), uint64_t(data[0]) * 4, false) &&
            port.range(gpuNativeAddress(data, 3), uint64_t(data[0]) * 4, true);
    default: return false;
    }
}
