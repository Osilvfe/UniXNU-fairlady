#pragma once
#include "GmuMemory.h"
#include "GmuClock.h"
#include "GmuBootSeq.h"

IOReturn FairladyGmuBoot(const FairladyGmuMemoryReport &memory,
    const FairladyGmuClockReport &clock, uint32_t hfiVersion, FairladyGmuBootReport *report);

IOReturn FairladyGmuPoll(FairladyGmuBootReport *report);

IOReturn FairladyGpuExecute(FairladyGmuBootReport *boot, FairladyGpuExecReport *report);
bool FairladyGpuCheck(FairladyGpuExecReport *report);

IOReturn FairladyGpuSubmitNext(FairladyGmuBootReport *boot, FairladyGpuExecReport *report);

IOReturn FairladyGpuBlitNext(FairladyGmuBootReport *boot, FairladyGpuExecReport *report);
IOReturn FairladyGpuVmTest(FairladyGmuBootReport *boot, FairladyGpuExecReport *report);
