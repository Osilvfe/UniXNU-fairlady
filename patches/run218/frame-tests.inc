static void testFrameScanout()
{
    for (unsigned mode : {0U, 1U, 203U, 206U, 706U, 709U}) {
        releaseMockQuarantine(); prepareUserProbe();
        userStatus.finished = 1;
        FairladyGpuBuffer arena = {};
        assert(FairladyGpuCommandArena(&arena) && gpuCommandPoolInitialize(bootPort, bootPort.commandPool, arena, gpuVmAddress));
        FairladyGpuScanoutPlan plan = {};
        const unsigned width = 127, height = 600, sourceStride = 576, destinationStride = 640;
        const uint64_t sourceBytes = (uint64_t(sourceStride) * height + 4095) & ~UINT64_C(4095);
        const uint64_t destinationBytes = (uint64_t(destinationStride) * height + 4095) & ~UINT64_C(4095);
        const FgpuLayout sourceLayout = {width, height, sourceStride, FGPU_BGRA8888, 0, sourceBytes + 4096};
        const FgpuLayout destinationLayout = {width, height, destinationStride, FGPU_BGRA8888, 0, destinationBytes + 4096};
        assert(gpuScanoutPlan(width, height, sourceStride, sourceBytes, destinationStride, destinationBytes, &plan));
        auto *source = makeResourceSurface(sourceLayout, 0xa5c0beef);
        auto *destination = makeResourceSurface(destinationLayout, 0xdeadbeef);
        destination->contiguous = true;
        for (unsigned index = 0; index < destination->allocationBytes / 4096; index++)
            destination->physical[index] = destination->physical[0] + uint64_t(index) * 4096;
        for (unsigned row = 0; row < height; row++)
            for (unsigned column = 0; column < width; column++)
                source->cpu[(uint64_t(row) * sourceStride) / 4 + column] = 0x20100000U | (row << 8) | column;
        ImportCachePort cache;
        volatile uint32_t *aliases[FGPU_MAX_RESOURCE_PAGES] = {};
        assert(gpuSurfaceCache(cache, source->physical, aliases, unsigned(sourceBytes / 4096)));
        assert(gpuSurfaceCache(cache, destination->physical, aliases, unsigned(destinationBytes / 4096)));
        assert(FairladyGpuScanoutReady() && !FairladyGpuScanoutBegin(1));
        uint32_t input = 0, output = 0;
        assert(!FairladyGpuScanoutBindFrame(sourceBytes, source->physical, unsigned(sourceBytes / 4096), &input, true));
        assert(!FairladyGpuScanoutBindFrame(destinationBytes, destination->physical, unsigned(destinationBytes / 4096), &output, false));
        assert(gpuVmFind(testVm, input)->address == gpuVmAddress &&
            gpuVmFind(testVm, output)->address == gpuVmAddress + gpuVmStride);
        const uint32_t spareA = gpuVmAllocate(testVm, 4), spareB = gpuVmAllocate(testVm, 4);
        assert(spareA && spareB && !gpuVmAllocate(testVm, 1));
        assert(gpuVmFree(testVm, spareA) && gpuVmFree(testVm, spareB));
        const unsigned syncs = testVm.syncs;
        bootPort.badMode = mode > 1 ? mode : 0;
        mockScanoutAllowed = mode != 1;
        if (!mode) { bootPort.boot.sequence = 4094; bootPort.boot.sequenceTotal = 4094; displayStamp = 65534; }
        bool safe = false;
        const IOReturn status = FairladyGpuScanoutFrame(output, input, plan, &safe);
        if (mode > 1) {
            assert(status && !safe && gpuVmFind(testVm, input)->references == 1 &&
                gpuVmFind(testVm, output)->references == 1 && testVm.syncs == syncs);
            FairladyGpuScanoutEnd(false);
            assert(userPoisoned && !bootPort.resets);
        } else {
            assert(safe && (mode ? status != 0 : status == 0));
            if (!mode) {
                for (unsigned repeat = 0; repeat < 4; repeat++) {
                    for (unsigned row = 0; row < height; row++)
                        for (unsigned column = 0; column < width; column++)
                            assert(destination->device[(uint64_t(row) * destinationStride) / 4 + column] ==
                                source->cpu[(uint64_t(row) * sourceStride) / 4 + column]);
                    for (unsigned row = 0; row < height; row++)
                        for (unsigned column = width; column < destinationStride / 4; column++)
                            assert(destination->device[(uint64_t(row) * destinationStride) / 4 + column] == 0xdeadbeef);
                    FairladyGpuScanoutEnd(true);
                    assert(FairladyGpuScanoutReady() && !FairladyGpuUserOpened());
                    assert(!FairladyGpuScanoutBegin(1));
                    source->cpu[0] ^= 0x00010101;
                    assert(gpuSurfaceCache(cache, source->physical, aliases, unsigned(sourceBytes / 4096)));
                    assert(!FairladyGpuScanoutFrame(output, input, plan, &safe) && safe);
                }
                assert(bootPort.scanoutProgram.published == 1 && bootPort.scanoutProgram.reused == 4);
                assert(testVm.syncs == syncs && displayStamp == 65539 && FairladyGpuScanoutWraps() == 1 && bootPort.composeBatches == 5 &&
                    !bootPort.commandPool.published && !bootPort.commandPool.nextId);
                const unsigned submitted = bootPort.doorbells;
                auto badPlan = plan; badPlan.sourceBytes = 4096;
                assert(FairladyGpuScanoutFrame(output, input, badPlan, &safe) == kIOReturnBadArgument && safe &&
                    bootPort.doorbells == submitted);
            }
            assert(!FairladyGpuBoMap(output, false) && FairladyGpuBoFree(output));
            assert(!FairladyGpuBoMap(input, false) && FairladyGpuBoFree(input));
            FairladyGpuScanoutEnd(true);
        }
        CFRelease(source); CFRelease(destination);
    }
    releaseMockQuarantine(); prepareUserProbe();
    userStatus.finished = 1;
    assert(!FairladyGpuScanoutBegin(1));
    static uint64_t sourcePages[gpuVmExternalPages], destinationPages[gpuVmExternalPages];
    const unsigned count = gpuVmExternalPages - 1;
    for (unsigned index = 0; index < count; index++) {
        sourcePages[index] = UINT64_C(0x700000000) + uint64_t(index) * 8192;
        destinationPages[index] = UINT64_C(0x710000000) + uint64_t(index) * 4096;
    }
    uint32_t input = 0, output = 0;
    assert(!FairladyGpuScanoutBindFrame(uint64_t(count) * 4096, sourcePages, count, &input, true));
    assert(!FairladyGpuScanoutBindFrame(uint64_t(count) * 4096, destinationPages, count, &output, false));
    uint32_t extra[2] = {};
    for (unsigned slot = 0; slot < 2; slot++) {
        for (unsigned page = 0; page < count; page++)
            sourcePages[page] = UINT64_C(0x720000000) + uint64_t(slot) * 0x10000000 + uint64_t(page) * 8192;
        assert(!FairladyGpuScanoutBindFrame(uint64_t(count) * 4096, sourcePages, count, &extra[slot], true));
    }
    assert(gpuVmAudit(testVm) && testVm.live.tables.leaf_pages == 16384 && !gpuVmAllocate(testVm, 1));
    for (unsigned page : {0U, 511U, 512U, 2047U, 2048U, 4093U}) {
        const auto *object = gpuVmFind(testVm, input);
        assert((*gpuVmLeaf(testVm, object->address + uint64_t(page) * 4096) & UINT64_C(0x0000fffffffff000)) == UINT64_C(0x700000000) + uint64_t(page) * 8192);
        assert(*gpuVmLeaf(testVm, object->address + uint64_t(page) * 4096) & 0x80U);
    }
    for (auto handle : extra) assert(!FairladyGpuBoMap(handle, false) && FairladyGpuBoFree(handle));
    assert(!FairladyGpuBoMap(input, false) && FairladyGpuBoFree(input));
    assert(!FairladyGpuBoMap(output, false) && FairladyGpuBoFree(output));
    FairladyGpuScanoutEnd(true);
    assert(FairladyGpuScanoutEmpty() && !bootPort.resets);
    puts("PASS: production whole-frame one-IB/one-fence PM4, three bands/padding, persistent command reuse/zero mapping churn, private fence refresh, readonly full source, four-16MiB reservation, maximum16384 PTE audit, bad ranges and missing/corrupt fence/ACK/IB-retention");
}

