static void testScanoutCopy()
{
    FairladyGpuScanoutPlan plan = {};
    assert(gpuScanoutPlan(1216, 2640, 4928, 13012992, 4864, 12840960, &plan));
    assert(plan.bands == 11);
    uint32_t rows = 0;
    for (unsigned index = 0; index < plan.bands; index++) {
        FairladyGpuScanoutBand band = {};
        assert(gpuScanoutBand(plan, index, &band) && band.firstRow == rows);
        rows += band.rows;
        assert(band.sourcePages + 1 <= FGPU_MAX_RESOURCE_PAGES && band.destinationPages + 1 <= FGPU_MAX_RESOURCE_PAGES);
    }
    assert(rows == 2640 && !gpuScanoutPlan(1216, 2640, UINT64_MAX, 13012992, 4864, 12840960, &plan));
    assert(!gpuScanoutPlan(1216, 2640, 4865, 13012992, 4864, 12840960, &plan));
    assert(!gpuScanoutPlan(1216, 2640, 4864, 4096, 4864, 12840960, &plan));
    assert(gpuScanoutBudget(4000, 65500, 100, 11));
    assert(gpuScanoutBudget(4095, 65500, 100, 11));
    assert(gpuScanoutBudget(4000, 65530, 100, 11));
    assert(!gpuScanoutBudget(4000, UINT32_MAX - 10, 100, 11));
    assert(!gpuScanoutBudget(4000, 65000, UINT32_MAX - 10, 11));
    for (unsigned mode : {0U, 1U, 206U, 609U}) {
        releaseMockQuarantine(); prepareUserProbe();
        userStatus.finished = 1;
        FairladyGpuBuffer arena = {};
        assert(FairladyGpuCommandArena(&arena) && gpuCommandPoolInitialize(bootPort, bootPort.commandPool, arena, gpuVmAddress));
        assert(FairladyGpuScanoutReady());
        const FgpuLayout sourceLayout = {127, 65, 576, FGPU_BGRA8888, 192, 45056};
        const FgpuLayout destinationLayout = {127, 65, 640, FGPU_BGRA8888, 64, 49152};
        auto *source = makeResourceSurface(sourceLayout, 0xa5c0beef);
        auto *destination = makeResourceSurface(destinationLayout, 0xdeadbeef);
        for (unsigned row = 0; row < sourceLayout.height; row++)
            for (unsigned column = 0; column < sourceLayout.width; column++)
                source->cpu[(sourceLayout.offset + row * sourceLayout.rowBytes) / 4 + column] = 0x20100000U | (row << 8) | column;
        ImportCachePort cache;
        volatile uint32_t *aliases[FGPU_MAX_RESOURCE_PAGES] = {};
        const unsigned sourcePages = unsigned(sourceLayout.bytes / 4096) - 1;
        const unsigned destinationPages = unsigned(destinationLayout.bytes / 4096) - 1;
        assert(gpuSurfaceCache(cache, source->physical, aliases, sourcePages));
        assert(gpuSurfaceCache(cache, destination->physical, aliases, destinationPages));
        assert(!FairladyGpuScanoutBegin(1));
        assert(!FairladyGpuUserOpened());
        uint32_t input = 0, output = 0;
        assert(!FairladyGpuScanoutBind(sourceLayout, source->physical, sourcePages, &input, true));
        assert(!FairladyGpuScanoutBind(destinationLayout, destination->physical, destinationPages, &output));
        assert(!FairladyGpuScanoutEmpty() && gpuVmAudit(testVm));
        assert(!FairladyGpuBoImported(input) && !FairladyGpuBoImported(output));
        assert((*gpuVmLeaf(testVm, gpuVmFind(testVm, input)->address) & 0x80U) != 0);
        assert((*gpuVmLeaf(testVm, gpuVmFind(testVm, output)->address) & 0x80U) == 0);
        assert(gpuVmFind(testVm, input)->external[sourcePages] == testVm.physical);
        const uint64_t sharedPages[2] = {source->physical[0], source->physical[0]};
        const FgpuLayout sharedLayout = {64, 32, 256, FGPU_BGRA8888, 0, 12288};
        uint32_t shared = 0;
        assert(FairladyGpuScanoutBind(sharedLayout, sharedPages, 2, &shared) == kIOReturnBadArgument && !shared);
        assert(!FairladyGpuScanoutBind(sharedLayout, sharedPages, 2, &shared, true));
        assert(gpuVmAudit(testVm) && (*gpuVmLeaf(testVm, gpuVmFind(testVm, shared)->address) & 0x80U));
        assert(!FairladyGpuBoMap(shared, false) && FairladyGpuBoFree(shared));
        bootPort.badMode = mode >= 206 ? mode : 0;
        mockScanoutAllowed = mode != 1;
        bool safe = false;
        const IOReturn result = FairladyGpuScanoutCopy(output, input, destinationLayout, sourceLayout, &safe);
        if (mode >= 206) {
            assert(result && !safe && testVm.allocated && gpuVmFind(testVm, input)->mapped && gpuVmFind(testVm, output)->mapped);
            FairladyGpuScanoutEnd(false);
            assert(userPoisoned && !bootPort.resets);
        } else {
            assert(safe && (mode ? result != 0 : result == 0));
            if (!mode) {
                for (unsigned row = 0; row < sourceLayout.height; row++)
                    for (unsigned column = 0; column < sourceLayout.width; column++)
                        assert(destination->device[(destinationLayout.offset + row * destinationLayout.rowBytes) / 4 + column] ==
                            source->cpu[(sourceLayout.offset + row * sourceLayout.rowBytes) / 4 + column]);
                assert(destination->device[0] == 0xdeadbeef && source->device[0] == 0xa5c0beef);
                assert(FairladyGpuScanoutLedger(input, 0));
            }
            assert(!FairladyGpuBoMap(output, false) && FairladyGpuBoFree(output));
            assert(!FairladyGpuBoMap(input, false) && FairladyGpuBoFree(input));
            FairladyGpuScanoutEnd(true);
            assert(!testVm.allocated && !bootPort.submitBusy && !scanoutClaimed && !userPoisoned);
        }
        CFRelease(source); CFRelease(destination);
    }
    releaseMockQuarantine();
    puts("PASS: production system-frame band planning, sequence/stamp preflight, distinct noncontiguous source/GOP mappings, actual 53-word PM4 texture copy, private guard/fence, source lifetime, panic refusal and missing-fence/idle-failure DMA retention");
}

