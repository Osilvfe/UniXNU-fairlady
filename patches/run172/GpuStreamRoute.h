#pragma once
#include <stdint.h>

static constexpr uint32_t gpuSmmuBlockedRoute = 0x20300U;

static inline uint32_t gpuSmmuRoute(unsigned bank)
{
    return 0x300U | bank;
}
