#ifndef FAIRLADY_GPU_POWER_H
#define FAIRLADY_GPU_POWER_H

#include <IOKit/IOReturn.h>
#include "GpuPowerSeq.h"

struct FairladyGpuPowerReport {
    FairladyGpuPowerSteps steps;
    IOReturn status;
    uint32_t mapped;
    struct {
        uintptr_t gpuccBase, gccBase;
        uint32_t gccMap;
    } probe;
};

// Powers the CX domain and switches on the GPUCC branches plus the GCC memnoc
// parent that the vendor enables before firmware load. No TCM upload, no GMU
// start, no HFI, and no engine register window.
IOReturn FairladyGpuPowerOn(FairladyGpuPowerReport *report);

#endif
