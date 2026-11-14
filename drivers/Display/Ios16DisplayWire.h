#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum { FAIRLADY_SWAP16_SIZE = 0x46c, FAIRLADY_SWAP17_SIZE = 0x508 };

static inline int fairlady_swap16_mapped(size_t offset)
{
    return offset < 0x38 || (offset >= 0x50 && offset < 0xb4) || (offset >= 0xc4 && offset < 0x110);
}

static inline int fairlady_swap16_translate(const void *input, size_t input_size,
                                           void *output, size_t output_size,
                                           uint32_t *unmapped)
{
    if (!input || !output || !unmapped || input_size != FAIRLADY_SWAP16_SIZE ||
        output_size != FAIRLADY_SWAP17_SIZE) return 1;
    const uint8_t *source = (const uint8_t *)input;
    for (size_t offset = 0; offset < input_size; offset++) {
        if (!fairlady_swap16_mapped(offset) && source[offset]) {
            *unmapped = (uint32_t)offset;
            return 2;
        }
    }
    memset(output, 0, output_size);
    uint8_t *destination = (uint8_t *)output;
    memcpy(destination, source, 0x38);
    memcpy(destination + 0x98, source + 0x50, 0x64);
    memcpy(destination + 0x10c, source + 0xc4, 0x4c);
    *unmapped = UINT32_MAX;
    return 0;
}
