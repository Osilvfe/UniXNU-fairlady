static FgpuLayout resourceTestLayout(unsigned kind)
{
    return kind == FGPU_RESOURCE_BO ? FgpuLayout{127, 65, 576, FGPU_BGRA8888, 192, 45056} :
        FgpuLayout{256, 256, 1152, FGPU_BGRA8888, 0, 299008};
}

static FgpuFrame resourceTestFrame(const FgpuLayout &layout, unsigned rotate = 0)
{
    const uint32_t palette[] = {0xff13579b, 0xffabcdef, 0xff674521, 0xff112233};
    FgpuFrame frame = {}; frame.count = 4;
    for (unsigned index = 0; index < 4; index++) {
        auto &rect = frame.rects[index];
        rect.x = index & 1 ? layout.width / 2 : 0;
        rect.y = index & 2 ? layout.height / 2 : 0;
        rect.width = index & 1 ? layout.width - rect.x : layout.width / 2;
        rect.height = index & 2 ? layout.height - rect.y : layout.height / 2;
        rect.color = palette[(index + rotate) & 3];
    }
    return frame;
}

static HostSurface *makeResourceSurface(const FgpuLayout &layout, uint32_t color)
{
    HostDictionary properties = {{1}, {{kIOSurfaceWidth, layout.width}, {kIOSurfaceHeight, layout.height},
        {kIOSurfaceBytesPerRow, layout.rowBytes}, {kIOSurfaceBytesPerElement, 4}, {kIOSurfacePixelFormat, FGPU_BGRA8888},
        {kIOSurfaceAllocSize, int64_t(layout.bytes)}, {kIOSurfaceCacheMode, 0}}};
    auto *surface = static_cast<HostSurface *>(IOSurfaceCreate(&properties));
    for (uint64_t word = 0; word < layout.bytes / 4; word++) surface->cpu[word] = color;
    return surface;
}

static FgpuHandle createResource(FairladyGpuUserSession &session, unsigned kind,
    const FgpuLayout &layout, HostSurface *surface = nullptr)
{
    const FgpuResourceCreate request = {FGPU_ABI, kind, 0xa5c0beef, 0,
        surface ? uintptr_t(surface->cpu) : 0, layout};
    FgpuHandle handle = {};
    assert(!FairladyGpuUserCall(session, FGPU_RESOURCE_CREATE, &request, sizeof(request), &handle, sizeof(handle)));
    return handle;
}

static FgpuHandle createResourceProgram(FairladyGpuUserSession &session, uint32_t handle,
    const FgpuLayout &layout, unsigned rotate = 0)
{
    FgpuProgramCreate request = {FGPU_ABI, handle, resourceTestFrame(layout, rotate)};
    FgpuHandle program = {};
    assert(!FairladyGpuUserCall(session, FGPU_PROGRAM_CREATE, &request, sizeof(request), &program, sizeof(program)));
    memset(&request, 0xa5, sizeof(request));
    return program;
}

static void testResourceLayouts()
{
    const auto layout = resourceTestLayout(FGPU_RESOURCE_BO);
    assert(fgpuLayoutValid(&layout, FGPU_RESOURCE_BO));
    for (unsigned mode = 0; mode < 16; mode++) {
        auto invalid = layout;
        if (mode == 0) invalid.width = 0;
        if (mode == 1) invalid.height = 0;
        if (mode == 2) invalid.width = FGPU_MAX_WIDTH + 1;
        if (mode == 3) invalid.height = FGPU_MAX_HEIGHT + 1;
        if (mode == 4) invalid.rowBytes = FGPU_MAX_ROW_BYTES + 1;
        if (mode == 5) invalid.rowBytes = 508;
        if (mode == 6) invalid.rowBytes = 512 - 64;
        if (mode == 7) invalid.pixelFormat++;
        if (mode == 8) invalid.offset = UINT64_MAX;
        if (mode == 9) invalid.offset = 4096 + 64;
        if (mode == 10) invalid.bytes = UINT64_MAX;
        if (mode == 11) invalid.bytes--;
        if (mode == 12) invalid.bytes = 4096;
        if (mode == 13) invalid.bytes = FGPU_MAX_PRIVATE_BYTES + 4096;
        if (mode == 14) invalid.rowBytes = 0;
        if (mode == 15) invalid.offset = 1;
        assert(!fgpuLayoutValid(&invalid, FGPU_RESOURCE_BO));
    }
    const FgpuLayout maximum = {1024, 1024, 4096, FGPU_BGRA8888, 0, FGPU_MAX_RESOURCE_BYTES};
    assert(fgpuLayoutValid(&maximum, FGPU_RESOURCE_SURFACE) && fgpuLayoutValid(&maximum, FGPU_RESOURCE_BO));
    auto frame = resourceTestFrame(layout);
    assert(fgpuFrameValid(&layout, &frame));
    for (unsigned mode = 0; mode < 8; mode++) {
        auto invalid = frame;
        if (mode == 0) invalid.count = 0;
        if (mode == 1) invalid.count = 5;
        if (mode == 2) invalid.rects[0].width++;
        if (mode == 3) invalid.rects[0].width--;
        if (mode == 4) invalid.rects[3].x = UINT32_MAX;
        if (mode == 5) invalid.rects[3].height = UINT32_MAX;
        if (mode == 6) invalid.reserved[2] = 1;
        if (mode == 7) invalid.rects[2].reserved[1] = 1;
        assert(!fgpuFrameValid(&layout, &invalid));
    }
    releaseMockQuarantine(); prepareUserProbe();
    const auto resource = createResource(userSession, FGPU_RESOURCE_BO, layout);
    const auto program = createResourceProgram(userSession, resource.handle, layout);
    FairladyGpuUserSession foreign = {};
    FgpuResourceInfo info = {};
    assert(FairladyGpuUserCall(foreign, FGPU_RESOURCE_INFO, &resource, sizeof(resource), &info, sizeof(info)) == kIOReturnNotFound);
    assert(FairladyGpuUserCall(userSession, FGPU_RESOURCE_FREE, &resource, sizeof(resource), nullptr, 0) == kIOReturnBusy);
    const FgpuRender submitted = {resource.handle, program.handle, 0};
    FgpuFence fence = {};
    uint32_t commands[1024]; memcpy(commands, bootPort.commandWords, sizeof(commands));
    assert(!FairladyGpuUserCall(userSession, FGPU_RENDER, &submitted, sizeof(submitted), &fence, sizeof(fence)));
    assert(!memcmp(commands, bootPort.commandWords, sizeof(commands)));
    FgpuPixels pixels;
    const FgpuResourceRead read = {resource.handle, 0, 1, 0};
    assert(FairladyGpuUserCall(userSession, FGPU_RESOURCE_READ, &read, sizeof(read), &pixels, sizeof(pixels)) == kIOReturnNotReady);
    assert(FairladyGpuUserCall(userSession, FGPU_PROGRAM_FREE, &program, sizeof(program), nullptr, 0) == kIOReturnBusy);
    const FgpuWait wait = {resource.handle, 0, fence.fence};
    assert(!FairladyGpuUserCall(userSession, FGPU_RESOURCE_WAIT, &wait, sizeof(wait), &fence, sizeof(fence)));
    assert(!FairladyGpuUserCall(userSession, FGPU_RESOURCE_WAIT, &wait, sizeof(wait), &fence, sizeof(fence)));
    assert(userSession.resources.waited == 1);
    assert(!FairladyGpuUserCall(userSession, FGPU_RESOURCE_READ, &read, sizeof(read), &pixels, sizeof(pixels)));
    assert(pixels.pixels[0] == 0xa5c0beef);
    for (unsigned word = 1; word < FGPU_PIXELS; word++) assert(!pixels.pixels[word]);
    const FgpuResourceRead outOfBounds = {resource.handle, uint32_t(layout.bytes / 4), 1, 0};
    assert(FairladyGpuUserCall(userSession, FGPU_RESOURCE_READ, &outOfBounds, sizeof(outOfBounds), &pixels, sizeof(pixels)) == kIOReturnBadArgument);
    assert(!FairladyGpuUserCall(userSession, FGPU_PROGRAM_FREE, &program, sizeof(program), nullptr, 0));
    assert(FairladyGpuUserCall(userSession, FGPU_PROGRAM_FREE, &program, sizeof(program), nullptr, 0) == kIOReturnNotFound);
    assert(!FairladyGpuUserCall(userSession, FGPU_RESOURCE_FREE, &resource, sizeof(resource), nullptr, 0));
    assert(!FairladyGpuUserClose(userSession));
    puts("PASS: actual typed layout/program/resource API: width/height/pitch/offset/size/format overflow, overlap/gap, foreign/stale handles, source overwrite, immutable GPU storage, pre-WAIT exclusion, duplicate WAIT and zero-filled short read");
}

static void testResourceFailures()
{
    for (unsigned mode : {201U, 203U, 204U, 206U, 501U, 502U, 505U, 506U, 509U}) {
        releaseMockQuarantine(); prepareUserProbe();
        const auto layout = resourceTestLayout(FGPU_RESOURCE_SURFACE);
        auto *surface = makeResourceSurface(layout, 0xa5c0beef);
        const auto resource = createResource(userSession, FGPU_RESOURCE_SURFACE, layout, surface);
        const auto program = createResourceProgram(userSession, resource.handle, layout);
        bootPort.badMode = mode;
        const FgpuRender request = {resource.handle, program.handle, 0};
        FgpuFence fence = {};
        assert(FairladyGpuUserCall(userSession, FGPU_RENDER, &request, sizeof(request), &fence, sizeof(fence)) == kIOReturnError);
        assert(userPoisoned && userSession.poisoned && !userSession.resources.submitted && !bootPort.resets);
        const auto *object = gpuVmFind(testVm, resource.handle);
        const auto *retained = gpuProgramFind(userSession.resources, program.handle);
        assert(object && object->mapped && object->references == 1 && retained && retained->references == 1);
        for (unsigned index = 0; index < 4; index++)
            assert(gpuCommandStorage(bootPort.commandPool, retained->storages[index])->references == 1);
        assert(surface->pins == 1 && surface->kernelReferences == 1 && !bootPort.activeRender && !bootPort.activeDrawMemory);
        assert(FairladyGpuUserClose(userSession) != kIOReturnSuccess);
        CFRelease(surface);
    }
    releaseMockQuarantine(); prepareUserProbe();
    auto layout = resourceTestLayout(FGPU_RESOURCE_SURFACE);
    auto *surface = makeResourceSurface(layout, 0xa5c0beef);
    for (unsigned page : {0U, 3U, 4U, 72U}) {
        shortSegment = page;
        const FgpuResourceCreate request = {FGPU_ABI, FGPU_RESOURCE_SURFACE, 0xa5c0beef, 0, uintptr_t(surface->cpu), layout};
        FgpuHandle resource = {};
        assert(FairladyGpuUserCall(userSession, FGPU_RESOURCE_CREATE, &request, sizeof(request), &resource, sizeof(resource)) == kIOReturnUnsupported);
        assert(!surface->pins && !surface->kernelReferences && !testVm.allocated && !userPoisoned);
    }
    shortSegment = UINT32_MAX;
    layout = {1024, 1024, 4096, FGPU_BGRA8888, 0, FGPU_MAX_RESOURCE_BYTES};
    CFRelease(surface);
    surface = makeResourceSurface(layout, 0xa5c0beef);
    const auto resource = createResource(userSession, FGPU_RESOURCE_SURFACE, layout, surface);
    const auto program = createResourceProgram(userSession, resource.handle, layout);
    const FgpuRender request = {resource.handle, program.handle, 0};
    FgpuFence fence = {};
    assert(!FairladyGpuUserCall(userSession, FGPU_RENDER, &request, sizeof(request), &fence, sizeof(fence)));
    assert(testVm.live.tables.leaf_pages == FGPU_MAX_RESOURCE_PAGES + 1);
    surface->device[layout.bytes / 4 - 1] ^= 1;
    const FgpuWait wait = {resource.handle, 0, fence.fence};
    assert(FairladyGpuUserCall(userSession, FGPU_RESOURCE_WAIT, &wait, sizeof(wait), &fence, sizeof(fence)) == kIOReturnError);
    assert(userPoisoned && userSession.poisoned && userStatus.detail == 246);
    assert(gpuProgramFind(userSession.resources, program.handle)->references == 1 && surface->pins == 1);
    CFRelease(surface); releaseMockQuarantine();
    puts("PASS: actual 73-page and 1025-page noncontiguous imports, first/middle/last pin failures, two-context map audit, missing quadrant despite parent fence, cache/pixel/guard/fence/ACK/nonreturn faults and corrupted WAIT retain BO/program/pin without reset");
}

