#pragma once
#include "StoreProbeState.h"

namespace fairlady_store {
constexpr uint64_t data_pages = 8192;
constexpr uint64_t reserve_blocks = 262144;
constexpr uint64_t window_blocks = 1 + (data_pages + 32767) / 32768 + data_pages;
constexpr uint64_t image_bytes = 8380219392ULL;

inline bool plan(bool dedicated, uint64_t first, uint64_t last, uint64_t image,
                 uint64_t *window)
{
    if (!dedicated || first > last || last > 0xffffffffULL || image != image_bytes || !window)
        return false;
    uint64_t partition = last - first + 1;
    if (partition != 0x1000000ULL || reserve_blocks + window_blocks >= partition)
        return false;
    uint64_t offset = partition - reserve_blocks - window_blocks;
    if (offset < (image + 4095) / 4096 + 1024) return false;
    *window = first + offset;
    return true;
}

inline bool zero_block(const uint8_t *block)
{
    for (unsigned index = 0; index < 4096; index++)
        if (block[index]) return false;
    return true;
}

template <class Operations>
void inspect(Operations &operations, struct FairladyStoreProbeState &result, uint8_t *scratch,
             bool dedicated, uint64_t first, uint64_t last, uint64_t image,
             unsigned mode, unsigned reserve_mib)
{
    result.mode = mode;
    unsigned state = 3;
    uint64_t planned = 0;
    if (mode != 1 || reserve_mib != 1024 || !scratch) goto complete;
    state = 4;
    if (!plan(dedicated, first, last, image, &planned)) goto complete;
    result.blocks = window_blocks;
    result.first = planned;
    result.gpt_before = operations.gpt();
    state = 5;
    if (result.gpt_before) goto complete;
    state = 6;
    if (!operations.open(window_blocks, &result.first) || result.first != planned) goto complete;
    state = 7;
    if (!operations.read(0, 1, scratch)) goto complete;
    result.header_kind = zero_block(scratch) ? 1 : !memcmp(scratch, "SHNGDATA", 8) ? 2 : 3;
    result.header_crc = rootCrc32(scratch, 4096);
    state = 8;
    if (!operations.read(window_blocks - 1, 1, scratch)) goto complete;
    result.tail_zero = zero_block(scratch);
    result.gpt_after = operations.gpt();
    state = result.gpt_after ? 9 : 2;
complete:
    __atomic_store_n(&result.state, state, __ATOMIC_RELEASE);
}
}
