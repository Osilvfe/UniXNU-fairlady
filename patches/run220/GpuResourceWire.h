#pragma once
#include "GpuLayout.h"
#include "GpuComposeWire.h"

enum {
    FGPU_RESOURCE_CREATE = 13, FGPU_RESOURCE_INFO = 14, FGPU_PROGRAM_CREATE = 15,
    FGPU_RENDER = 16, FGPU_RESOURCE_WAIT = 17, FGPU_RESOURCE_READ = 18,
    FGPU_RESOURCE_PRESENT = 19, FGPU_PROGRAM_FREE = 20, FGPU_RESOURCE_FREE = 21,
    FGPU_CAPABILITIES = 22, FGPU_CPU_MAP = 23, FGPU_CPU_UNMAP = 24, FGPU_PROGRAM_SLOTS = 8
};
typedef struct {
    uint32_t version, kind, initialColor, reserved;
    uint64_t address;
    FgpuLayout layout;
} FgpuResourceCreate;
typedef struct { uint32_t version, handle, kind, initialColor; FgpuLayout layout; uint64_t gpuAddress; } FgpuResourceInfo;
typedef struct { uint32_t version, handle; FgpuFrame frame; } FgpuProgramCreate;
typedef struct { uint32_t handle, program; uint64_t priorFence; } FgpuRender;
typedef struct { uint32_t handle, wordOffset, words, reserved; } FgpuResourceRead;
typedef struct { uint64_t address, bytes; } FgpuCpuMapping;
typedef struct { uint32_t version, flags, maxWidth, maxHeight, maxRowBytes, rowAlignment,
    maxSurfaceBytes, maxBoBytes, maxOffset, resourceSlots, programSlots, rectangles; } FgpuCapabilities;

#if defined(__cplusplus)
static_assert(sizeof(FgpuLayout) == 32 && sizeof(FgpuRect) == 32 && sizeof(FgpuFrame) == 144, "render layout");
static_assert(sizeof(FgpuResourceCreate) == 56 && sizeof(FgpuResourceInfo) == 56, "resource wire");
static_assert(sizeof(FgpuProgramCreate) == 152 && sizeof(FgpuRender) == 16, "render wire");
static_assert(sizeof(FgpuResourceRead) == 16 && sizeof(FgpuCapabilities) == 48, "capability wire");
#endif

