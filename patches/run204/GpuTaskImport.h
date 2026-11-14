#pragma once
#include <IOKit/IOReturn.h>
#include <kern/task.h>
#include <stdint.h>
#include "GpuPattern.h"
#include "GpuLayout.h"

class IOMemoryDescriptor;
enum { FGPU_IMPORT_BYTES = 16384, FGPU_IMPORT_PAGES = 4, FGPU_IMPORT_PAGE_BYTES = 4096 };

struct FairladyGpuTaskImport {
    IOMemoryDescriptor *descriptor;
    uint64_t physical[FGPU_MAX_RESOURCE_PAGES];
    volatile uint32_t *aliases[FGPU_MAX_RESOURCE_PAGES];
    uint32_t guards[3 * 1024];
    uint32_t references;
    bool prepared, quarantined;
    uint32_t pages, initialColor;
    FgpuLayout layout;
};

IOReturn FairladyGpuTaskImportBind(FairladyGpuTaskImport &, task_t, uint64_t, uint64_t, unsigned, uint32_t, const FgpuLayout * = nullptr);
IOReturn FairladyGpuTaskImportUnbind(FairladyGpuTaskImport &);
IOReturn FairladyGpuTaskImportAcquire(FairladyGpuTaskImport &);
IOReturn FairladyGpuTaskImportRetire(FairladyGpuTaskImport &, bool);
bool FairladyGpuTaskImportSyncRange(FairladyGpuTaskImport &, unsigned, unsigned);
bool FairladyGpuTaskImportSync(FairladyGpuTaskImport &);
bool FairladyGpuTaskImportLedger(const FairladyGpuTaskImport &, uint32_t);
bool FairladyGpuTaskImportPatternLedger(const FairladyGpuTaskImport &, const FgpuPattern &);
bool FairladyGpuTaskImportFrameLedger(const FairladyGpuTaskImport &, const FgpuFrame &);

