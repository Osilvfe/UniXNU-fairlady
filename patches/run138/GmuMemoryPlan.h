#ifndef FAIRLADY_GMU_MEMORY_PLAN_H
#define FAIRLADY_GMU_MEMORY_PLAN_H

#include "GmuLoadSeq.h"
#include "GmuHostMemory.h"

struct FairladyGmuRegion {
    uint32_t address, bytes, offset;
};

struct FairladyGmuMemoryPlan {
    FairladyGmuRegion regions[16];
    uint32_t count, bytes, copiedBytes, copiedBlocks;
};

static inline bool gmuDdrAddress(uint32_t address, uint32_t bytes)
{
    return fairlady_gmu_seq::inside(address, bytes, kGmuCacheBase, kGmuCacheBytes) ||
           fairlady_gmu_seq::inside(address, bytes, kGmuNoncachedBase, kGmuNoncachedBytes) ||
           fairlady_gmu_seq::inside(address, bytes, kGmuExtBase, kGmuExtBytes);
}

static inline int gmuMemoryPlan(const uint8_t *image, size_t bytes, FairladyGmuMemoryPlan *plan)
{
    if (!plan) return 1;
    *plan = {};
    if (!image || bytes < 16) return 1;
    size_t offset = 0;
    while (offset < bytes) {
        if (bytes - offset < 16) return 2;
        const uint32_t address = fairlady_gmu_seq::loadLe32(image + offset);
        const uint32_t size = fairlady_gmu_seq::loadLe32(image + offset + 4);
        const uint32_t type = fairlady_gmu_seq::loadLe32(image + offset + 8);
        const uint32_t value = fairlady_gmu_seq::loadLe32(image + offset + 12);
        offset += 16;
        if (size > bytes - offset) return 2;
        if (!size && (type == 1 || type == 7)) {
            if (!value) return 3;
            const bool tcm = fairlady_gmu_seq::inside(address, value, 0, kGmuItcmBytes) ||
                fairlady_gmu_seq::inside(address, value, kGmuDtcmBase, kGmuDtcmBytes);
            if (!tcm) {
                if ((address & 4095) || value > 4 * 1024 * 1024 || !gmuDdrAddress(address, value)) return 3;
                const uint32_t rounded = (value + 4095) & ~4095u;
                if (!gmuDdrAddress(address, rounded)) return 3;
                bool present = false;
                for (uint32_t index = 0; index < plan->count; index++) {
                    const FairladyGmuRegion &region = plan->regions[index];
                    if (address == region.address && rounded == region.bytes) present = true;
                    else if (uint64_t(address) < uint64_t(region.address) + region.bytes &&
                             uint64_t(region.address) < uint64_t(address) + rounded) return 4;
                }
                if (!present) {
                    if (plan->count == 16) return 5;
                    plan->regions[plan->count++] = { address, rounded, 0 };
                }
            }
        }
        offset += size;
    }
    if (!plan->count) return 6;
    for (uint32_t index = 1; index < plan->count; index++) {
        const FairladyGmuRegion region = plan->regions[index];
        uint32_t slot = index;
        while (slot && plan->regions[slot - 1].address > region.address) {
            plan->regions[slot] = plan->regions[slot - 1];
            slot--;
        }
        plan->regions[slot] = region;
    }
    for (uint32_t index = 0; index < plan->count; index++) {
        plan->regions[index].offset = plan->bytes;
        if (plan->regions[index].bytes > 4 * 1024 * 1024 - plan->bytes) return 5;
        plan->bytes += plan->regions[index].bytes;
    }
    offset = 0;
    while (offset < bytes) {
        const uint32_t address = fairlady_gmu_seq::loadLe32(image + offset);
        const uint32_t size = fairlady_gmu_seq::loadLe32(image + offset + 4);
        offset += 16;
        if (size && gmuDdrAddress(address, size)) {
            if ((address | size) & 3U) return 8;
            bool backed = false;
            for (uint32_t index = 0; index < plan->count; index++) {
                const FairladyGmuRegion &region = plan->regions[index];
                backed |= fairlady_gmu_seq::inside(address, size, region.address, region.bytes);
            }
            if (!backed) return 7;
            plan->copiedBytes += size;
            plan->copiedBlocks++;
        }
        offset += size;
    }
    return 0;
}

static inline bool gmuCopyDdr(const uint8_t *image, size_t bytes, const FairladyGmuMemoryPlan &plan,
                       uint8_t *arena, size_t capacity)
{
    if (!image || !arena || (reinterpret_cast<uintptr_t>(arena) & 3U) ||
        capacity < plan.bytes || plan.count > 16) return false;
    size_t offset = 0;
    while (offset < bytes) {
        if (bytes - offset < 16) return false;
        const uint32_t address = fairlady_gmu_seq::loadLe32(image + offset);
        const uint32_t size = fairlady_gmu_seq::loadLe32(image + offset + 4);
        offset += 16;
        if (size > bytes - offset) return false;
        if (size && gmuDdrAddress(address, size)) {
            bool copied = false;
            for (uint32_t index = 0; index < plan.count; index++) {
                const FairladyGmuRegion &region = plan.regions[index];
                if (!fairlady_gmu_seq::inside(address, size, region.address, region.bytes)) continue;
                const size_t destination = size_t(region.offset) + address - region.address;
                if (destination > capacity || size > capacity - destination) return false;
                if (!gmuCopyHostMemory(arena + destination, image + offset, size)) return false;
                copied = true;
                break;
            }
            if (!copied) return false;
        }
        offset += size;
    }
    return true;
}

#endif
