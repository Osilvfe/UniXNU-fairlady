#ifndef FAIRLADY_GMU_MEMORY_ACCESS_H
#define FAIRLADY_GMU_MEMORY_ACCESS_H

#include <stdint.h>
#include "arm-smmu/ArmSmmu4K.h"

static inline unsigned gmuMemoryPermissions(uint32_t address)
{
    return ArmSmmu4KRead | ArmSmmu4KWrite | ArmSmmu4KPrivileged |
        (address < 0x1000000U ? unsigned(ArmSmmu4KExecute) : 0U);
}

#endif
