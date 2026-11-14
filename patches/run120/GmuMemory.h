#ifndef FAIRLADY_GMU_MEMORY_H
#define FAIRLADY_GMU_MEMORY_H

#include <IOKit/IOReturn.h>
#include "GmuMemoryPlan.h"
#include "GmuMemoryTestSeq.h"

struct FairladyGmuMemoryReport {
    FairladyGmuMemoryPlan plan;
    FairladyGmuTranslationReport translation;
    uint32_t phase, detail, clock, reset;
    uint64_t arenaPhysical, tablePhysical;
    size_t tablePages;
    IOReturn status;
};

IOReturn FairladyGmuMemoryTest(FairladyGmuMemoryReport *report);

#endif
