#pragma once
#include <stdint.h>

namespace fairlady_gpu_secure {
constexpr uint64_t trustedBase = UINT64_C(0xf0000000);
constexpr uint64_t trustedBytes = UINT64_C(0x10000000);
constexpr uint64_t cswAddress = trustedBase;
constexpr uint32_t cswBytes = 0x13f000;

static inline bool trustedRange(uint64_t address, uint64_t bytes)
{
    return address >= trustedBase && bytes && address - trustedBase < trustedBytes &&
        bytes <= trustedBytes - (address - trustedBase);
}

static_assert(cswAddress >= trustedBase && cswBytes <= trustedBytes - (cswAddress - trustedBase),
    "CSW belongs to the unchanged trusted window");
}
