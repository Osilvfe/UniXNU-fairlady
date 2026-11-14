#pragma once
#include <IOKit/IOReturn.h>
#include "GpuNativeSubmit.h"

bool FairladyGpuNativeAvailable();
bool FairladyGpuNativeBegin();
bool FairladyGpuNativeEnd();
bool FairladyGpuNativeLock();
void FairladyGpuNativeUnlock();
bool FairladyGpuNativeActivate(bool);
int FairladyGpuNativeMap(uint32_t, uint64_t, const uint64_t *, unsigned, unsigned, unsigned, bool);
IOReturn FairladyGpuNativeExecute(FairladyGpuNativeProgram &, bool *);
void FairladyGpuNativePoison();
uint64_t FairladyGpuNativeTimestamp();
extern "C" int fairlady_gpu_native_line(char *, size_t);
extern "C" int fairlady_gpu_native_summary(uint32_t *, uint32_t *, uint32_t *, uint32_t *);

