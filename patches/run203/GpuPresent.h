#pragma once
#include <IOKit/IOReturn.h>
#include <stdint.h>
#include "GpuPattern.h"

extern "C" IOReturn FairladyGpuPresentCopy(unsigned, const volatile uint32_t *, uint32_t, uint64_t);
extern "C" IOReturn FairladyGpuPresentPatternCopy(unsigned, const volatile uint32_t *, const FgpuPattern *, uint64_t);
extern "C" IOReturn FairladyGpuPresentResourceCopy(unsigned, const uint32_t *, uint64_t);
extern "C" void fairlady_gpu_present_status(uint32_t *, uint32_t *);
extern "C" int fairlady_gpu_present_draw(void *, unsigned, unsigned, unsigned, unsigned, unsigned,
    const volatile unsigned *);

