#pragma once
#include "GpuUserCore.h"
struct FairladyGmuBootReport;
struct FairladyGpuExecReport;

struct FairladyGpuUserStatus {
    uint32_t stage, opens, calls, fills, reads, finished, poisoned, detail;
    IOReturn result;
    uint32_t imports, surfaceFills, surfaceReads, presents;
    uint32_t submits, waits;
    uint32_t idleReason, idleAo, observedFence;
    uint32_t batchIbs, commandsCreated, commandsFreed;
    uint32_t gpuCommandsPublished, gpuCommandIbs, gpuCommandsFreed;
    uint32_t resourcesCreated, resourcesFreed, rendered, renderWaits, cpuMaps, residentPeak, composed, composeWaits;
};

bool FairladyGpuUserInitialize(FairladyGmuBootReport *, const FairladyGpuExecReport &);
bool FairladyGpuUserPublish();
bool FairladyGpuUserStatusGet(FairladyGpuUserStatus *);
IOReturn FairladyGpuUserPoll();
IOReturn FairladyGpuUserCall(FairladyGpuUserSession &, unsigned, const void *, size_t, void *, size_t);
IOReturn FairladyGpuUserClose(FairladyGpuUserSession &);
bool FairladyGpuUserOpened();

