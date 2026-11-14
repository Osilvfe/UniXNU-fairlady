#ifndef FAIRLADY_GPU_POWER_H
#define FAIRLADY_GPU_POWER_H

#include <IOKit/IOReturn.h>
#include "GpuPowerSeq.h"

struct FairladyGpuPowerReport {
    FairladyGpuPowerSteps steps;
    IOReturn status;
    uint32_t mapped;
};

// Powers only the CX domain and the four GPUCC branches the vendor enables
// before firmware load. No firmware upload, no GMU start, no engine window.
IOReturn FairladyGpuPowerOn(FairladyGpuPowerReport *report);

#endif
