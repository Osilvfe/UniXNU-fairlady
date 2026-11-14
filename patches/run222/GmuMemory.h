#ifndef FAIRLADY_GMU_MEMORY_H
#define FAIRLADY_GMU_MEMORY_H

#include <IOKit/IOReturn.h>
#include "GmuMemoryPlan.h"
#include "GmuMemoryTestSeq.h"
#include "GmuHfiPrepare.h"
#include "GmuServices.h"
#include "GpuExecSeq.h"
#include "GpuHostVisibility.h"
#include "GpuUserWire.h"
#include "GpuScanout.h"

struct FairladyGmuMemoryReport {
    FairladyGmuMemoryPlan plan;
    FairladyGmuTranslationReport translation;
    FairladyGmuHfiLayout hfi;
    FairladyGmuServiceMemory services;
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

int FairladyGmuAllocate(FairladyGmuMemRequest *request, FairladyGmuServiceReport *report, bool bootGpu = false);
bool FairladyGmuServicesReady(const FairladyGmuMemoryReport &report);

bool FairladyGpuPrepareMemory(FairladyGpuBootMemory *memory);
bool FairladyGpuActivateMemory(FairladyGpuBootMemory *memory);
bool FairladyGpuMemoryFault(FairladyGpuBootMemory &memory, FairladyGpuExecReport *report);

bool FairladyGpuHostStatus(FairladyGpuHostReport *report);
bool FairladyGpuLpacStatus(FairladyGmuTranslationReport *report);
uint32_t FairladyGpuBoAllocate(unsigned pages);
bool FairladyGpuBoFree(uint32_t handle);
bool FairladyGpuBoImported(uint32_t handle);
IOReturn FairladyGpuBoImport(const FgpuImport &, uint32_t *);
bool FairladyGpuSurfaceSync(uint32_t);
bool FairladyGpuSurfaceLedger(uint32_t, uint32_t, uint32_t);
bool FairladyGpuSurfacePatternLedger(uint32_t, const FgpuPattern &, uint32_t);
bool FairladyGpuBoReference(uint32_t handle, bool acquire);
int FairladyGpuBoMap(uint32_t handle, bool map);
bool FairladyGpuBoView(uint32_t handle, FairladyGpuBootMemory *memory, uint64_t *physical);
bool FairladyGpuVmReleased();
bool FairladyGpuVmHealthy();
bool FairladyGpuCommandArena(FairladyGpuBuffer *arena);
IOReturn FairladyGpuResourceCreate(const FgpuResourceCreate &, uint32_t *);
bool FairladyGpuResourceView(uint32_t, FairladyGpuBootMemory *);
bool FairladyGpuResourceLedger(uint32_t, const FgpuFrame &, uint32_t);
bool FairladyGpuResourceRead(uint32_t, const FgpuFrame &, uint32_t, unsigned, unsigned, uint32_t *);
bool FairladyGpuSourceCommit(uint32_t);
bool FairladyGpuCompositionDescribe(uint32_t, FgpuLayout *);
bool FairladyGpuCompositionSources(const FgpuCompose &);
bool FairladyGpuCompositionAccept(uint32_t, const FgpuCompose &, uint32_t);
bool FairladyGpuResourceCpuMap(uint32_t, bool, FgpuCpuMapping *);
bool FairladyGpuResourceSnapshot(uint32_t, const FgpuFrame &, uint32_t, uint32_t *);

#endif

