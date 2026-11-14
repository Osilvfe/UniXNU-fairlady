#pragma once
#include "GpuResourceWire.h"

struct FairladyGpuResource {
    uint32_t handle, kind, initialColor, stamp, waited, readStamp, presentStamp, program, cpuMapped, source, composed, composeCount, composeSources[4], composeStorages[4];
    FgpuLayout layout;
    FgpuFrame frame;
};
struct FairladyGpuProgram {
    uint32_t handle, resource, references, storages[4];
    FgpuFrame frame;
};
struct FairladyGpuResources {
    FairladyGpuResource objects[4];
    FairladyGpuProgram programs[FGPU_PROGRAM_SLOTS];
    uint32_t nextProgram, created, freed, programsCreated, programsFreed, submitted, waited, readFrames, presents, cpuMaps, residentPeak, composed, composeWaits, committed;
};

static inline bool gpuResourceSizes(unsigned method, size_t input, size_t output)
{
    switch (method) {
    case FGPU_RESOURCE_CREATE: return input == sizeof(FgpuResourceCreate) && output == sizeof(FgpuHandle);
    case FGPU_RESOURCE_INFO: return input == sizeof(FgpuHandle) && output == sizeof(FgpuResourceInfo);
    case FGPU_PROGRAM_CREATE: return input == sizeof(FgpuProgramCreate) && output == sizeof(FgpuHandle);
    case FGPU_RENDER: return input == sizeof(FgpuRender) && output == sizeof(FgpuFence);
    case FGPU_RESOURCE_WAIT: return input == sizeof(FgpuWait) && output == sizeof(FgpuFence);
    case FGPU_RESOURCE_READ: return input == sizeof(FgpuResourceRead) && output == sizeof(FgpuPixels);
    case FGPU_RESOURCE_PRESENT: return input == sizeof(FgpuPresent) && !output;
    case FGPU_SOURCE_COMMIT: return input == sizeof(FgpuHandle) && !output;
    case FGPU_COMPOSE: return input == sizeof(FgpuCompose) && output == sizeof(FgpuFence);
    case FGPU_CPU_MAP: return input == sizeof(FgpuHandle) && output == sizeof(FgpuCpuMapping);
    case FGPU_CPU_UNMAP: case FGPU_PROGRAM_FREE: case FGPU_RESOURCE_FREE: return input == sizeof(FgpuHandle) && !output;
    case FGPU_CAPABILITIES: return !input && output == sizeof(FgpuCapabilities);
    default: return false;
    }
}

