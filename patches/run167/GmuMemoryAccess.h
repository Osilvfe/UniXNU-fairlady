#ifndef FAIRLADY_GMU_MEMORY_ACCESS_H
#define FAIRLADY_GMU_MEMORY_ACCESS_H

#include <stdint.h>
#include "arm-smmu/ArmSmmu4K.h"

struct FairladyGpuBootRegion {
    uint64_t address;
    uint32_t capacity;
};

static constexpr uint64_t gmuGpuGlobalBase = UINT64_C(0x0001ff8000000000);
static constexpr uint64_t gmuGpuGlobalBytes = 90 * 1024 * 1024;
static constexpr uint64_t gmuGpuServiceOffset = 16 * 1024 * 1024;

static inline uint64_t gmuGpuTableAddress(uint64_t address)
{
    if (address < gmuGpuGlobalBase || address - gmuGpuGlobalBase >= gmuGpuGlobalBytes) return 0;
    return address | UINT64_C(0xffff000000000000);
}

static inline FairladyGpuBootRegion gmuGpuBootRegion(uint32_t handle)
{
    switch (handle) {
        case 0xf0000000U: return {gmuGpuGlobalBase + 0x100000, 0x80000};
        case 0xf0000001U: return {gmuGpuGlobalBase + 0x180000, 0x80000};
        case 0xf0000002U: return {gmuGpuGlobalBase + 0x301000, 0x1000};
        case 0xf0000003U: return {gmuGpuGlobalBase + 0x302000, 0x1000};
        case 0xf0000004U: return {gmuGpuGlobalBase + 0x200000, 0x8000};
        case 0xf0000005U: return {gmuGpuGlobalBase + 0x300000, 0x1000};
        default: return {};
    }
}

static inline unsigned gmuGpuInputBits(uint32_t id2)
{
    const unsigned widths[] = {32, 36, 40, 42, 44, 48};
    const unsigned code = (id2 >> 8) & 15U;
    if (!(id2 & (1U << 12)) || code >= sizeof(widths) / sizeof(widths[0])) return 0;
    return widths[code] < 39U ? widths[code] : 39U;
}

static inline unsigned gmuMemoryPermissions(uint32_t address)
{
    return ArmSmmu4KRead | ArmSmmu4KWrite | ArmSmmu4KPrivileged |
        (address < 0x1000000U ? unsigned(ArmSmmu4KExecute) : 0U);
}

#endif
