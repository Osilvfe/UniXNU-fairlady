#ifndef FAIRLADY_GMU_MEMORY_ACCESS_H
#define FAIRLADY_GMU_MEMORY_ACCESS_H

#include <stdint.h>
#include "arm-smmu/ArmSmmu4K.h"

static inline unsigned gmuGpuInputBits(uint32_t id2)
{
    const unsigned widths[] = {32, 36, 40, 42, 44, 48};
    const unsigned code = (id2 >> 8) & 15U;
    return (id2 & (1U << 12)) && code < sizeof(widths) / sizeof(widths[0]) ? widths[code] : 0;
}

static inline unsigned gmuMemoryPermissions(uint32_t address)
{
    return ArmSmmu4KRead | ArmSmmu4KWrite | ArmSmmu4KPrivileged |
        (address < 0x1000000U ? unsigned(ArmSmmu4KExecute) : 0U);
}

#endif
