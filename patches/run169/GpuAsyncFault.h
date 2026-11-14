#pragma once
#include <stdint.h>

struct FairladyGpuAsyncFault {
    uint32_t kind, hostInfo, aoStatus, firmwareResult, readable;
};

template <class Registers>
static bool gpuAsyncFaultSample(Registers &registers, FairladyGpuAsyncFault *record)
{
    if (!record) return true;
    if (record->kind) return true;
    FairladyGpuAsyncFault sample = {};
    sample.hostInfo = registers.read(0x1f992);
    if (sample.hostInfo == UINT32_MAX) {
        sample.kind = 2;
        *record = sample;
        return true;
    }
    sample.readable = 1;
    sample.aoStatus = registers.read(0x23b05);
    if (sample.aoStatus != UINT32_MAX) sample.readable |= 2;
    sample.firmwareResult = registers.read(0x1f81c);
    if (sample.firmwareResult != UINT32_MAX) sample.readable |= 4;
    if (sample.hostInfo & (1U << 15)) sample.kind = 1;
    else if ((sample.readable & 2U) && (sample.aoStatus & 0x29U)) sample.kind = 3;
    else if ((sample.readable & 4U) && (sample.firmwareResult & 0xe00U)) sample.kind = 4;
    else if (sample.readable != 7) sample.kind = 2;
    if (!sample.kind) return false;
    *record = sample;
    return true;
}

static inline const char *gpuAsyncFaultLabel(const FairladyGpuAsyncFault &record)
{
    return record.kind == 1 ? "CM3" : record.kind == 3 ? "AO" : record.kind == 4 ? "FW" : "READ";
}
