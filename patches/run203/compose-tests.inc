struct CompositionFixture {
    FgpuHandle resources[3];
    HostSurface *surfaces[2];
    FgpuLayout layouts[3];
};

static CompositionFixture makeCompositionFixture()
{
    releaseMockQuarantine(); prepareUserProbe();
    CompositionFixture fixture = {};
    fixture.layouts[0] = {512, 384, 2048, FGPU_BGRA8888, 0, 790528};
    fixture.layouts[1] = {320, 256, 1344, FGPU_BGRA8888, 256, 352256};
    fixture.layouts[2] = {512, 384, 2112, FGPU_BGRA8888, 256, 819200};
    for (unsigned index = 0; index < 3; index++) {
        const auto &layout = fixture.layouts[index];
        if (index < 2) fixture.surfaces[index] = makeResourceSurface(layout, 0xa5c0beef);
        fixture.resources[index] = createResource(userSession, index < 2 ? FGPU_RESOURCE_SURFACE : FGPU_RESOURCE_BO,
            layout, index < 2 ? fixture.surfaces[index] : nullptr);
        if (index < 2) {
            auto *surface = fixture.surfaces[index];
            for (unsigned vertical = 0; vertical < layout.height; vertical++)
                for (unsigned horizontal = 0; horizontal < layout.width; horizontal++)
                    surface->cpu[layout.offset / 4 + vertical * (layout.rowBytes / 4) + horizontal] =
                        fgpuProbeSourcePixel(index, horizontal, vertical);
            const auto handle = fixture.resources[index];
            assert(!FairladyGpuUserCall(userSession, FGPU_SOURCE_COMMIT, &handle, sizeof(handle), nullptr, 0));
            assert(FairladyGpuUserCall(userSession, FGPU_SOURCE_COMMIT, &handle, sizeof(handle), nullptr, 0) == kIOReturnBadArgument);
        }
    }
    return fixture;
}

static FgpuCompose makeCompositionRequest(const CompositionFixture &fixture, unsigned count = 4, uint64_t prior = 0)
{
    FgpuCompose scene = {};
    scene.version = FGPU_ABI; scene.handle = fixture.resources[2].handle; scene.count = count; scene.priorFence = prior;
    for (unsigned index = 0; index < count; index++)
        scene.layers[index] = fgpuProbeLayer(index, fixture.resources[index ? 1 : 0].handle);
    return scene;
}

static void testCompositionApi()
{
    const auto fixture = makeCompositionFixture();
    const auto request = makeCompositionRequest(fixture, 2);
    const unsigned doorbells = bootPort.doorbells;
    FgpuFence fence = {};
    FairladyGpuUserSession foreign = {};
    assert(FairladyGpuUserCall(foreign, FGPU_COMPOSE, &request, sizeof(request), &fence, sizeof(fence)) == kIOReturnNotFound);
    for (unsigned mode = 0; mode < 16; mode++) {
        auto invalid = request;
        if (mode == 0) invalid.version++;
        if (mode == 1) invalid.reserved = 1;
        if (mode == 2) invalid.count = 0;
        if (mode == 3) invalid.count = 5;
        if (mode == 4) invalid.priorFence = 1;
        if (mode == 5) invalid.layers[0].mode = FGPU_LAYER_OVER;
        if (mode == 6) invalid.layers[0].x = 1;
        if (mode == 7) invalid.layers[0].width--;
        if (mode == 8) invalid.layers[0].source = 0;
        if (mode == 9) invalid.layers[1].source = invalid.handle;
        if (mode == 10) invalid.layers[1].source = 0x12345678;
        if (mode == 11) invalid.layers[1].sourceX = UINT32_MAX;
        if (mode == 12) invalid.layers[1].x = UINT32_MAX;
        if (mode == 13) invalid.layers[1].height = 0;
        if (mode == 14) invalid.layers[2].source = invalid.layers[0].source;
        if (mode == 15) invalid.layers[1].mode = 2;
        const IOReturn expected = mode >= 8 && mode <= 10 ? kIOReturnNotFound : kIOReturnBadArgument;
        assert(FairladyGpuUserCall(userSession, FGPU_COMPOSE, &invalid, sizeof(invalid), &fence, sizeof(fence)) == expected);
        assert(bootPort.doorbells == doorbells && !userSession.poisoned);
    }
    const FgpuLayout unsealedLayout = {64, 64, 256, FGPU_BGRA8888, 0, 20480};
    auto *unsealedSurface = makeResourceSurface(unsealedLayout, 0xa5c0beef);
    const auto unsealed = createResource(userSession, FGPU_RESOURCE_SURFACE, unsealedLayout, unsealedSurface);
    auto unsealedScene = request; unsealedScene.layers[1] = {unsealed.handle, 0, 0, 0, 0, 64, 64, FGPU_LAYER_OVER};
    assert(FairladyGpuUserCall(userSession, FGPU_COMPOSE, &unsealedScene, sizeof(unsealedScene), &fence, sizeof(fence)) == kIOReturnNotFound);
    assert(FairladyGpuUserCall(userSession, FGPU_SOURCE_COMMIT, &unsealed, sizeof(unsealed), nullptr, 0) == kIOReturnBadArgument);
    assert(!FairladyGpuUserCall(userSession, FGPU_RESOURCE_FREE, &unsealed, sizeof(unsealed), nullptr, 0));
    CFRelease(unsealedSurface);
    FgpuProgramCreate forbidden = {FGPU_ABI, fixture.resources[0].handle, resourceTestFrame(fixture.layouts[0])};
    FgpuHandle program = {};
    assert(FairladyGpuUserCall(userSession, FGPU_PROGRAM_CREATE, &forbidden, sizeof(forbidden), &program, sizeof(program)) == kIOReturnNotPermitted);
    auto scene = makeCompositionRequest(fixture);
    assert(!FairladyGpuUserCall(userSession, FGPU_COMPOSE, &scene, sizeof(scene), &fence, sizeof(fence)));
    memset(&scene, 0xa5, sizeof(scene));
    for (const auto &handle : fixture.resources) assert(gpuVmFind(testVm, handle.handle)->references == 1);
    assert(bootPort.composeFetches == 4 && bootPort.composeBatches == 1 && gpuCommandPoolValid(bootPort.commandPool));
    assert(FairladyGpuUserCall(userSession, FGPU_RESOURCE_FREE, &fixture.resources[0], sizeof(FgpuHandle), nullptr, 0) == kIOReturnBusy);
    assert(FairladyGpuUserCall(userSession, FGPU_RESOURCE_FREE, &fixture.resources[2], sizeof(FgpuHandle), nullptr, 0) == kIOReturnNotReady);
    const FgpuWait wait = {fixture.resources[2].handle, 0, fence.fence};
    assert(!FairladyGpuUserCall(userSession, FGPU_RESOURCE_WAIT, &wait, sizeof(wait), &fence, sizeof(fence)));
    assert(!FairladyGpuUserCall(userSession, FGPU_RESOURCE_WAIT, &wait, sizeof(wait), &fence, sizeof(fence)));
    assert(userSession.resources.composeWaits == 1 && bootPort.commandPool.freed == 4);
    for (const auto &handle : fixture.resources) assert(!gpuVmFind(testVm, handle.handle)->references);
    assert(FairladyGpuUserCall(userSession, FGPU_RESOURCE_FREE, &fixture.resources[0], sizeof(FgpuHandle), nullptr, 0) == kIOReturnBusy);
    FgpuPixels pixels;
    const FgpuResourceRead read = {fixture.resources[2].handle, uint32_t(fixture.layouts[2].offset / 4), 1024, 0};
    assert(!FairladyGpuUserCall(userSession, FGPU_RESOURCE_READ, &read, sizeof(read), &pixels, sizeof(pixels)));
    const auto copyOnly = makeCompositionRequest(fixture, 1, fence.fence);
    assert(!FairladyGpuUserCall(userSession, FGPU_COMPOSE, &copyOnly, sizeof(copyOnly), &fence, sizeof(fence)));
    const FgpuWait secondWait = {fixture.resources[2].handle, 0, fence.fence};
    assert(!FairladyGpuUserCall(userSession, FGPU_RESOURCE_WAIT, &secondWait, sizeof(secondWait), &fence, sizeof(fence)));
    assert(!FairladyGpuUserClose(userSession) && !testVm.allocated && gpuVmAudit(testVm));
    for (auto *surface : fixture.surfaces) { assert(!surface->pins && !surface->kernelReferences); CFRelease(surface); }
    puts("PASS: real composition ABI: malformed/cropped/overflow/alias/foreign/unsealed requests rejected before GPU; copy then 1/2/3 premultiplied-alpha layers, source dedup, upload overwrite, WAIT retention/idempotence, output lifetime and close order");
}

static void testCompositionFailures()
{
    for (unsigned mode : {201U, 203U, 204U, 206U, 601U, 602U, 605U, 606U, 609U}) {
        const auto fixture = makeCompositionFixture();
        const auto scene = makeCompositionRequest(fixture);
        bootPort.badMode = mode;
        FgpuFence fence = {};
        const IOReturn status = FairladyGpuUserCall(userSession, FGPU_COMPOSE, &scene, sizeof(scene), &fence, sizeof(fence));
        if (status != kIOReturnError) fprintf(stderr, "composition fault %u status %x\\n", mode, unsigned(status));
        assert(status == kIOReturnError);
        assert(userSession.poisoned && userPoisoned && !bootPort.resets);
        for (const auto &handle : fixture.resources) {
            const auto *object = gpuVmFind(testVm, handle.handle);
            assert(object && object->mapped && object->references == 1);
        }
        for (const auto &slot : bootPort.commandPool.slots) if (slot.id) assert(slot.references == 1);
        for (auto *surface : fixture.surfaces) assert(surface->pins == 1 && surface->kernelReferences == 1);
        assert(FairladyGpuUserClose(userSession) != kIOReturnSuccess);
        for (auto *surface : fixture.surfaces) CFRelease(surface);
    }
    for (unsigned mode = 0; mode < 4; mode++) {
        const auto fixture = makeCompositionFixture();
        const auto scene = makeCompositionRequest(fixture);
        FgpuFence fence = {};
        assert(!FairladyGpuUserCall(userSession, FGPU_COMPOSE, &scene, sizeof(scene), &fence, sizeof(fence)));
        if (mode == 0) fixture.surfaces[1]->device[fixture.layouts[1].offset / 4] ^= 0x100;
        if (mode == 1) fixture.surfaces[0]->device[fixture.layouts[0].bytes / 4 - 1] ^= 1;
        if (mode == 2) {
            const auto *object = gpuVmFind(testVm, fixture.resources[2].handle);
            ownedBuffers[object - testVm.objects].host[fixture.layouts[2].offset / 4] ^= 0x8000;
        }
        if (mode == 3) {
            const auto *object = gpuVmFind(testVm, fixture.resources[2].handle);
            testVm.host[object->first * 1024 + 2048] ^= 1;
        }
        const FgpuWait wait = {fixture.resources[2].handle, 0, fence.fence};
        assert(FairladyGpuUserCall(userSession, FGPU_RESOURCE_WAIT, &wait, sizeof(wait), &fence, sizeof(fence)) == kIOReturnError);
        assert(userSession.poisoned && !bootPort.commandPool.freed);
        for (const auto &handle : fixture.resources) assert(gpuVmFind(testVm, handle.handle)->references == 1);
        for (auto *surface : fixture.surfaces) CFRelease(surface);
    }
    releaseMockQuarantine();
    puts("PASS: composition missing layer/fetch/fence/ACK/non-return, output/guard/command corruption and changed source content/guard preserve all DMA resources, pins and commands without reset");
}

