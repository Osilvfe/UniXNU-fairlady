#pragma once
#include "GpuUserWire.h"
#include <IOKit/IOReturn.h>
#include <stddef.h>
#include "GpuResourceState.h"

extern "C" uint64_t fairlady_gpu_surface_result(void);

struct FairladyGpuUserObject {
    uint32_t handle, color, stamp, readStamp, imported, presentStamp, waitStamp, submitStamp;
    FgpuPattern pattern;
    uint32_t batchStamp, commandCount, commandHandles[FGPU_BATCH_MAX];
};
struct FairladyGpuUserCommand {
    FgpuCommandCreate definition;
    uint32_t handle, references, storage;
};
struct FairladyGpuUserSession {
    FairladyGpuUserObject objects[FGPU_OBJECTS];
    uint32_t mapped, fills, reads, finished, poisoned, imports, surfaceFills, surfaceReads, presents;
    uint32_t submits, waits;
    FairladyGpuUserCommand commands[FGPU_COMMAND_SLOTS];
    uint32_t nextCommand, commandsCreated, commandsFreed, batchIbs;
    FairladyGpuResources resources;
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
    case FGPU_COMMAND_CREATE: return input == sizeof(FgpuCommandCreate) && output == sizeof(FgpuHandle);
    case FGPU_COMMAND_FREE: return input == sizeof(FgpuHandle) && !output;
    case FGPU_BATCH: return input == sizeof(FgpuBatchSubmit) && output == sizeof(FgpuFence);
    case FGPU_ALLOC: return input == sizeof(FgpuAlloc) && output == sizeof(FgpuHandle);
    case FGPU_FILL: return input == sizeof(FgpuFill) && output == sizeof(FgpuFence);
    case FGPU_READ: return input == sizeof(FgpuHandle) && output == sizeof(FgpuPixels);
    case FGPU_FREE: return input == sizeof(FgpuHandle) && !output;
    case FGPU_FINISH: return input == sizeof(FgpuFinish) && !output;
    default: return gpuResourceSizes(method, input, output);
    }
}

static inline FairladyGpuUserCommand *gpuUserCommand(FairladyGpuUserSession &session, uint32_t handle)
{
    if (!(handle & 0x80000000U)) return nullptr;
    for (auto &command : session.commands) if (command.handle == handle) return &command;
    return nullptr;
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

#include "GpuResourceCore.h"

template <class Port>
static IOReturn gpuUserDispatch(Port &port, FairladyGpuUserSession &session, unsigned method,
    const void *input, size_t inputBytes, void *output, size_t outputBytes)
{
    if (!gpuUserSizes(method, inputBytes, outputBytes) || (inputBytes && !input) ||
        (outputBytes && !output)) return kIOReturnBadArgument;
    if (session.poisoned || !port.healthy()) return kIOReturnNotReady;
    if (method >= FGPU_RESOURCE_CREATE) return gpuResourceDispatch(port, session, method, input, output);
    if (method == FGPU_QUERY) {
        const uint64_t surface = fairlady_gpu_surface_result();
        const FgpuInfo reply = {FGPU_ABI, FGPU_R32_UINT_FILL | FGPU_READBACK | FGPU_HOST_IMPORT | FGPU_CPU_PRESENT | FGPU_INDIRECT | FGPU_COMMAND_RESOURCES | FGPU_MULTI_IB | FGPU_PERSISTENT_COMMANDS,
            32, 32, FGPU_BO_BYTES, FGPU_OBJECTS, uint32_t(surface >> 32), uint32_t(surface)};
        __builtin_memcpy(output, &reply, sizeof(reply));
        return kIOReturnSuccess;
    }
    if (method == FGPU_COMMAND_CREATE) {
        FgpuCommandCreate request; __builtin_memcpy(&request, input, sizeof(request));
        uint32_t expected[FGPU_IB_WORDS];
        if (session.finished || request.version != FGPU_ABI || request.words != FGPU_IB_WORDS ||
            request.reserved[0] || request.reserved[1] || request.reserved[2] ||
            !fgpuIbBuildRange(request.color, FGPU_IB_TARGET, FGPU_IB_FENCE, FGPU_IB_STAMP,
                request.first, request.pixels, expected)) return kIOReturnBadArgument;
        for (unsigned index = 0; index < FGPU_IB_CAPACITY; index++)
            if (request.commands[index] != (index < FGPU_IB_WORDS ? expected[index] : 0)) return kIOReturnBadArgument;
        FairladyGpuUserCommand *slot = nullptr;
        for (auto &command : session.commands) if (!command.handle) { slot = &command; break; }
        if (!slot || session.nextCommand >= 0x7ffffffeU) return kIOReturnNoResources;
        uint32_t storage = 0;
        const IOReturn status = port.commandCreate(request, &storage);
        if (status || !storage) {
            if (status == kIOReturnError || !status) session.poisoned = 1;
            return status ? status : kIOReturnError;
        }
        slot->definition = request; slot->references = 0; slot->handle = 0x80000000U | ++session.nextCommand;
        slot->storage = storage;
        session.commandsCreated++;
        const FgpuHandle reply = {slot->handle, 0}; __builtin_memcpy(output, &reply, sizeof(reply));
        return kIOReturnSuccess;
    }
    if (method == FGPU_COMMAND_FREE) {
        FgpuHandle request; __builtin_memcpy(&request, input, sizeof(request));
        if (request.reserved || session.finished) return kIOReturnBadArgument;
        auto *command = gpuUserCommand(session, request.handle);
        if (!command) return kIOReturnNotFound;
        if (command->references) return kIOReturnBusy;
        if (!port.commandFree(command->storage)) { session.poisoned = 1; return kIOReturnError; }
        *command = {}; session.commandsFreed++;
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
        *slot = {}; slot->handle = handle; slot->color = request.initialColor; slot->imported = 1;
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
        *slot = {}; slot->handle = handle;
        const FgpuHandle reply = {handle, 0};
        __builtin_memcpy(output, &reply, sizeof(reply));
        return kIOReturnSuccess;
    }
    if (method == FGPU_FINISH) {
        FgpuFinish request; __builtin_memcpy(&request, input, sizeof(request));
        if (request.reserved[0] || request.reserved[1] || request.fills != session.fills ||
            !gpuResourceFinished(session.resources) ||
            request.reads != session.reads || session.submits != session.waits || session.commandsCreated != session.commandsFreed ||
            (session.imports ? (session.imports != 2 || session.surfaceFills != 8 || session.surfaceReads != 8 || session.presents != 8 ||
                request.fills != 16 || request.reads != 16) : (request.fills != 8 || request.reads != 8)))
            return kIOReturnBadArgument;
        for (const auto &object : session.objects) if (object.handle) return kIOReturnBusy;
        for (const auto &command : session.commands) if (command.handle || command.references) return kIOReturnBusy;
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
        const bool completed = object->batchStamp == object->stamp ?
            port.completedPattern(handle, object->pattern, object->stamp) : port.completed(handle, object->color, object->stamp);
        if (!completed) {
            session.poisoned = 1; return kIOReturnError;
        }
        if (object->waitStamp != object->submitStamp) {
            for (unsigned index = 0; index < object->commandCount; index++) {
                auto *command = gpuUserCommand(session, object->commandHandles[index]);
                if (!command || !command->references) { session.poisoned = 1; return kIOReturnError; }
            }
            for (unsigned index = 0; index < object->commandCount; index++) {
                auto *command = gpuUserCommand(session, object->commandHandles[index]);
                if (!port.commandReference(command->storage, false)) { session.poisoned = 1; return kIOReturnError; }
                command->references--;
            }
            object->commandCount = 0;
            object->waitStamp = object->submitStamp; session.waits++;
        }
        const FgpuFence reply = {request.fence};
        __builtin_memcpy(output, &reply, sizeof(reply));
        return kIOReturnSuccess;
    }
    if (object->submitStamp && object->waitStamp != object->submitStamp) return kIOReturnNotReady;
    if (method == FGPU_BATCH) {
        FgpuBatchSubmit request; __builtin_memcpy(&request, input, sizeof(request));
        if (!object->imported || session.finished || request.version != FGPU_ABI || !request.count ||
            request.count > FGPU_BATCH_MAX || request.reserved || request.reserved2[0] || request.reserved2[1] ||
            request.priorFence != object->stamp) return kIOReturnBadArgument;
        FairladyGpuUserCommand *commands[FGPU_BATCH_MAX] = {};
        const FgpuCommandCreate *definitions[FGPU_BATCH_MAX] = {};
        uint32_t storages[FGPU_BATCH_MAX] = {};
        FgpuPattern pattern = {}; pattern.parts = request.count;
        unsigned first = 0;
        for (unsigned index = 0; index < FGPU_BATCH_MAX; index++) {
            if (index >= request.count) { if (request.commands[index]) return kIOReturnBadArgument; continue; }
            commands[index] = gpuUserCommand(session, request.commands[index]);
            if (!commands[index]) return kIOReturnNotFound;
            const auto &definition = commands[index]->definition;
            if (definition.first != first || definition.first != fgpuPatternFirst(request.count, index) ||
                definition.pixels != fgpuPatternCount(request.count, index) || commands[index]->references == UINT32_MAX)
                return kIOReturnBadArgument;
            first += definition.pixels; pattern.colors[index] = definition.color; definitions[index] = &definition;
            storages[index] = commands[index]->storage;
        }
        if (first != FGPU_PIXELS) return kIOReturnBadArgument;
        const FgpuPattern oldPattern = object->batchStamp == object->stamp && object->stamp ?
            object->pattern : fgpuUniformPattern(object->color);
        IOReturn status = gpuUserMap(port, session, handle);
        if (status) return status;
        if (!port.reference(handle, true)) { session.poisoned = 1; return kIOReturnError; }
        for (unsigned index = 0; index < request.count; index++) {
            if (!port.commandReference(storages[index], true)) { session.poisoned = 1; return kIOReturnError; }
            commands[index]->references++; object->commandHandles[index] = request.commands[index];
        }
        object->commandCount = request.count;
        uint32_t stamp = 0;
        status = port.batch(handle, oldPattern, object->stamp, pattern, definitions, storages, &stamp);
        if (status || !stamp) { session.poisoned = 1; return status ? status : kIOReturnError; }
        if (!port.reference(handle, false)) { session.poisoned = 1; return kIOReturnError; }
        object->pattern = pattern; object->color = pattern.colors[pattern.parts - 1];
        object->stamp = object->submitStamp = object->batchStamp = stamp;
        session.fills++; session.surfaceFills++; session.submits++; session.batchIbs += request.count;
        const FgpuFence reply = {stamp}; __builtin_memcpy(output, &reply, sizeof(reply));
        return kIOReturnSuccess;
    }
    if (method == FGPU_PRESENT) {
        FgpuPresent request; __builtin_memcpy(&request, input, sizeof(request));
        if (!object->imported || request.tile >= 4 || !request.fence || request.fence != object->stamp ||
            object->presentStamp == object->stamp || session.finished) return kIOReturnBadArgument;
        if (object->readStamp != object->stamp) return kIOReturnNotReady;
        const IOReturn status = object->batchStamp == object->stamp ?
            port.presentPattern(handle, object->pattern, object->stamp, request.tile) :
            port.present(handle, object->color, object->stamp, request.tile);
        if (status == kIOReturnError) session.poisoned = 1;
        if (status) return status;
        object->presentStamp = object->stamp;
        session.presents++;
        return kIOReturnSuccess;
    }
    if (method == FGPU_FILL || method == FGPU_SUBMIT) {
        if (object->batchStamp == object->stamp && object->stamp && object->pattern.parts > 1) return kIOReturnUnsupported;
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
        object->batchStamp = 0;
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
        const bool read = object->batchStamp == object->stamp ?
            port.readPattern(handle, object->pattern, object->stamp, static_cast<FgpuPixels *>(output)) :
            port.read(handle, object->color, object->stamp, static_cast<FgpuPixels *>(output));
        if (!read) {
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

