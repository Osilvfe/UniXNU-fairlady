#ifndef FAIRLADY_GMU_LOAD_H
#define FAIRLADY_GMU_LOAD_H

#include <IOKit/IOReturn.h>
#include "GmuLoadSeq.h"

struct FairladyGmuLoadReport {
    FairladyGmuLoadSteps steps;
    IOReturn status;
    uint32_t mapped;
    uint32_t imageBytes;
    uintptr_t base;
};

// Uploads the embedded gen80200_gmu.bin ITCM/DTCM blocks through the GMU
// register window. DDR-resident blocks are counted but not written, and the GMU
// stays halted: no reset release, no HFI, no gmu_device_start.
IOReturn FairladyGmuLoad(FairladyGmuLoadReport *report);

#endif
