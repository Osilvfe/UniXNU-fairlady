#ifndef FAIRLADY_GMU_HFI_PREPARE_H
#define FAIRLADY_GMU_HFI_PREPARE_H

#include "GmuMemoryPlan.h"

struct FairladyGmuHfiLayout {
    uint32_t logAddress, logOffset, hfiAddress, hfiOffset;
};

static inline bool gmuAddHfiMemory(FairladyGmuMemoryPlan *plan, FairladyGmuHfiLayout *layout)
{
    if (!plan || !layout || !plan->count || plan->count > 14 || plan->bytes > 4 * 1024 * 1024 - 20 * 4096)
        return false;
    uint64_t start = kGmuNoncachedBase;
    for (unsigned index = 0; index < plan->count; index++) {
        const auto &region = plan->regions[index];
        if (fairlady_gmu_seq::inside(region.address, region.bytes, kGmuNoncachedBase, kGmuNoncachedBytes) &&
            uint64_t(region.address) + region.bytes > start) start = uint64_t(region.address) + region.bytes;
    }
    if ((start & 4095) || !fairlady_gmu_seq::inside(uint32_t(start), 20 * 4096,
        kGmuNoncachedBase, kGmuNoncachedBytes)) return false;
    auto expanded = *plan;
    expanded.regions[expanded.count++] = {uint32_t(start), 16 * 4096, 0};
    expanded.regions[expanded.count++] = {uint32_t(start + 16 * 4096), 4 * 4096, 0};
    for (unsigned index = 1; index < expanded.count; index++) {
        const auto region = expanded.regions[index];
        unsigned slot = index;
        while (slot && expanded.regions[slot - 1].address > region.address) {
            expanded.regions[slot] = expanded.regions[slot - 1];
            slot--;
        }
        expanded.regions[slot] = region;
    }
    FairladyGmuHfiLayout result = {uint32_t(start), 0, uint32_t(start + 16 * 4096), 0};
    expanded.bytes = 0;
    for (unsigned index = 0; index < expanded.count; index++) {
        auto &region = expanded.regions[index];
        region.offset = expanded.bytes;
        expanded.bytes += region.bytes;
        if (region.address == result.logAddress) result.logOffset = region.offset;
        if (region.address == result.hfiAddress) result.hfiOffset = region.offset;
    }
    *plan = expanded;
    *layout = result;
    return true;
}

static inline bool gmuInitializeHfi(void *buffer, size_t bytes, uint32_t address)
{
    if (!buffer || (reinterpret_cast<uintptr_t>(buffer) & 3u) || bytes != 4 * 4096 ||
        (address & 4095) || !fairlady_gmu_seq::inside(address, uint32_t(bytes),
            kGmuNoncachedBase, kGmuNoncachedBytes)) return false;
    __builtin_memset(buffer, 0, bytes);
    auto *words = static_cast<uint32_t *>(buffer);
    words[1] = 210;
    words[2] = 6;
    words[3] = 12;
    words[4] = words[5] = 3;
    for (unsigned queue = 0; queue < 3; queue++) {
        uint32_t *header = words + 6 + 12 * queue;
        header[0] = 1;
        header[1] = address + 848 + queue * 4096;
        header[2] = queue | ((queue == 2 ? 40u : 10u) << 8);
        header[3] = 1024;
    }
    return true;
}

template <class Port>
static int gmuPublishHfiRegisters(Port &port, const FairladyGmuHfiLayout &layout)
{
    constexpr size_t reset = 0x1f800u * 4u - 0x37000u;
    constexpr size_t info = 0x1f984u * 4u - 0x37000u;
    constexpr size_t address = 0x1f985u * 4u - 0x37000u;
    constexpr size_t log = 0x1f9c8u * 4u - 0x37000u;
    static_assert(reset < kGmuWindowBytes && info < kGmuWindowBytes &&
        address < kGmuWindowBytes && log < kGmuWindowBytes, "GMU register window");
    if (port.read32(reset) != 1) return 19;
    port.write32(address, layout.hfiAddress);
    port.write32(info, 1);
    port.write32(log, layout.logAddress | 15u);
    if (port.read32(address) != layout.hfiAddress || port.read32(info) != 1 ||
        port.read32(log) != (layout.logAddress | 15u)) return 20;
    return port.read32(reset) == 1 ? 0 : 19;
}

#endif
