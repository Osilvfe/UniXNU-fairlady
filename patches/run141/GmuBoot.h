#pragma once
#include "GmuMemory.h"
#include "GmuClock.h"
#include "GmuBootSeq.h"

IOReturn FairladyGmuBoot(const FairladyGmuMemoryReport &memory,
    const FairladyGmuClockReport &clock, uint32_t hfiVersion, FairladyGmuBootReport *report);

IOReturn FairladyGmuPoll(FairladyGmuBootReport *report);
