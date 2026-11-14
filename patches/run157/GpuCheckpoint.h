#pragma once
#include <stdint.h>

extern "C" void fairlady_gpu_checkpoint(unsigned phase, unsigned operation, uint32_t address, uint64_t value)
    __attribute__((weak));

static inline void gpuCheckpoint(unsigned phase, unsigned operation = 0, uint32_t address = 0, uint64_t value = 0)
{
    if (fairlady_gpu_checkpoint) fairlady_gpu_checkpoint(phase, operation, address, value);
}

static inline bool gpuRegisterNeedsLease(unsigned word)
{
    return word < 0x1b400 && !(word >= 0x3c00 && word < 0x3d00);
}
