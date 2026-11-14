#pragma once
#include "PersistOverlay.h"
#include "StorePolicy.h"

namespace fairlady_data {
struct DenseSeed {
    const uint8_t *memory;
    uint64_t bytes;
    const uint8_t *find(uint64_t index) const {
        return index < bytes / persist::kBlock ? memory + index * persist::kBlock : nullptr;
    }
};

template <class Operations>
persist::Open open(Operations &operations, persist::Overlay &overlay, uint64_t page_count,
    const uint8_t seed[32], uint8_t *bitmap, uint8_t *scratch, uint32_t scratch_pages)
{
    overlay.active = false;
    if (page_count != pages || !bitmap || !scratch || scratch_pages < 2 || operations.gpt())
        return persist::Open::Failed;
    if (!operations.read(0, 1, scratch)) return persist::Open::Failed;
    uint64_t generation = 0;
    overlay.header = persist::checkHeader(scratch, page_count, seed, &generation);
    if (overlay.header == 0) {
        persist::encodeHeader(scratch + persist::kBlock, page_count, seed, generation);
        if (memcmp(scratch, scratch + persist::kBlock, persist::kBlock))
            return persist::Open::Failed;
        if (overlay.open(operations, page_count, seed, true, bitmap) != persist::Open::Resumed)
            return persist::Open::Failed;
        overlay.active = false;
        if (operations.gpt() || !operations.enable()) return persist::Open::Failed;
        overlay.readOnly = false;
        overlay.active = true;
        return persist::Open::Resumed;
    }
    if (overlay.header != 1) return persist::Open::Failed;
    for (uint64_t relative = 0; relative < window_blocks;) {
        uint32_t count = static_cast<uint32_t>(window_blocks - relative);
        if (count > scratch_pages) count = scratch_pages;
        if (!operations.read(relative, count, scratch)) return persist::Open::Failed;
        for (uint64_t index = 0; index < uint64_t(count) * persist::kBlock; index++)
            if (scratch[index]) return persist::Open::Failed;
        relative += count;
    }
    if (operations.gpt() || !operations.enable()) return persist::Open::Failed;
    return overlay.open(operations, page_count, seed, false, bitmap);
}
}
