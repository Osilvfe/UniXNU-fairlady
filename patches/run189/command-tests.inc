static FgpuCommandCreate commandDefinition(unsigned parts, unsigned part)
{
    const uint32_t palette[] = {0xff13579b, 0xffabcdef, 0xff674521, 0xff112233};
    FgpuCommandCreate request = {};
    request.version = FGPU_ABI; request.color = palette[part];
    request.first = fgpuPatternFirst(parts, part); request.pixels = fgpuPatternCount(parts, part);
    request.words = FGPU_IB_WORDS;
    assert(fgpuIbBuildRange(request.color, FGPU_IB_TARGET, FGPU_IB_FENCE, FGPU_IB_STAMP,
        request.first, request.pixels, request.commands));
    return request;
}

static FgpuHandle importTestSurface(FairladyGpuUserSession &session, HostSurface *surface)
{
    const FgpuImport request = {uintptr_t(surface->cpu), 16384, FGPU_ABI, 32, 32, 128,
        FGPU_BGRA8888, 0xa5a55a5a, {0, 0}};
    FgpuHandle handle = {};
    assert(FairladyGpuUserCall(session, FGPU_IMPORT, &request, sizeof(request), &handle, sizeof(handle)) == kIOReturnSuccess);
    return handle;
}

static FgpuBatchSubmit createTestBatch(FairladyGpuUserSession &session, uint32_t handle, unsigned parts)
{
    FgpuBatchSubmit batch = {};
    batch.version = FGPU_ABI; batch.handle = handle; batch.count = parts;
    for (unsigned part = 0; part < parts; part++) {
        auto request = commandDefinition(parts, part);
        FgpuHandle resource = {};
        assert(FairladyGpuUserCall(session, FGPU_COMMAND_CREATE, &request, sizeof(request), &resource, sizeof(resource)) == kIOReturnSuccess);
        batch.commands[part] = resource.handle;
        memset(request.commands, 0xa5, sizeof(request.commands));
    }
    return batch;
}

static void testCommandResources()
{
    releaseMockQuarantine(); prepareUserProbe();
    FgpuHandle handles[FGPU_COMMAND_SLOTS] = {};
    auto request = commandDefinition(1, 0);
    const unsigned sent = bootPort.doorbells;
    for (auto &handle : handles)
        assert(FairladyGpuUserCall(userSession, FGPU_COMMAND_CREATE, &request, sizeof(request), &handle, sizeof(handle)) == kIOReturnSuccess);
    FgpuHandle extra = {};
    assert(FairladyGpuUserCall(userSession, FGPU_COMMAND_CREATE, &request, sizeof(request), &extra, sizeof(extra)) == kIOReturnNoResources);
    FairladyGpuUserSession foreign = {};
    assert(FairladyGpuUserCall(foreign, FGPU_COMMAND_FREE, handles, sizeof(FgpuHandle), nullptr, 0) == kIOReturnNotFound);
    const uint32_t old = handles[0].handle;
    assert(FairladyGpuUserCall(userSession, FGPU_COMMAND_FREE, handles, sizeof(FgpuHandle), nullptr, 0) == kIOReturnSuccess);
    assert(FairladyGpuUserCall(userSession, FGPU_COMMAND_CREATE, &request, sizeof(request), &handles[0], sizeof(handles[0])) == kIOReturnSuccess);
    assert(old != handles[0].handle);
    const FgpuHandle stale = {old, 0};
    assert(FairladyGpuUserCall(userSession, FGPU_COMMAND_FREE, &stale, sizeof(stale), nullptr, 0) == kIOReturnNotFound);
    assert(bootPort.doorbells == sent && !testVm.allocated && !testVm.mappedHandle);
    assert(FairladyGpuUserClose(userSession) == kIOReturnSuccess && userSession.commandsCreated == userSession.commandsFreed);
    userSession.nextCommand = 0x7ffffffe;
    assert(FairladyGpuUserCall(userSession, FGPU_COMMAND_CREATE, &request, sizeof(request), &extra, sizeof(extra)) == kIOReturnNoResources);
    uint32_t stream[FGPU_IB_WORDS];
    assert(!fgpuIbBuildRange(0, 0, 0, 0, 1024, 1, stream));
    assert(!fgpuIbBuildRange(0, 0, 0, 0, 1023, 2, stream));
    assert(!fgpuIbBuildRange(0, 0, 0, 0, 0, UINT32_MAX, stream));
    for (unsigned parts = 1; parts <= 4; parts++) {
        FgpuPattern pattern = {}; pattern.parts = parts;
        for (unsigned part = 0; part < parts; part++) pattern.colors[part] = 100 + part;
        unsigned covered = 0;
        for (unsigned part = 0; part < parts; part++) {
            assert(fgpuPatternFirst(parts, part) == covered);
            for (unsigned pixel = covered; pixel < covered + fgpuPatternCount(parts, part); pixel++)
                assert(fgpuPatternPixel(&pattern, pixel) == 100 + part);
            covered += fgpuPatternCount(parts, part);
        }
        assert(covered == 1024);
    }
    prepareUserProbe();
    auto *surface = makeHostSurface(0xa5a55a5a);
    auto handle = importTestSurface(userSession, surface);
    FgpuSubmit legacy = {}; legacy.version = FGPU_ABI; legacy.handle = handle.handle;
    legacy.color = 0xff112233; legacy.words = FGPU_IB_WORDS;
    fgpuIbBuild(legacy.color, FGPU_IB_TARGET, FGPU_IB_FENCE, FGPU_IB_STAMP, legacy.commands);
    FgpuFence fence = {};
    assert(FairladyGpuUserCall(userSession, FGPU_SUBMIT, &legacy, sizeof(legacy), &fence, sizeof(fence)) == kIOReturnSuccess);
    assert(bootPort.indirectFetches == 1);
    FgpuWait wait = {handle.handle, 0, fence.fence};
    assert(FairladyGpuUserCall(userSession, FGPU_WAIT, &wait, sizeof(wait), &fence, sizeof(fence)) == kIOReturnSuccess);
    assert(FairladyGpuUserCall(userSession, FGPU_FREE, &handle, sizeof(handle), nullptr, 0) == kIOReturnSuccess);
    CFRelease(surface);
    assert(FairladyGpuUserClose(userSession) == kIOReturnSuccess);
    puts("PASS: immutable command pool capacity, stale-generation/foreign handles, close cleanup, range/three-part boundaries and legacy single-IB regression");
}

static void testBatchFailures()
{
    for (unsigned mode : {201U, 202U, 203U, 204U, 205U, 206U, 301U, 302U, 420U, 423U, 424U, 425U, 426U}) {
        releaseMockQuarantine(); prepareUserProbe();
        auto *surface = makeHostSurface(0xa5a55a5a);
        const auto handle = importTestSurface(userSession, surface);
        auto batch = createTestBatch(userSession, handle.handle, 4);
        const unsigned releases = descriptorReleases;
        if (mode == 301) cacheMode = 3;
        else if (mode == 302) surface->cpu[2000] ^= 1;
        else bootPort.badMode = mode;
        FgpuFence fence = {};
        assert(FairladyGpuUserCall(userSession, FGPU_BATCH, &batch, sizeof(batch), &fence, sizeof(fence)) == kIOReturnError);
        assert(userSession.poisoned && userPoisoned && !bootPort.resets && !userSession.batchIbs);
        const auto *object = gpuVmFind(testVm, handle.handle);
        assert(object && object->references == 1 && object->mapped);
        for (unsigned part = 0; part < 4; part++) assert(gpuUserCommand(userSession, batch.commands[part])->references == 1);
        if (mode != 301 && mode != 302) assert(bootPort.surface[1024]);
        if (mode == 423) assert(userStatus.detail == 222 && userStatus.idleReason == 4 && !userStatus.observedFence);
        assert(!bootPort.activeBatch && !bootPort.activeDrawMemory && !bootPort.activeFill);
        assert(FairladyGpuUserClose(userSession) != kIOReturnSuccess && descriptorReleases == releases);
        CFRelease(surface);
        assert(surface->kernelReferences == 1 && surface->pins == 1);
        cacheMode = 0;
    }
    releaseMockQuarantine(); prepareUserProbe();
    auto *surface = makeHostSurface(0xa5a55a5a);
    const auto handle = importTestSurface(userSession, surface);
    auto batch = createTestBatch(userSession, handle.handle, 2);
    FgpuFence fence = {};
    assert(FairladyGpuUserCall(userSession, FGPU_BATCH, &batch, sizeof(batch), &fence, sizeof(fence)) == kIOReturnSuccess);
    surface->device[100] ^= 1;
    const FgpuWait wait = {handle.handle, 0, fence.fence};
    assert(FairladyGpuUserCall(userSession, FGPU_WAIT, &wait, sizeof(wait), &fence, sizeof(fence)) == kIOReturnError);
    for (unsigned part = 0; part < 2; part++) assert(gpuUserCommand(userSession, batch.commands[part])->references == 1);
    assert(userSession.poisoned && !userSession.waits && surface->pins == 1);
    CFRelease(surface); releaseMockQuarantine();
    puts("PASS: actual multi-IB source rejects missing first contribution, stale fetch, non-return, command/padding/cache/pixel/fence/ACK corruption; unknown DMA retains commands/BO mapping/pin, failed WAIT cannot retire command references");
}
