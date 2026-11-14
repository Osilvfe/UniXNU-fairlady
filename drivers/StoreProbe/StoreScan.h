#pragma once
#include "StoreProbe.h"

namespace fairlady_store {
constexpr unsigned scan_batch_blocks = 32;
constexpr unsigned scan_buffer_bytes = scan_batch_blocks * 4096;

template <class Operations>
void scan(Operations &operations, struct FairladyStoreProbeState &result, uint8_t *scratch,
          bool dedicated, uint64_t first, uint64_t last, uint64_t image,
          unsigned mode, unsigned reserve_mib)
{
    result.mode = mode;
    unsigned state = 3;
    uint64_t planned = 0;
    uint64_t opened = 0;
    uint64_t checked = 0;
    uint64_t nonzero = 0;
    if (mode != 1 || reserve_mib != 1024 || !scratch) goto complete;
    state = 4;
    if (!plan(dedicated, first, last, image, &planned)) goto complete;
    result.first = planned;
    __atomic_store_n(&result.blocks, window_blocks, __ATOMIC_RELAXED);
    __atomic_store_n(&result.gpt_before, operations.gpt(), __ATOMIC_RELAXED);
    state = 5;
    if (result.gpt_before) goto complete;
    state = 6;
    if (!operations.open(window_blocks, &opened) || opened != planned) goto complete;
    while (checked < window_blocks) {
        state = 8;
        if (operations.expired()) goto complete;
        unsigned blocks = window_blocks - checked > scan_batch_blocks ? scan_batch_blocks :
                          static_cast<unsigned>(window_blocks - checked);
        state = 7;
        if (!operations.read(checked, blocks, scratch)) goto complete;
        for (unsigned index = 0; index < blocks; index++) {
            const uint8_t *block = scratch + index * 4096;
            bool zero = zero_block(block);
            if (!checked && !index) {
                result.header_kind = zero ? 1 : !memcmp(block, "SHNGDATA", 8) ? 2 : 3;
                result.header_crc = rootCrc32(block, 4096);
            }
            if (checked + index == window_blocks - 1) result.tail_zero = zero;
            if (!zero) {
                if (!nonzero) __atomic_store_n(&result.first_nonzero, checked + index, __ATOMIC_RELAXED);
                nonzero++;
            }
        }
        checked += blocks;
        __atomic_store_n(&result.nonzero_blocks, nonzero, __ATOMIC_RELAXED);
        __atomic_store_n(&result.checked_blocks, checked, __ATOMIC_RELEASE);
        if (checked < window_blocks) operations.pause();
    }
    result.scan_complete = 1;
    __atomic_store_n(&result.gpt_after, operations.gpt(), __ATOMIC_RELAXED);
    state = result.gpt_after ? 9 : 2;
complete:
    __atomic_store_n(&result.state, state, __ATOMIC_RELEASE);
}
}
