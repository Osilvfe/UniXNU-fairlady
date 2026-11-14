#pragma once
#include <stdint.h>

static inline uint64_t gpuHostTranslation(uintptr_t address)
{
    uint64_t interrupts, previous, result;
    __asm__ volatile(
        "mrs %0, daif\n\t"
        "msr daifset, #3\n\t"
        "mrs %1, par_el1\n\t"
        "at s1e1r, %3\n\t"
        "isb\n\t"
        "mrs %2, par_el1\n\t"
        "msr par_el1, %1\n\t"
        "msr daif, %0"
        : "=&r"(interrupts), "=&r"(previous), "=&r"(result) : "r"(address) : "memory");
    return result;
}
