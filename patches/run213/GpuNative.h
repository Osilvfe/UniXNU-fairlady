#pragma once
#include <IOKit/IOReturn.h>
#include "GpuNativeSubmit.h"
#include <kern/task.h>

class IOUserClient;
extern "C" IOReturn fairlady_gpu_native_cpu_map_policy(IOUserClient *, task_t, uint32_t, uint64_t);
extern "C" void fairlady_gpu_native_cpu_map_observed(IOUserClient *, IOReturn);

bool FairladyGpuNativeAvailable();
bool FairladyGpuNativeBegin();
bool FairladyGpuNativeEnd();
bool FairladyGpuNativeLock();
void FairladyGpuNativeUnlock();
bool FairladyGpuNativeActivate(bool);
int FairladyGpuNativeMap(uint32_t, uint64_t, const uint64_t *, unsigned, unsigned, unsigned, bool);
IOReturn FairladyGpuNativeExecute(FairladyGpuNativeProgram &, bool *);
bool FairladyGpuNativeLastExecution(FairladyGpuNativeRunReport *);
void FairladyGpuNativePoison();
uint64_t FairladyGpuNativeTimestamp();
extern "C" int fairlady_gpu_native_line(char *, size_t);
extern "C" int fairlady_gpu_native_summary(uint32_t *, uint32_t *, uint32_t *, uint32_t *);
