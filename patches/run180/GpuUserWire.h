#pragma once
#include <stdint.h>

enum {
    FGPU_ABI = 1,
    FGPU_QUERY = 0, FGPU_ALLOC = 1, FGPU_FILL = 2, FGPU_READ = 3, FGPU_FREE = 4, FGPU_FINISH = 5,
    FGPU_PIXELS = 1024, FGPU_BO_BYTES = 16384, FGPU_OBJECTS = 4,
    FGPU_R32_UINT_FILL = 1, FGPU_READBACK = 2
};
typedef struct { uint32_t version, flags, width, height, bytes, objects; } FgpuInfo;
typedef struct { uint32_t version, reserved; } FgpuAlloc;
typedef struct { uint32_t handle, reserved; } FgpuHandle;
typedef struct { uint32_t handle, color, reserved[2]; } FgpuFill;
typedef struct { uint64_t fence; } FgpuFence;
typedef struct { uint32_t fills, reads, reserved[2]; } FgpuFinish;
typedef struct { uint32_t pixels[FGPU_PIXELS]; } FgpuPixels;

#if defined(__cplusplus)
static_assert(sizeof(FgpuInfo) == 24 && sizeof(FgpuAlloc) == 8 && sizeof(FgpuHandle) == 8, "GPU wire layout");
static_assert(sizeof(FgpuFill) == 16 && sizeof(FgpuFence) == 8 && sizeof(FgpuPixels) == 4096, "GPU wire layout");
#endif
