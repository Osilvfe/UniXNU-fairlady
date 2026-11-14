#pragma once
#include "GpuUserWire.h"
#include <IOKit/IOReturn.h>

enum { FGPU_COMMAND_STRIDE_WORDS = 64, FGPU_COMMAND_ARENA_BYTES = 4096 };
struct FairladyGpuCommandStorage {
    uint32_t id, references, words, body[FGPU_COMMAND_STRIDE_WORDS];
};
struct FairladyGpuCommandPool {
    FairladyGpuBuffer arena;
    FairladyGpuCommandStorage slots[FGPU_COMMAND_SLOTS];
    uint64_t target;
    uint32_t nextId, published, fetched, freed, poisoned;
};

static inline bool gpuCommandArenaSlice(const FairladyGpuBootMemory &memory,
    uint64_t allocationAddress, uint32_t allocationBytes, FairladyGpuBuffer *arena)
{
    if (!arena || !memory.frozen || !memory.ring.host || memory.ring.bytes != 8192 ||
        (memory.ring.address & 8191) || (allocationAddress & 4095) || allocationBytes != 16384 ||
        allocationAddress > UINT64_MAX - allocationBytes || memory.ring.address < allocationAddress ||
        memory.ring.address - allocationAddress > allocationBytes - 12288) return false;
    *arena = {memory.ring.address + 8192, FGPU_COMMAND_ARENA_BYTES, memory.ring.host + 2048};
    return true;
}

static inline bool gpuCommandPoolValid(const FairladyGpuCommandPool &pool)
{
    if (pool.poisoned || !pool.arena.host || !pool.arena.address || (pool.arena.address & 4095) ||
        pool.arena.address > UINT64_MAX - FGPU_COMMAND_ARENA_BYTES ||
        pool.arena.bytes != FGPU_COMMAND_ARENA_BYTES || (uintptr_t(pool.arena.host) & 3) ||
        !pool.target || (pool.target & 4095) || pool.target > UINT64_MAX - FGPU_BO_BYTES ||
        !(pool.arena.address + FGPU_COMMAND_ARENA_BYTES <= pool.target ||
          pool.target + FGPU_BO_BYTES <= pool.arena.address)) return false;
    for (unsigned slot = 0; slot < FGPU_COMMAND_SLOTS; slot++) {
        const auto &record = pool.slots[slot];
        if ((!record.id && record.references) || record.id > pool.nextId || (record.id ? (record.words != FGPU_IB_BODY_WORDS && record.words != FGPU_COMPOSE_BODY_WORDS) : record.words != 0)) return false;
        for (unsigned word = 0; word < FGPU_COMMAND_STRIDE_WORDS; word++) {
            const uint32_t expected = record.id && word < record.words ? record.body[word] : 0;
            if (record.body[word] != expected ||
                pool.arena.host[slot * FGPU_COMMAND_STRIDE_WORDS + word] != expected) return false;
        }
    }
    return true;
}

static inline FairladyGpuCommandStorage *gpuCommandStorage(FairladyGpuCommandPool &pool, uint32_t id)
{
    if (!id) return nullptr;
    for (auto &slot : pool.slots) if (slot.id == id) return &slot;
    return nullptr;
}

static inline uint64_t gpuCommandAddress(FairladyGpuCommandPool &pool, uint32_t id)
{
    const auto *slot = gpuCommandStorage(pool, id);
    return slot ? pool.arena.address + (slot - pool.slots) * FGPU_COMMAND_STRIDE_WORDS * 4 : 0;
}

template <class Port>
static bool gpuCommandPoolInitialize(Port &port, FairladyGpuCommandPool &pool,
    const FairladyGpuBuffer &arena, uint64_t target)
{
    if (pool.arena.host || pool.nextId || pool.published || pool.freed || pool.poisoned) return false;
    pool.arena = arena; pool.target = target;
    port.fence();
    if (!gpuCommandPoolValid(pool)) { pool.poisoned = 1; return false; }
    return true;
}

template <class Port>
static IOReturn gpuCommandPublish(Port &port, FairladyGpuCommandPool &pool,
    const FgpuCommandCreate &request, uint32_t *id)
{
    if (!id || !gpuCommandPoolValid(pool)) return kIOReturnError;
    uint32_t expected[FGPU_IB_WORDS];
    if (request.version != FGPU_ABI || request.words != FGPU_IB_WORDS || request.reserved[0] ||
        request.reserved[1] || request.reserved[2] ||
        !fgpuIbBuildRange(request.color, FGPU_IB_TARGET, FGPU_IB_FENCE, FGPU_IB_STAMP,
            request.first, request.pixels, expected)) return kIOReturnBadArgument;
    for (unsigned word = 0; word < FGPU_IB_CAPACITY; word++)
        if (request.commands[word] != (word < FGPU_IB_WORDS ? expected[word] : 0)) return kIOReturnBadArgument;
    FairladyGpuCommandStorage *slot = nullptr;
    for (auto &candidate : pool.slots) if (!candidate.id) { slot = &candidate; break; }
    if (!slot || pool.nextId == UINT32_MAX) return kIOReturnNoResources;
    expected[26] = uint32_t(pool.target); expected[27] = uint32_t(pool.target >> 32);
    slot->id = ++pool.nextId; slot->words = FGPU_IB_BODY_WORDS;
    for (unsigned word = 0; word < FGPU_IB_BODY_WORDS; word++) {
        slot->body[word] = expected[word + 2];
        pool.arena.host[(slot - pool.slots) * FGPU_COMMAND_STRIDE_WORDS + word] = slot->body[word];
    }
    port.fence();
    if (!gpuCommandPoolValid(pool)) { pool.poisoned = 1; return kIOReturnError; }
    pool.published++; *id = slot->id;
    return kIOReturnSuccess;
}

static inline bool gpuCommandReference(FairladyGpuCommandPool &pool, uint32_t id, bool acquire)
{
    if (!gpuCommandPoolValid(pool)) return false;
    auto *slot = gpuCommandStorage(pool, id);
    if (!slot || (acquire ? slot->references == UINT32_MAX : !slot->references)) return false;
    if (acquire) slot->references++;
    else slot->references--;
    return true;
}

template <class Port>
static bool gpuCommandFree(Port &port, FairladyGpuCommandPool &pool, uint32_t id)
{
    if (!gpuCommandPoolValid(pool)) return false;
    auto *slot = gpuCommandStorage(pool, id);
    if (!slot || slot->references) return false;
    const unsigned offset = unsigned(slot - pool.slots) * FGPU_COMMAND_STRIDE_WORDS;
    for (unsigned word = 0; word < FGPU_COMMAND_STRIDE_WORDS; word++) pool.arena.host[offset + word] = 0;
    port.fence();
    for (unsigned word = 0; word < FGPU_COMMAND_STRIDE_WORDS; word++)
        if (pool.arena.host[offset + word]) { pool.poisoned = 1; return false; }
    *slot = {}; pool.freed++;
    return gpuCommandPoolValid(pool);
}

