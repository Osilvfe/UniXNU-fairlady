#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static uint64_t fairlady_root_le(const uint8_t *bytes, unsigned count)
{
    uint64_t value = 0;
    for (unsigned index = 0; index < count; index++) value |= (uint64_t)bytes[index] << (8 * index);
    return value;
}

static size_t fairlady_root_size(const uint8_t *source, size_t bytes)
{
    if (!source || bytes < 568 || memcmp(source, "VROOT01\0", 8) ||
        fairlady_root_le(source + 8, 4) != 1 || fairlady_root_le(source + 12, 4) != 160 ||
        fairlady_root_le(source + 16, 4) != 4096 || fairlady_root_le(source + 20, 4) ||
        memcmp(source + 544, "VRCMP001", 8) || fairlady_root_le(source + 560, 8) != bytes) return 0;
    const uint64_t blocks = fairlady_root_le(source + 32, 8);
    const uint64_t image = fairlady_root_le(source + 24, 8);
    if (!image || blocks != image / 4096 + (image % 4096 != 0) ||
        blocks > (128 * 1024 * 1024 - 544) / 32) return 0;
    const size_t expanded = 544 + (size_t)blocks * 32;
    return fairlady_root_le(source + 552, 8) == expanded ? expanded : 0;
}

static int fairlady_root_expand(const uint8_t *source, size_t bytes, uint8_t *target, size_t capacity)
{
    const size_t expanded = fairlady_root_size(source, bytes);
    if (!expanded || !target || capacity != expanded) return 0;
    memcpy(target, source, 544);
    size_t consumed = 568, produced = 544;
    while (produced < expanded) {
        if (bytes - consumed < 4) return 0;
        const uint32_t command = (uint32_t)fairlady_root_le(source + consumed, 4);
        const size_t count = command & 0x7fffffffU;
        consumed += 4;
        if (!count || count > (expanded - produced) / 32) return 0;
        const size_t literal = command & 0x80000000U ? 32 : count * 32;
        if (literal > bytes - consumed) return 0;
        if (command & 0x80000000U) {
            for (size_t index = 0; index < count; index++) memcpy(target + produced + index * 32, source + consumed, 32);
        } else memcpy(target + produced, source + consumed, literal);
        consumed += literal;
        produced += count * 32;
    }
    return consumed == bytes;
}

