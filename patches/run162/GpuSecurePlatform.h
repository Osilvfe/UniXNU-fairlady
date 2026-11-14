#ifndef FAIRLADY_GPU_SECURE_PLATFORM_H
#define FAIRLADY_GPU_SECURE_PLATFORM_H
#include <stdint.h>
#include <stddef.h>

static inline void securePublish(const void *buffer, size_t bytes)
{
    uint64_t cacheType;
    __asm__ volatile("mrs %0, ctr_el0" : "=r"(cacheType));
    const uintptr_t line = uintptr_t(4) << ((cacheType >> 16) & 15U);
    const uintptr_t start = reinterpret_cast<uintptr_t>(buffer);
    for (uintptr_t address = start & ~(line - 1); address < start + bytes; address += line)
        __asm__ volatile("dc cvac, %0" :: "r"(address) : "memory");
    __asm__ volatile("dsb sy" ::: "memory");
}

static inline uint32_t secureRead32(uintptr_t address)
{
    const uint32_t value = *reinterpret_cast<volatile uint32_t *>(address);
    __asm__ volatile("dmb sy" ::: "memory");
    return value;
}

static inline uint64_t secureRead64(uintptr_t address)
{
    const uint64_t value = *reinterpret_cast<volatile uint64_t *>(address);
    __asm__ volatile("dmb sy" ::: "memory");
    return value;
}

static inline void secureWrite32(uintptr_t address, uint32_t value)
{
    *reinterpret_cast<volatile uint32_t *>(address) = value;
    __asm__ volatile("dsb sy" ::: "memory");
}

static inline void secureWrite64(uintptr_t address, uint64_t value)
{
    *reinterpret_cast<volatile uint64_t *>(address) = value;
    __asm__ volatile("dsb sy" ::: "memory");
}

static inline void secureSmc64(uint64_t values[8])
{
    register uint64_t first __asm__("x0") = values[0];
    register uint64_t second __asm__("x1") = values[1];
    register uint64_t third __asm__("x2") = values[2];
    register uint64_t fourth __asm__("x3") = values[3];
    register uint64_t fifth __asm__("x4") = values[4];
    register uint64_t sixth __asm__("x5") = values[5];
    register uint64_t seventh __asm__("x6") = values[6];
    register uint64_t eighth __asm__("x7") = values[7];
    __asm__ volatile("smc #0" : "+r"(first), "+r"(second), "+r"(third), "+r"(fourth),
        "+r"(fifth), "+r"(sixth), "+r"(seventh), "+r"(eighth) ::
        "x8", "x9", "x10", "x11", "x12", "x13", "x14", "x15", "x16", "x17", "cc", "memory");
    values[0] = first; values[1] = second; values[2] = third; values[3] = fourth;
    values[4] = fifth; values[5] = sixth; values[6] = seventh; values[7] = eighth;
}
#endif
