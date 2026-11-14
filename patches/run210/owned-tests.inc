static void testOwnedResources()
{
    OwnedPort port;
    for (unsigned fault = 1; fault <= 4; fault++) {
        FairladyGpuOwnedBuffer owned = {};
        ownedFault = fault;
        assert(!gpuOwnedCreate(port, owned, 1024 * 1024, 0xabcddcba));
        assert(!owned.descriptor && !owned.prepared && !owned.mapping && !owned.quarantined);
    }
    ownedFault = 0;
    FairladyGpuOwnedBuffer owned = {};
    assert(gpuOwnedCreate(port, owned, FGPU_MAX_PRIVATE_BYTES, 0xabcddcba));
    assert(!gpuOwnedCreate(port, owned, 4096, 0));
    for (unsigned word : {0U, 1023U, 1024U, FGPU_MAX_PRIVATE_BYTES / 4 - 1U}) assert(owned.host[word] == 0xabcddcba);
    ownedFault = 6;
    assert(!gpuOwnedMap(port, owned, true) && !owned.mapping && !owned.userAddress);
    ownedFault = 0;
    assert(gpuOwnedMap(port, owned, true) && owned.userAddress == uintptr_t(owned.host));
    assert(!gpuOwnedMap(port, owned, true));
    ownedFault = 5;
    assert(!gpuOwnedRelease(port, owned) && owned.quarantined && owned.descriptor && owned.prepared && !owned.mapping);
    assert(!gpuOwnedMap(port, owned, true) && !gpuOwnedRelease(port, owned));
    owned.quarantined = false; ownedFault = 0;
    assert(gpuOwnedRelease(port, owned));
    releaseMockQuarantine(); prepareUserProbe();
    const FgpuLayout layout = {1024, 256, 4096, FGPU_BGRA8888, 0, 1052672};
    const auto resource = createResource(userSession, FGPU_RESOURCE_BO, layout);
    FgpuCpuMapping mapping = {};
    FairladyGpuUserSession foreign = {};
    assert(FairladyGpuUserCall(foreign, FGPU_CPU_MAP, &resource, sizeof(resource), &mapping, sizeof(mapping)) == kIOReturnNotFound);
    assert(!FairladyGpuUserCall(userSession, FGPU_CPU_MAP, &resource, sizeof(resource), &mapping, sizeof(mapping)));
    assert(mapping.address && mapping.bytes == layout.bytes);
    assert(FairladyGpuUserCall(userSession, FGPU_CPU_MAP, &resource, sizeof(resource), &mapping, sizeof(mapping)) == kIOReturnBadArgument);
    assert(FairladyGpuUserCall(userSession, FGPU_RESOURCE_FREE, &resource, sizeof(resource), nullptr, 0) == kIOReturnBusy);
    const FgpuHandle invalid = {resource.handle, 1};
    assert(FairladyGpuUserCall(userSession, FGPU_CPU_UNMAP, &invalid, sizeof(invalid), nullptr, 0) == kIOReturnBadArgument);
    assert(!FairladyGpuUserCall(userSession, FGPU_CPU_UNMAP, &resource, sizeof(resource), nullptr, 0));
    assert(FairladyGpuUserCall(userSession, FGPU_CPU_UNMAP, &resource, sizeof(resource), nullptr, 0) == kIOReturnBadArgument);
    assert(!FairladyGpuUserCall(userSession, FGPU_RESOURCE_FREE, &resource, sizeof(resource), nullptr, 0));
    assert(FairladyGpuUserCall(userSession, FGPU_CPU_MAP, &resource, sizeof(resource), &mapping, sizeof(mapping)) == kIOReturnNotFound);
    const auto abandoned = createResource(userSession, FGPU_RESOURCE_BO, layout);
    assert(!FairladyGpuUserCall(userSession, FGPU_CPU_MAP, &abandoned, sizeof(abandoned), &mapping, sizeof(mapping)));
    assert(!FairladyGpuUserClose(userSession));
    assert(!testVm.allocated && gpuVmAudit(testVm));
    for (const auto &buffer : ownedBuffers) assert(!buffer.descriptor && !buffer.mapping && !buffer.prepared);
    assert(ownedCreates == ownedReleases && ownedMaps == ownedUnmaps);
    puts("PASS: actual owned-BO lifecycle: 4MiB boundary, create/prepare/PA/attribute/map failures, failed complete quarantine, map/free exclusion, foreign/stale/reserved/duplicate map rejection and close unmap/unpin/free");
}

static void testLinearResourceReads()
{
    releaseMockQuarantine(); prepareUserProbe();
    const FgpuLayout layout = {1024, 1024, 4096, FGPU_BGRA8888, 0, FGPU_MAX_RESOURCE_BYTES};
    auto *surface = makeResourceSurface(layout, 0xa5c0beef);
    const auto resource = createResource(userSession, FGPU_RESOURCE_SURFACE, layout, surface);
    FgpuCpuMapping mapping = {};
    assert(FairladyGpuUserCall(userSession, FGPU_CPU_MAP, &resource, sizeof(resource), &mapping, sizeof(mapping)) == kIOReturnNotPermitted);
    const auto program = createResourceProgram(userSession, resource.handle, layout);
    const FgpuRender request = {resource.handle, program.handle, 0};
    FgpuFence fence = {};
    assert(!FairladyGpuUserCall(userSession, FGPU_RENDER, &request, sizeof(request), &fence, sizeof(fence)));
    const FgpuWait wait = {resource.handle, 0, fence.fence};
    assert(!FairladyGpuUserCall(userSession, FGPU_RESOURCE_WAIT, &wait, sizeof(wait), &fence, sizeof(fence)));
    const unsigned before = cacheOperations;
    FgpuPixels pixels;
    const auto frame = resourceTestFrame(layout);
    for (uint32_t offset = 0; offset < layout.bytes / 4; offset += 1024) {
        const FgpuResourceRead read = {resource.handle, offset, 1024, 0};
        assert(!FairladyGpuUserCall(userSession, FGPU_RESOURCE_READ, &read, sizeof(read), &pixels, sizeof(pixels)));
        for (unsigned word = 0; word < 1024; word++)
            assert(pixels.pixels[word] == fgpuFrameWord(&layout, &frame, 0xa5c0beef, offset + word));
    }
    assert(cacheOperations - before <= FGPU_MAX_RESOURCE_PAGES * 64 * 2);
    surface->device[layout.bytes / 4 - 1] ^= 1;
    const FgpuResourceRead damaged = {resource.handle, uint32_t(layout.bytes / 4 - 1024), 1024, 0};
    assert(FairladyGpuUserCall(userSession, FGPU_RESOURCE_READ, &damaged, sizeof(damaged), &pixels, sizeof(pixels)) == kIOReturnError);
    assert(userSession.poisoned && userPoisoned && surface->pins);
    CFRelease(surface); releaseMockQuarantine();
    puts("PASS: actual complete 1025-page IPC readback uses linear cache work, per-chunk validation still detects late guard damage; imported Surface CPU remap denied");
}

