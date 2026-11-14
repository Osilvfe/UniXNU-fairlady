static HostSurface *makeHostSurface(uint32_t color)
{
    HostDictionary properties = {{1}, {{kIOSurfaceWidth, 32}, {kIOSurfaceHeight, 32},
        {kIOSurfaceBytesPerRow, 128}, {kIOSurfaceBytesPerElement, 4}, {kIOSurfacePixelFormat, FGPU_BGRA8888},
        {kIOSurfaceAllocSize, 16384}, {kIOSurfaceCacheMode, 0}}};
    auto *surface = static_cast<HostSurface *>(IOSurfaceCreate(&properties));
    std::fill(std::begin(surface->cpu), std::end(surface->cpu), color);
    return surface;
}

static void releaseMockQuarantine()
{
    OwnedPort ownedPort;
    ownedFault = 0;
    for (auto &owned : ownedBuffers) {
        owned.quarantined = false;
        assert(gpuOwnedRelease(ownedPort, owned));
    }
    for (auto &imported : surfaceImports) if (imported.descriptor) {
        imported.references = 0;
        imported.quarantined = false;
        assert(FairladyGpuTaskImportUnbind(imported) == kIOReturnSuccess);
    }
    for (auto *surface : hostSurfaces) if (surface && surface->references) CFRelease(surface);
}

static void testSurfaceFailures()
{
    for (unsigned reason = 1; reason <= 6; reason++) {
        Port candidate;
        if (reason == 1) candidate.activeBoot = nullptr;
        if (reason == 2) { candidate.badMode = 11; candidate.doorbells = 1; }
        if (reason == 3) candidate.badMode = 7;
        if (reason == 4) candidate.badMode = 6;
        if (reason == 5) candidate.badMode = 219;
        assert(candidate.gpuIdle() == (reason == 6));
        assert(candidate.idleReason == reason);
        if (reason >= 4) assert(candidate.idleAo == (reason == 4 ? 1U << 23 : 0));
    }
    for (bool indirect : {false, true})
    for (unsigned mode : {201U, 202U, 203U, 204U, 205U, 206U, 210U, 211U, 212U, 301U, 302U}) {
        if (!indirect && (mode == 210 || mode == 211 || mode == 212)) continue;
        releaseMockQuarantine();
        resetPort(); resetVm();
        userReady = userPoisoned = userStamp = 0;
        userStatus = {};
        auto &execution = bootPort.stable;
        for (unsigned serial = 0; serial < gpuSubmitCount; serial++)
            assert(FairladyGpuSubmitNext(&bootPort.boot, &execution) == kIOReturnSuccess);
        for (unsigned round = 0; round < gpuBlitRounds; round++)
            assert(FairladyGpuBlitNext(&bootPort.boot, &execution) == kIOReturnSuccess);
        assert(FairladyGpuVmTest(&bootPort.boot, &execution) == kIOReturnSuccess);
        assert(FairladyGpuUserInitialize(&bootPort.boot, execution));
        auto *surface = makeHostSurface(0xa5a55a5a);
        FgpuImport request = {uintptr_t(surface->cpu), 16384, FGPU_ABI, 32, 32, 128,
            FGPU_BGRA8888, 0xa5a55a5a, {0, 0}};
        FairladyGpuUserSession session = {};
        FgpuHandle handle = {};
        const unsigned initialReleases = descriptorReleases;
        request.rowBytes = 124;
        assert(FairladyGpuUserCall(session, FGPU_IMPORT, &request, sizeof(request), &handle, sizeof(handle)) == kIOReturnBadArgument);
        request.rowBytes = 128;
        assert(FairladyGpuUserCall(session, FGPU_IMPORT, &request, sizeof(request), &handle, sizeof(handle)) == kIOReturnSuccess);
        assert(surface->kernelReferences == 1 && surface->pins == 1);
        if (mode == 301) cacheMode = 3;
        else if (mode == 302) surface->cpu[2000] ^= 1;
        else bootPort.badMode = mode;
        const FgpuFill fill = {handle.handle, 0xff112233, {0, 0}};
        FgpuFence fence = {};
        FgpuSubmit submitted = {};
        submitted.handle = handle.handle; submitted.version = FGPU_ABI;
        submitted.color = fill.color; submitted.words = FGPU_IB_WORDS;
        fgpuIbBuild(fill.color, FGPU_IB_TARGET, FGPU_IB_FENCE, FGPU_IB_STAMP, submitted.commands);
        const IOReturn fillStatus = indirect ?
            FairladyGpuUserCall(session, FGPU_SUBMIT, &submitted, sizeof(submitted), &fence, sizeof(fence)) :
            FairladyGpuUserCall(session, FGPU_FILL, &fill, sizeof(fill), &fence, sizeof(fence));
        if (fillStatus != kIOReturnError) std::fprintf(stderr, "surface fault mode=%u status=%d detail=%u\n", mode, fillStatus, userStatus.detail);
        assert(fillStatus == kIOReturnError);
        assert(session.poisoned && userPoisoned && !bootPort.resets && testVm.allocated);
        const auto *object = gpuVmFind(testVm, handle.handle);
        assert(object && object->references == 1 && object->mapped);
        assert(surfaceImports[object - testVm.objects].references == 1);
        if (indirect && mode < 300) assert(bootPort.surface[1024] && !bootPort.activeIndirect);
        if (indirect && mode == 212) {
            assert(userStatus.detail == 212 && userStatus.idleReason == 4 && userStatus.idleAo == 1U << 23);
            assert(!userStatus.observedFence && !session.submits && !session.waits);
        }
        assert(FairladyGpuUserClose(session) != kIOReturnSuccess && descriptorReleases == initialReleases);
        CFRelease(surface);
        assert(!surface->references && surface->kernelReferences == 1 && surface->pins == 1);
        cacheMode = 0;
    }
    releaseMockQuarantine();
    assert(!cacheDepth);
    auto *surface = makeHostSurface(0x12345678);
    FairladyGpuTaskImport imported = {};
    const uint64_t address = uintptr_t(surface->cpu);
    for (task_t task : {task_t(nullptr), kernel_task, reinterpret_cast<task_t>(3)})
        assert(FairladyGpuTaskImportBind(imported, task, address, 16384, 36, 0x12345678) == kIOReturnNotPermitted);
    assert(FairladyGpuTaskImportBind(imported, current_task(), address + 1, 16384, 36, 0x12345678) == kIOReturnBadArgument);
    assert(FairladyGpuTaskImportBind(imported, current_task(), address, 4096, 36, 0x12345678) == kIOReturnBadArgument);
    assert(FairladyGpuTaskImportBind(imported, current_task(), address, 16384, 48, 0x12345678) == kIOReturnBadArgument);
    readOnlyDescriptor = true;
    assert(FairladyGpuTaskImportBind(imported, current_task(), address, 16384, 36, 0x12345678) == kIOReturnNotPermitted);
    readOnlyDescriptor = false;
    for (unsigned index = 0; index < 4; index++) {
        const uint64_t physical = surface->physical[index];
        for (uint64_t invalid : {UINT64_C(0), UINT64_C(1), UINT64_C(1) << 36}) {
            surface->physical[index] = invalid;
            assert(FairladyGpuTaskImportBind(imported, current_task(), address, 16384, 36, 0x12345678) == kIOReturnUnsupported);
        }
        surface->physical[index] = physical;
        shortSegment = index;
        assert(FairladyGpuTaskImportBind(imported, current_task(), address, 16384, 36, 0x12345678) == kIOReturnUnsupported);
        shortSegment = UINT32_MAX;
    }
    for (unsigned mode : {1U, 2U}) {
        cacheMode = mode;
        assert(FairladyGpuTaskImportBind(imported, current_task(), address, 16384, 36, 0x12345678) == kIOReturnUnsupported);
    }
    cacheMode = 0;
    for (size_t invalid : {size_t(0), size_t(3), size_t(8192)}) {
        cacheLine = invalid;
        assert(FairladyGpuTaskImportBind(imported, current_task(), address, 16384, 36, 0x12345678) == kIOReturnUnsupported && !cacheDepth);
    }
    cacheLine = 64;
    assert(FairladyGpuTaskImportBind(imported, current_task(), address, 16384, 36, 0x12345678) == kIOReturnSuccess);
    assert(FairladyGpuTaskImportAcquire(imported) == kIOReturnSuccess);
    assert(FairladyGpuTaskImportUnbind(imported) == kIOReturnBusy);
    assert(FairladyGpuTaskImportRetire(imported, false) == kIOReturnNotReady);
    assert(FairladyGpuTaskImportUnbind(imported) == kIOReturnBusy && imported.references == 1);
    imported.references = 0;
    imported.quarantined = false;
    failComplete = 1;
    assert(FairladyGpuTaskImportUnbind(imported) == kIOReturnError && imported.quarantined);
    assert(FairladyGpuTaskImportUnbind(imported) == kIOReturnBusy);
    failComplete = 0;
    imported.quarantined = false;
    assert(FairladyGpuTaskImportUnbind(imported) == kIOReturnSuccess);
    CFRelease(surface);
    assert(std::all_of(hostSurfaces.begin(), hostSurfaces.end(), [](const auto *entry) { return !entry; }));
    puts("PASS: actual import/cache/fill/core with noncontiguous physical pages, separate CPU/device cache views, lost pixels/fences/ACK/idle, guard damage, stale cache, failed pin, cross-task and unknown-DMA retained pins");
}

