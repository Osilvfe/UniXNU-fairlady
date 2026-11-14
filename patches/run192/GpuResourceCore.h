#pragma once

static inline FairladyGpuResource *gpuResourceFind(FairladyGpuResources &state, uint32_t handle)
{
    if (!handle) return nullptr;
    for (auto &resource : state.objects) if (resource.handle == handle) return &resource;
    return nullptr;
}

static inline FairladyGpuProgram *gpuProgramFind(FairladyGpuResources &state, uint32_t handle)
{
    if (!handle) return nullptr;
    for (auto &program : state.programs) if (program.handle == handle) return &program;
    return nullptr;
}

static inline bool gpuResourceFinished(const FairladyGpuResources &state)
{
    if (state.created != state.freed || state.programsCreated != state.programsFreed ||
        state.submitted != state.waited || state.submitted != state.readFrames || state.submitted != state.presents) return false;
    for (const auto &resource : state.objects) if (resource.handle) return false;
    for (const auto &program : state.programs) if (program.handle || program.references) return false;
    return true;
}

template <class Port>
static IOReturn gpuResourceDispatch(Port &port, FairladyGpuUserSession &session, unsigned method,
    const void *input, void *output)
{
    auto &state = session.resources;
    if (session.finished) return kIOReturnBadArgument;
    if (method == FGPU_CAPABILITIES) {
        const FgpuCapabilities reply = {FGPU_ABI, 7, FGPU_MAX_WIDTH, FGPU_MAX_HEIGHT, FGPU_MAX_ROW_BYTES, 64,
            FGPU_MAX_RESOURCE_BYTES, FGPU_MAX_PRIVATE_BYTES, 4096, 4, FGPU_PROGRAM_SLOTS, 4};
        __builtin_memcpy(output, &reply, sizeof(reply)); return kIOReturnSuccess;
    }
    if (method == FGPU_RESOURCE_CREATE) {
        FgpuResourceCreate request; __builtin_memcpy(&request, input, sizeof(request));
        if (request.version != FGPU_ABI || request.reserved || !fgpuLayoutValid(&request.layout, request.kind) ||
            (request.kind == FGPU_RESOURCE_BO ? request.address != 0 : !request.address ||
                (request.address & 4095) || request.address > UINT64_MAX - request.layout.bytes)) return kIOReturnBadArgument;
        FairladyGpuResource *slot = nullptr;
        for (auto &resource : state.objects) if (!resource.handle) { slot = &resource; break; }
        if (!slot) return kIOReturnNoResources;
        uint32_t handle = 0;
        const IOReturn status = port.resourceCreate(request, &handle);
        if (status || !handle) {
            if (status == kIOReturnError || !status) session.poisoned = 1;
            return status ? status : kIOReturnError;
        }
        *slot = {}; slot->handle = handle; slot->kind = request.kind;
        slot->initialColor = request.initialColor; slot->layout = request.layout;
        state.created++;
        unsigned resident = 0;
        for (const auto &resource : state.objects) resident += resource.handle != 0;
        if (resident > state.residentPeak) state.residentPeak = resident;
        const FgpuHandle reply = {handle, 0}; __builtin_memcpy(output, &reply, sizeof(reply));
        return kIOReturnSuccess;
    }
    if (method == FGPU_PROGRAM_FREE) {
        FgpuHandle request; __builtin_memcpy(&request, input, sizeof(request));
        if (request.reserved) return kIOReturnBadArgument;
        auto *program = gpuProgramFind(state, request.handle);
        if (!program) return kIOReturnNotFound;
        if (program->references) return kIOReturnBusy;
        if (!port.programFree(program->storages, program->frame.count)) { session.poisoned = 1; return kIOReturnError; }
        *program = {}; state.programsFreed++; return kIOReturnSuccess;
    }
    uint32_t handle = 0;
    if (method == FGPU_PROGRAM_CREATE) __builtin_memcpy(&handle, static_cast<const uint8_t *>(input) + 4, sizeof(handle));
    else __builtin_memcpy(&handle, input, sizeof(handle));
    auto *resource = gpuResourceFind(state, handle);
    if (!resource) return kIOReturnNotFound;
    if (method == FGPU_RESOURCE_INFO) {
        FgpuHandle request; __builtin_memcpy(&request, input, sizeof(request));
        if (request.reserved) return kIOReturnBadArgument;
        const FgpuResourceInfo reply = {FGPU_ABI, handle, resource->kind, resource->initialColor, resource->layout, port.resourceAddress(handle)};
        __builtin_memcpy(output, &reply, sizeof(reply)); return kIOReturnSuccess;
    }
    if (method == FGPU_RESOURCE_WAIT) {
        FgpuWait request; __builtin_memcpy(&request, input, sizeof(request));
        if (request.reserved || !request.fence || request.fence != resource->stamp) return kIOReturnBadArgument;
        if (!port.resourceCompleted(handle, resource->frame, resource->stamp)) { session.poisoned = 1; return kIOReturnError; }
        if (resource->waited != resource->stamp) {
            auto *program = gpuProgramFind(state, resource->program);
            if (!program || !program->references ||
                !port.programReference(program->storages, program->frame.count, false)) {
                session.poisoned = 1; return kIOReturnError;
            }
            program->references--; resource->waited = resource->stamp; state.waited++;
        }
        const FgpuFence reply = {request.fence}; __builtin_memcpy(output, &reply, sizeof(reply));
        return kIOReturnSuccess;
    }
    if (resource->stamp != resource->waited) return kIOReturnNotReady;
    if (method == FGPU_CPU_MAP || method == FGPU_CPU_UNMAP) {
        FgpuHandle request; __builtin_memcpy(&request, input, sizeof(request));
        if (request.reserved) return kIOReturnBadArgument;
        if (resource->kind != FGPU_RESOURCE_BO) return kIOReturnNotPermitted;
        const bool map = method == FGPU_CPU_MAP;
        if (map ? resource->cpuMapped != 0 : !resource->cpuMapped) return kIOReturnBadArgument;
        if (!port.resourceCpuMap(handle, map, static_cast<FgpuCpuMapping *>(output))) return kIOReturnNoMemory;
        resource->cpuMapped = map;
        if (map) state.cpuMaps++;
        return kIOReturnSuccess;
    }
    if (method == FGPU_PROGRAM_CREATE) {
        FgpuProgramCreate request; __builtin_memcpy(&request, input, sizeof(request));
        if (request.version != FGPU_ABI || !fgpuFrameValid(&resource->layout, &request.frame)) return kIOReturnBadArgument;
        FairladyGpuProgram *slot = nullptr;
        for (auto &program : state.programs) if (!program.handle) { slot = &program; break; }
        if (!slot || state.nextProgram >= 0x3ffffffeU) return kIOReturnNoResources;
        uint32_t storages[4] = {};
        const IOReturn status = port.programCreate(handle, resource->layout, request.frame, storages);
        if (status) { if (status == kIOReturnError) session.poisoned = 1; return status; }
        *slot = {}; slot->handle = 0x40000000U | ++state.nextProgram;
        slot->resource = handle; slot->frame = request.frame;
        for (unsigned index = 0; index < 4; index++) slot->storages[index] = storages[index];
        state.programsCreated++;
        const FgpuHandle reply = {slot->handle, 0}; __builtin_memcpy(output, &reply, sizeof(reply));
        return kIOReturnSuccess;
    }
    if (method == FGPU_RENDER) {
        FgpuRender request; __builtin_memcpy(&request, input, sizeof(request));
        auto *program = gpuProgramFind(state, request.program);
        if (!program || program->resource != handle) return kIOReturnNotFound;
        if (program->references || request.priorFence != resource->stamp) return kIOReturnBadArgument;
        IOReturn status = kIOReturnSuccess;
        if (!port.reference(handle, true) || !port.programReference(program->storages, program->frame.count, true)) {
            session.poisoned = 1; return kIOReturnError;
        }
        program->references++;
        uint32_t stamp = 0;
        status = port.render(handle, resource->layout, resource->frame, program->frame,
            program->storages, resource->stamp, &stamp);
        if (status || !stamp) { session.poisoned = 1; return status ? status : kIOReturnError; }
        if (!port.reference(handle, false)) { session.poisoned = 1; return kIOReturnError; }
        resource->stamp = stamp; resource->program = program->handle; resource->frame = program->frame;
        state.submitted++;
        const FgpuFence reply = {stamp}; __builtin_memcpy(output, &reply, sizeof(reply));
        return kIOReturnSuccess;
    }
    if (method == FGPU_RESOURCE_READ) {
        FgpuResourceRead request; __builtin_memcpy(&request, input, sizeof(request));
        if (request.reserved || !request.words || request.words > FGPU_PIXELS ||
            request.wordOffset > resource->layout.bytes / 4 || request.words > resource->layout.bytes / 4 - request.wordOffset)
            return kIOReturnBadArgument;
        if (!resource->stamp) return kIOReturnNotReady;
        if (!port.resourceRead(handle, resource->frame, resource->stamp, request.wordOffset, request.words,
            static_cast<FgpuPixels *>(output))) { session.poisoned = 1; return kIOReturnError; }
        if (resource->readStamp != resource->stamp) { resource->readStamp = resource->stamp; state.readFrames++; }
        return kIOReturnSuccess;
    }
    if (method == FGPU_RESOURCE_PRESENT) {
        FgpuPresent request; __builtin_memcpy(&request, input, sizeof(request));
        if (request.tile >= 4 || !request.fence || request.fence != resource->stamp || resource->presentStamp == resource->stamp)
            return kIOReturnBadArgument;
        if (resource->readStamp != resource->stamp) return kIOReturnNotReady;
        const IOReturn status = port.resourcePresent(handle, resource->frame, resource->stamp, request.tile);
        if (status) { if (status == kIOReturnError) session.poisoned = 1; return status; }
        resource->presentStamp = resource->stamp; state.presents++; return kIOReturnSuccess;
    }
    FgpuHandle request; __builtin_memcpy(&request, input, sizeof(request));
    if (method != FGPU_RESOURCE_FREE || request.reserved) return kIOReturnBadArgument;
    for (const auto &program : state.programs) if (program.handle && program.resource == handle) return kIOReturnBusy;
    if (resource->cpuMapped) return kIOReturnBusy;
    if (port.map(handle, false)) { session.poisoned = 1; return kIOReturnError; }
    if (!port.release(handle)) { session.poisoned = 1; return kIOReturnError; }
    *resource = {}; state.freed++; return kIOReturnSuccess;
}
