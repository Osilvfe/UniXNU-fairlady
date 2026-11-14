#ifndef FAIRLADY_GPU_ZAP_PLATFORM_H
#define FAIRLADY_GPU_ZAP_PLATFORM_H
#include "GpuSecurePlatform.h"

static inline void gpuZapFence()
{
    __asm__ volatile("dsb sy" ::: "memory");
}
#endif
