#ifndef FAIRLADY_GMU_HOST_MEMORY_H
#define FAIRLADY_GMU_HOST_MEMORY_H

#include "GmuLoadSeq.h"

static inline bool gmuZeroHostMemory(void *buffer, size_t bytes)
{
    if (!buffer || (reinterpret_cast<uintptr_t>(buffer) & 3U) || (bytes & 3U)) return false;
    auto *words = static_cast<volatile uint32_t *>(buffer);
    for (size_t index = 0; index < bytes / 4; index++) words[index] = 0;
    return true;
}

static inline bool gmuCopyHostMemory(void *buffer, const uint8_t *source, size_t bytes)
{
    if (!buffer || !source || (reinterpret_cast<uintptr_t>(buffer) & 3U) || (bytes & 3U)) return false;
    auto *words = static_cast<volatile uint32_t *>(buffer);
    for (size_t index = 0; index < bytes / 4; index++)
        words[index] = fairlady_gmu_seq::loadLe32(source + index * 4);
    for (size_t index = 0; index < bytes / 4; index++)
        if (words[index] != fairlady_gmu_seq::loadLe32(source + index * 4)) return false;
    return true;
}

#endif
