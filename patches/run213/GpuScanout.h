#pragma once
#include <stddef.h>
#include "GpuScanoutPlan.h"
#include <IOKit/IOReturn.h>
class IOMemoryDescriptor;
class IOMemoryMap;
struct FairladyGpuBootMemory;

bool FairladyGpuScanoutRegister(IOMemoryMap *, uint32_t, uint32_t, uint64_t);
bool FairladyGpuScanoutOffer(void *, IOMemoryDescriptor *, uint64_t, uint32_t, uint32_t);
void FairladyGpuScanoutFallback(int);
bool FairladyGpuScanoutReady();
uint32_t FairladyGpuScanoutWraps();
bool FairladyGpuScanoutEmpty();
bool FairladyGpuScanoutResident();
IOReturn FairladyGpuScanoutBindFrame(uint64_t, const uint64_t *, unsigned, uint32_t *, bool);
bool FairladyGpuScanoutRange(uint32_t, uint64_t, const FgpuLayout &, bool);
IOReturn FairladyGpuScanoutFrame(uint32_t, uint32_t, const FairladyGpuScanoutPlan &, bool *);
bool FairladyGpuScanoutArm(volatile uint32_t *, uint32_t);
void FairladyGpuScanoutDisarm();
extern "C" int fairlady_gpu_scanout_allowed(void);
IOReturn FairladyGpuScanoutBegin(unsigned);
void FairladyGpuScanoutEnd(bool);
IOReturn FairladyGpuScanoutCopy(uint32_t, uint32_t, const FgpuLayout &, const FgpuLayout &, bool *);
IOReturn FairladyGpuScanoutBind(const FgpuLayout &, const uint64_t *, unsigned, uint32_t *, bool = false);
bool FairladyGpuScanoutView(uint32_t, FairladyGpuBootMemory *);
bool FairladyGpuScanoutLedger(uint32_t, uint32_t);
extern "C" int fairlady_gpu_scanout_line(char *, size_t);
extern "C" void fairlady_gpu_scanout_panic(void);

