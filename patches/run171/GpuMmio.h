#pragma once
#include <stdint.h>

static inline void gpuMmioWrite32(uintptr_t address, uint32_t value)
{
    __asm__ volatile("str %w[value], [%[address]]\n\tdsb sy"
        : [value] "+r"(value) : [address] "r"(address) : "memory");
}

static inline void gpuMmioWrite64(uintptr_t address, uint64_t value)
{
    __asm__ volatile("str %[value], [%[address]]\n\tdsb sy"
        : [value] "+r"(value) : [address] "r"(address) : "memory");
}
