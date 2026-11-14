#pragma once
#include "GpuUserWire.h"
#include <IOKit/IOReturn.h>
#include <stddef.h>

extern "C" uint64_t fairlady_gpu_surface_result(void);

struct FairladyGpuUserObject {
    uint32_t handle, color, stamp, readStamp, imported, presentStamp, waitStamp, submitStamp;
};
struct FairladyGpuUserSession {
    FairladyGpuUserObject objects[FGPU_OBJECTS];
    uint32_t mapped, fills, reads, finished, poisoned, imports, surfaceFills, surfaceReads, presents;
    uint32_t submits, waits;
};

static inline FairladyGpuUserObject *gpuUserFind(FairladyGpuUserSession &session, uint32_t handle)
{
    if (!handle) return nullptr;
    for (auto &object : session.objects) if (object.handle == handle) return &object;
    return nullptr;
}

static inline bool gpuUserSizes(unsigned method, size_t input, size_t output)
{
    switch (method) {
    case FGPU_QUERY: return !input && output == sizeof(FgpuInfo);
    case FGPU_IMPORT: return input == sizeof(FgpuImport) && output == sizeof(FgpuHandle);
    case FGPU_PRESENT: return input == sizeof(FgpuPresent) && !output;
    case FGPU_SUBMIT: return input == sizeof(FgpuSubmit) && output == sizeof(FgpuFence);
    case FGPU_WAIT: return input == sizeof(FgpuWait) && output == sizeof(FgpuFence);
    case FGPU_ALLOC: return input == sizeof(FgpuAlloc) && output == sizeof(FgpuHandle);
    case FGPU_FILL: return input == sizeof(FgpuFill) && output == sizeof(FgpuFence);
    case FGPU_READ: return input == sizeof(FgpuHandle) && output == sizeof(FgpuPixels);
    case FGPU_FREE: return input == sizeof(FgpuHandle) && !output;
    case FGPU_FINISH: return input == sizeof(FgpuFinish) && !output;
    default: return false;
    }
}

template <class Port>
static IOReturn gpuUserMap(Port &port, FairladyGpuUserSession &session, uint32_t handle)
{
    if (session.mapped == handle) return kIOReturnSuccess;
    if (session.mapped && port.map(session.mapped, false)) { session.poisoned = 1; return kIOReturnError; }
    session.mapped = 0;
    if (port.map(handle, true)) { session.poisoned = 1; return kIOReturnError; }
    session.mapped = handle;
    return kIOReturnSuccess;
}

template <class Port>
static IOReturn gpuUserDispatch(Port &port, FairladyGpuUserSession &session, unsigned method,
    const void *input, size_t inputBytes, void *output, size_t outputBytes)
{
    if (!gpuUserSizes(method, inputBytes, outputBytes) || (inputBytes && !input) ||
        (outputBytes && !output)) return kIOReturnBadArgument;
    if (session.poisoned || !port.healthy()) return kIOReturnNotReady;
    if (method == FGPU_QUERY) {
        const uint64_t surface = fairlady_gpu_surface_result();
        const FgpuInfo reply = {FGPU_ABI, FGPU_R32_UINT_FILL | FGPU_READBACK | FGPU_HOST_IMPORT | FGPU_CPU_PRESENT | FGPU_INDIRECT,
            32, 32, FGPU_BO_BYTES, FGPU_OBJECTS, uint32_t(surface >> 32), uint32_t(surface)};
        __builtin_memcpy(output, &reply, sizeof(reply));
        return kIOReturnSuccess;
    }
    if (method == FGPU_IMPORT) {
        FgpuImport request; __builtin_memcpy(&request, input, sizeof(request));
        if (request.version != FGPU_ABI || request.width != 32 || request.height != 32 ||
            request.rowBytes != 128 || request.pixelFormat != FGPU_BGRA8888 ||
            request.bytes != FGPU_BO_BYTES || !request.address || (request.address & 4095) ||
            request.address > UINT64_MAX - request.bytes || request.reserved[0] || request.reserved[1])
            return kIOReturnBadArgument;
        FairladyGpuUserObject *slot = nullptr;
        for (auto &object : session.objects) if (!object.handle) { slot = &object; break; }
        if (!slot) return kIOReturnNoResources;
        uint32_t handle = 0;
        const IOReturn status = port.importBuffer(request, &handle);
        if (status) return status;
        if (!handle) return kIOReturnError;
        *slot = {handle, request.initialColor, 0, 0, 1, 0, 0, 0};
        session.imports++;
        const FgpuHandle reply = {handle, 0};
        __builtin_memcpy(output, &reply, sizeof(reply));
        return kIOReturnSuccess;
    }
    if (method == FGPU_ALLOC) {
        FgpuAlloc request; __builtin_memcpy(&request, input, sizeof(request));
        if (request.version != FGPU_ABI || request.reserved) return kIOReturnBadArgument;
        FairladyGpuUserObject *slot = nullptr;
        for (auto &object : session.objects) if (!object.handle) { slot = &object; break; }
        if (!slot) return kIOReturnNoResources;
        const uint32_t handle = port.allocate();
        if (!handle) return kIOReturnNoMemory;
        *slot = {handle, 0, 0, 0, 0, 0, 0, 0};
        const FgpuHandle reply = {handle, 0};
        __builtin_memcpy(output, &reply, sizeof(reply));
        return kIOReturnSuccess;
    }
    if (method == FGPU_FINISH) {
        FgpuFinish request; __builtin_memcpy(&request, input, sizeof(request));
        if (request.reserved[0] || request.reserved[1] || request.fills != session.fills ||
            request.reads != session.reads || session.submits != session.waits ||
            (session.imports ? (session.imports != 2 || session.surfaceFills != 8 || session.surfaceReads != 8 || session.presents != 8 ||
                request.fills != 16 || request.reads != 16) : (request.fills != 8 || request.reads != 8)))
            return kIOReturnBadArgument;
        for (const auto &object : session.objects) if (object.handle) return kIOReturnBusy;
        session.finished = 1;
        port.finished();
        return kIOReturnSuccess;
    }
    uint32_t handle = 0; __builtin_memcpy(&handle, input, sizeof(handle));
    auto *object = gpuUserFind(session, handle);
    if (!object) return kIOReturnNotFound;
    if (method == FGPU_WAIT) {
        FgpuWait request; __builtin_memcpy(&request, input, sizeof(request));
        if (request.reserved || !request.fence || request.fence != object->submitStamp ||
            request.fence != object->stamp || session.finished)
            return kIOReturnBadArgument;
        if (!port.completed(handle, object->color, object->stamp)) {
            session.poisoned = 1; return kIOReturnError;
        }
        if (object->waitStamp != object->submitStamp) {
            object->waitStamp = object->submitStamp; session.waits++;
        }
        const FgpuFence reply = {request.fence};
        __builtin_memcpy(output, &reply, sizeof(reply));
        return kIOReturnSuccess;
    }
    if (object->submitStamp && object->waitStamp != object->submitStamp) return kIOReturnNotReady;
    if (method == FGPU_PRESENT) {
        FgpuPresent request; __builtin_memcpy(&request, input, sizeof(request));
        if (!object->imported || request.tile >= 4 || !request.fence || request.fence != object->stamp ||
            object->presentStamp == object->stamp || session.finished) return kIOReturnBadArgument;
        if (object->readStamp != object->stamp) return kIOReturnNotReady;
        const IOReturn status = port.present(handle, object->color, object->stamp, request.tile);
        if (status == kIOReturnError) session.poisoned = 1;
        if (status) return status;
        object->presentStamp = object->stamp;
        session.presents++;
        return kIOReturnSuccess;
    }
    if (method == FGPU_FILL || method == FGPU_SUBMIT) {
        FgpuFill request = {};
        if (method == FGPU_SUBMIT) {
            FgpuSubmit submitted; __builtin_memcpy(&submitted, input, sizeof(submitted));
            if (!object->imported || session.finished || submitted.version != FGPU_ABI ||
                submitted.words != FGPU_IB_WORDS || submitted.priorFence != object->stamp) return kIOReturnBadArgument;
            uint32_t expected[FGPU_IB_WORDS];
            fgpuIbBuild(submitted.color, FGPU_IB_TARGET, FGPU_IB_FENCE, FGPU_IB_STAMP, expected);
            for (unsigned index = 0; index < FGPU_IB_CAPACITY; index++)
                if (submitted.commands[index] != (index < FGPU_IB_WORDS ? expected[index] : 0))
                    return kIOReturnBadArgument;
            request.handle = submitted.handle; request.color = submitted.color;
        } else __builtin_memcpy(&request, input, sizeof(request));
        if (request.reserved[0] || request.reserved[1]) return kIOReturnBadArgument;
        IOReturn status = gpuUserMap(port, session, handle);
        if (status) return status;
        if (!port.reference(handle, true)) { session.poisoned = 1; return kIOReturnError; }
        uint32_t stamp = 0;
        status = method == FGPU_SUBMIT ? port.indirect(handle, object->color, object->stamp, request.color, &stamp) :
            port.fill(handle, object->color, object->stamp, request.color, &stamp);
        if (status || !stamp) { session.poisoned = 1; return status ? status : kIOReturnError; }
        if (!port.reference(handle, false)) { session.poisoned = 1; return kIOReturnError; }
        object->color = request.color; object->stamp = stamp;
        session.fills++;
        if (object->imported) session.surfaceFills++;
        if (method == FGPU_SUBMIT) { object->submitStamp = stamp; session.submits++; }
        const FgpuFence reply = {stamp}; __builtin_memcpy(output, &reply, sizeof(reply));
        return kIOReturnSuccess;
    }
    FgpuHandle request; __builtin_memcpy(&request, input, sizeof(request));
    if (request.reserved) return kIOReturnBadArgument;
    if (method == FGPU_READ) {
        if (!object->stamp) return kIOReturnNotReady;
        if (!port.read(handle, object->color, object->stamp, static_cast<FgpuPixels *>(output))) {
            session.poisoned = 1; return kIOReturnError;
        }
        if (object->readStamp != object->stamp) {
            object->readStamp = object->stamp;
            session.reads++;
            if (object->imported) session.surfaceReads++;
        }
        return kIOReturnSuccess;
    }
    if (session.mapped == handle) {
        if (port.map(handle, false)) { session.poisoned = 1; return kIOReturnError; }
        session.mapped = 0;
    }
    if (!port.release(handle)) { session.poisoned = 1; return kIOReturnError; }
    *object = {};
    return kIOReturnSuccess;
}
