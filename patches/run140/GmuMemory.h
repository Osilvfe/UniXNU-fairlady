#ifndef FAIRLADY_GMU_MEMORY_H
#define FAIRLADY_GMU_MEMORY_H

#include <IOKit/IOReturn.h>
#include "GmuMemoryPlan.h"
#include "GmuMemoryTestSeq.h"
#include "GmuHfiPrepare.h"

struct FairladyGmuMemoryReport {
    FairladyGmuMemoryPlan plan;
    FairladyGmuTranslationReport translation;
    FairladyGmuHfiLayout hfi;
    uint32_t hfiConfigured;
    uint32_t hostUncached;
    uint32_t phase, detail, clock, reset;
    uint64_t arenaPhysical, tablePhysical;
    size_t tablePages;
    IOReturn status;
};

IOReturn FairladyGmuMemoryTest(FairladyGmuMemoryReport *report);
bool FairladyGmuGetHfi(const FairladyGmuMemoryReport &report, volatile uint32_t **words);
bool FairladyGmuGetVrb(const FairladyGmuMemoryReport &report, volatile uint32_t **words);

#endif
