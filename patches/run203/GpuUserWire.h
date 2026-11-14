#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "GpuIndirectWire.h"
#include "GpuPattern.h"
#include "GpuResourceWire.h"

enum {
    FGPU_ABI = 11,
    FGPU_QUERY = 0, FGPU_ALLOC = 1, FGPU_FILL = 2, FGPU_READ = 3, FGPU_FREE = 4, FGPU_FINISH = 5, FGPU_IMPORT = 6, FGPU_PRESENT = 7,
    FGPU_SUBMIT = 8, FGPU_WAIT = 9,
    FGPU_COMMAND_CREATE = 10, FGPU_COMMAND_FREE = 11, FGPU_BATCH = 12,
    FGPU_COMMAND_SLOTS = 16, FGPU_BATCH_MAX = 4,
    FGPU_PIXELS = 1024, FGPU_BO_BYTES = 16384, FGPU_OBJECTS = 4,
    FGPU_R32_UINT_FILL = 1, FGPU_READBACK = 2, FGPU_HOST_IMPORT = 4, FGPU_CPU_PRESENT = 8, FGPU_INDIRECT = 16,
    FGPU_COMMAND_RESOURCES = 32, FGPU_MULTI_IB = 64, FGPU_PERSISTENT_COMMANDS = 128,
    FGPU_BGRA8888 = 0x42475241
};
typedef struct { uint32_t version, flags, width, height, bytes, objects, surfaceMethod, surfaceError; } FgpuInfo;
typedef struct { uint32_t version, reserved; } FgpuAlloc;
typedef struct {
    uint64_t address, bytes;
    uint32_t version, width, height, rowBytes, pixelFormat, initialColor, reserved[2];
} FgpuImport;
typedef struct { uint32_t handle, reserved; } FgpuHandle;
typedef struct { uint32_t handle, color, reserved[2]; } FgpuFill;
typedef struct { uint64_t fence; } FgpuFence;
typedef struct { uint32_t handle, tile; uint64_t fence; } FgpuPresent;
typedef struct {
    uint32_t handle, version, color, words;
    uint64_t priorFence;
    uint32_t commands[FGPU_IB_CAPACITY];
} FgpuSubmit;
typedef struct { uint32_t handle, reserved; uint64_t fence; } FgpuWait;
typedef struct {
    uint32_t version, color, first, pixels, words, reserved[3];
    uint32_t commands[FGPU_IB_CAPACITY];
} FgpuCommandCreate;
typedef struct {
    uint32_t handle, version, count, reserved;
    uint64_t priorFence;
    uint32_t commands[FGPU_BATCH_MAX], reserved2[2];
} FgpuBatchSubmit;
typedef struct { uint32_t fills, reads, reserved[2]; } FgpuFinish;
typedef struct { uint32_t pixels[FGPU_PIXELS]; } FgpuPixels;

#if defined(__cplusplus)
static_assert(sizeof(FgpuImport) == 48, "GPU import wire layout");
static_assert(sizeof(FgpuPresent) == 16, "GPU present wire layout");
static_assert(sizeof(FgpuSubmit) == 280 && sizeof(FgpuWait) == 16, "GPU indirect wire layout");
static_assert(sizeof(FgpuCommandCreate) == 288 && sizeof(FgpuBatchSubmit) == 48, "GPU command/batch layout");
static_assert(sizeof(FgpuInfo) == 32 && sizeof(FgpuAlloc) == 8 && sizeof(FgpuHandle) == 8, "GPU wire layout");
static_assert(sizeof(FgpuFill) == 16 && sizeof(FgpuFence) == 8 && sizeof(FgpuPixels) == 4096, "GPU wire layout");
#endif

