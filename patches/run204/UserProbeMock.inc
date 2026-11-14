extern "C" uint32_t fairlady_metal_probe(void (*mark)(unsigned))
{
    assert(mark);
    mark(0x6501);
    mark(0x650f);
    return 0;
}

extern "C" {
uint32_t mach_task_self_ = 123;
int fgpu_probe_main(void);
}
static FairladyGpuUserSession userSession;
static unsigned fileOpens, fileWrites, serviceOpens, surfaceServiceOpens, reportStage;
static uint32_t reportResult;
static bool onceMarker;
extern "C" int probe_open(const char *path, int flags, ...)
{
    fileOpens++;
    if (strstr(path, ".fgpu-probe-once")) {
        assert(flags == 0xb01);
        if (onceMarker) return -1;
        onceMarker = true;
    } else assert(flags == 0x701 && strstr(path, "fgpu-report.txt"));
    return 42;
}
extern "C" long probe_write(int descriptor, const void *buffer, size_t bytes)
{
    assert(descriptor == 42 && bytes == 36);
    const char *text = static_cast<const char *>(buffer);
    assert(!memcmp(text, "FGPU stage=", 11));
    reportStage = reportResult = 0;
    for (unsigned index = 0; index < 8; index++) {
        const unsigned stage = unsigned(text[11 + index]);
        const unsigned result = unsigned(text[27 + index]);
        reportStage = reportStage * 16 + (stage <= '9' ? stage - '0' : stage - 'a' + 10);
        reportResult = reportResult * 16 + (result <= '9' ? result - '0' : result - 'a' + 10);
    }
    fileWrites++; return long(bytes);
}
extern "C" int probe_close(int descriptor) { assert(descriptor == 42); return 0; }
extern "C" int probe_usleep(unsigned) { return 0; }
extern "C" void *IOServiceMatching(const char *name)
{
    if (!strcmp(name, "IOSurfaceRoot")) return &surfaceServiceOpens;
    assert(!strcmp(name, "FairladyGpu2D")); return &userSession;
}
extern "C" uint32_t IOServiceGetMatchingService(uint32_t master, void *dictionary)
{
    assert(!master);
    if (dictionary == &surfaceServiceOpens) return surfaceFault == 5 ? 0 : 8;
    assert(dictionary == &userSession); return 7;
}
extern "C" uint32_t IOServiceOpen(uint32_t service, uint32_t task, uint32_t type, uint32_t *connection)
{
    assert(task == 123 && !type);
    if (service == 8) {
        surfaceServiceOpens++;
        if (surfaceFault == 6) return 0xe00002e2U;
        *connection = 10; return 0;
    }
    assert(service == 7);
    *connection = 9; serviceOpens++; assert(FairladyGpuUserOpened()); return 0;
}
extern "C" uint32_t IOObjectRelease(uint32_t service) { assert(service == 7 || service == 8); return 0; }
extern "C" uint32_t IOServiceClose(uint32_t connection)
{
    if (connection == 10) return surfaceFault == 7 ? 0xe00002bcU : 0;
    assert(connection == 9); return uint32_t(FairladyGpuUserClose(userSession));
}
extern "C" uint32_t IOConnectCallStructMethod(uint32_t connection, uint32_t method,
    const void *input, size_t inputBytes, void *output, size_t *outputBytes)
{
    assert(connection == 9 && outputBytes);
    if (method == FGPU_COMMAND_CREATE) {
        const auto &request = *static_cast<const FgpuCommandCreate *>(input);
        const unsigned created = userSession.commandsCreated, sent = bootPort.doorbells;
        for (unsigned index = 0; index < FGPU_IB_CAPACITY; index++) {
            FgpuCommandCreate invalid = request; invalid.commands[index] ^= 1;
            assert(FairladyGpuUserCall(userSession, method, &invalid, sizeof(invalid), output, *outputBytes) == kIOReturnBadArgument);
        }
        for (unsigned variant = 0; variant < 5; variant++) {
            FgpuCommandCreate invalid = request;
            if (!variant) invalid.version++;
            if (variant == 1) invalid.words++;
            if (variant == 2) invalid.first = 1024;
            if (variant == 3) invalid.pixels = 0;
            if (variant == 4) invalid.reserved[2] = 1;
            assert(FairladyGpuUserCall(userSession, method, &invalid, sizeof(invalid), output, *outputBytes) == kIOReturnBadArgument);
        }
        assert(userSession.commandsCreated == created && bootPort.doorbells == sent && !userSession.poisoned);
        const uint32_t status = uint32_t(FairladyGpuUserCall(userSession, method, input, inputBytes, output, *outputBytes));
        assert(!status && userSession.commandsCreated == created + 1);
        const auto *stored = gpuUserCommand(userSession, static_cast<FgpuHandle *>(output)->handle);
        assert(stored && !memcmp(&stored->definition, &request, sizeof(request)) && !stored->references);
        return status;
    }
    if (method == FGPU_BATCH) {
        const auto &request = *static_cast<const FgpuBatchSubmit *>(input);
        uint32_t persistent[1024];
        memcpy(persistent, bootPort.commandWords, sizeof(persistent));
        const unsigned sent = bootPort.doorbells;
        FairladyGpuUserSession foreign = {};
        assert(FairladyGpuUserCall(foreign, method, input, inputBytes, output, *outputBytes) == kIOReturnNotFound);
        for (unsigned variant = 0; variant < 6; variant++) {
            FgpuBatchSubmit invalid = request;
            if (!variant) invalid.version++;
            if (variant == 1) invalid.count = 0;
            if (variant == 2) invalid.count = 5;
            if (variant == 3) invalid.reserved = 1;
            if (variant == 4) invalid.reserved2[1] = 1;
            if (variant == 5) invalid.priorFence++;
            assert(FairladyGpuUserCall(userSession, method, &invalid, sizeof(invalid), output, *outputBytes) == kIOReturnBadArgument);
        }
        FgpuBatchSubmit invalid = request; invalid.commands[0] = 0;
        assert(FairladyGpuUserCall(userSession, method, &invalid, sizeof(invalid), output, *outputBytes) == kIOReturnNotFound);
        if (request.count > 1) {
            invalid = request; invalid.commands[1] = invalid.commands[0];
            assert(FairladyGpuUserCall(userSession, method, &invalid, sizeof(invalid), output, *outputBytes) == kIOReturnBadArgument);
        } else {
            invalid = request; invalid.commands[1] = request.commands[0];
            assert(FairladyGpuUserCall(userSession, method, &invalid, sizeof(invalid), output, *outputBytes) == kIOReturnBadArgument);
        }
        assert(FairladyGpuUserCall(userSession, method, input, inputBytes - 1, output, *outputBytes) == kIOReturnBadArgument);
        assert(bootPort.doorbells == sent && !userSession.poisoned);
        const uint32_t status = uint32_t(FairladyGpuUserCall(userSession, method, input, inputBytes, output, *outputBytes));
        assert(!status && bootPort.doorbells == sent + 1);
        assert(!memcmp(persistent, bootPort.commandWords, sizeof(persistent)));
        assert(gpuBlitLedgerValid(bootPort.gpuMemory, gpuBlitRounds));
        for (unsigned part = 0; part < request.count; part++) {
            const FgpuHandle resource = {request.commands[part], 0};
            assert(gpuUserCommand(userSession, resource.handle)->references == 1);
            assert(FairladyGpuUserCall(userSession, FGPU_COMMAND_FREE, &resource, sizeof(resource), nullptr, 0) == kIOReturnBusy);
        }
        const FgpuHandle handle = {request.handle, 0}; FgpuPixels pixels;
        assert(FairladyGpuUserCall(userSession, FGPU_READ, &handle, sizeof(handle), &pixels, sizeof(pixels)) == kIOReturnNotReady);
        assert(FairladyGpuUserCall(userSession, FGPU_FREE, &handle, sizeof(handle), nullptr, 0) == kIOReturnNotReady);
        assert(FairladyGpuUserCall(userSession, method, input, inputBytes, output, *outputBytes) == kIOReturnNotReady);
        assert(bootPort.doorbells == sent + 1);
        return status;
    }
    if (method == FGPU_SUBMIT) {
        assert(inputBytes == sizeof(FgpuSubmit) && *outputBytes == sizeof(FgpuFence));
        const auto &submitted = *static_cast<const FgpuSubmit *>(input);
        FairladyGpuUserSession foreign = {};
        assert(FairladyGpuUserCall(foreign, method, input, inputBytes, output, *outputBytes) == kIOReturnNotFound);
        const unsigned doorbells = bootPort.doorbells;
        for (unsigned index = 0; index < FGPU_IB_CAPACITY; index++) {
            FgpuSubmit invalid = submitted;
            invalid.commands[index] ^= 1;
            assert(FairladyGpuUserCall(userSession, method, &invalid, sizeof(invalid), output, *outputBytes) == kIOReturnBadArgument);
        }
        for (unsigned variant = 0; variant < 3; variant++) {
            FgpuSubmit invalid = submitted;
            if (!variant) invalid.version++;
            if (variant == 1) invalid.words++;
            if (variant == 2) invalid.priorFence++;
            assert(FairladyGpuUserCall(userSession, method, &invalid, sizeof(invalid), output, *outputBytes) == kIOReturnBadArgument);
        }
        assert(FairladyGpuUserCall(userSession, method, input, inputBytes - 1, output, *outputBytes) == kIOReturnBadArgument);
        assert(bootPort.doorbells == doorbells && !userSession.poisoned);
        const uint32_t status = uint32_t(FairladyGpuUserCall(userSession, method, input, inputBytes, output, *outputBytes));
        assert(!status && bootPort.doorbells == doorbells + 1);
        const auto fence = *static_cast<FgpuFence *>(output);
        const FgpuHandle handle = {submitted.handle, 0};
        FgpuPixels pixels;
        assert(FairladyGpuUserCall(userSession, FGPU_READ, &handle, sizeof(handle), &pixels, sizeof(pixels)) == kIOReturnNotReady);
        assert(FairladyGpuUserCall(userSession, FGPU_FREE, &handle, sizeof(handle), nullptr, 0) == kIOReturnNotReady);
        const FgpuPresent present = {submitted.handle, 0, fence.fence};
        assert(FairladyGpuUserCall(userSession, FGPU_PRESENT, &present, sizeof(present), nullptr, 0) == kIOReturnNotReady);
        assert(FairladyGpuUserCall(userSession, method, input, inputBytes, output, *outputBytes) == kIOReturnNotReady);
        assert(bootPort.doorbells == doorbells + 1 && !userSession.poisoned);
        return status;
    }
    if (method == FGPU_WAIT) {
        const auto &request = *static_cast<const FgpuWait *>(input);
        FairladyGpuUserSession foreign = {};
        assert(FairladyGpuUserCall(foreign, method, input, inputBytes, output, *outputBytes) == kIOReturnNotFound);
        FgpuWait invalid = request; invalid.fence++;
        assert(FairladyGpuUserCall(userSession, method, &invalid, sizeof(invalid), output, *outputBytes) == kIOReturnBadArgument);
        invalid = request; invalid.reserved = 1;
        assert(FairladyGpuUserCall(userSession, method, &invalid, sizeof(invalid), output, *outputBytes) == kIOReturnBadArgument);
        const unsigned waits = userSession.waits;
        assert(FairladyGpuUserCall(userSession, method, input, inputBytes, output, *outputBytes) == kIOReturnSuccess);
        assert(userSession.waits == waits + 1);
        const auto *object = gpuUserFind(userSession, request.handle);
        FgpuBatchSubmit stale = {};
        stale.handle = request.handle; stale.version = FGPU_ABI; stale.count = object->pattern.parts;
        stale.priorFence = request.fence - 1;
        assert(FairladyGpuUserCall(userSession, FGPU_BATCH, &stale, sizeof(stale), output, *outputBytes) == kIOReturnBadArgument);
        assert(!object->commandCount);
        for (const auto &command : userSession.commands) assert(!command.references);
        assert(FairladyGpuUserCall(userSession, method, input, inputBytes, output, *outputBytes) == kIOReturnSuccess);
        assert(userSession.waits == waits + 1);
        return 0;
    }
    if (method == FGPU_PRESENT) {
        assert(inputBytes == sizeof(FgpuPresent) && !output && !*outputBytes);
        const auto &present = *static_cast<const FgpuPresent *>(input);
        FgpuPresent invalid = present;
        invalid.tile = 4;
        assert(FairladyGpuUserCall(userSession, method, &invalid, sizeof(invalid), nullptr, 0) == kIOReturnBadArgument);
        invalid = present; invalid.fence--;
        assert(FairladyGpuUserCall(userSession, method, &invalid, sizeof(invalid), nullptr, 0) == kIOReturnBadArgument);
        invalid = present; invalid.handle = 0;
        assert(FairladyGpuUserCall(userSession, method, &invalid, sizeof(invalid), nullptr, 0) == kIOReturnNotFound);
        assert(FairladyGpuUserCall(userSession, method, input, inputBytes - 1, nullptr, 0) == kIOReturnBadArgument);
        const unsigned presents = userSession.presents;
        const uint32_t status = uint32_t(FairladyGpuUserCall(userSession, method, input, inputBytes, output, *outputBytes));
        assert(!status && userSession.presents == presents + 1 && !userSession.poisoned);
        assert(FairladyGpuUserCall(userSession, method, input, inputBytes, nullptr, 0) == kIOReturnBadArgument);
        assert(userSession.presents == presents + 1 && !userPoisoned);
        return status;
    }
    return uint32_t(FairladyGpuUserCall(userSession, method, input, inputBytes, output, *outputBytes));
}

static void prepareUserProbe()
{
    resetPort(); resetVm();
    userReady = userPoisoned = userStamp = scanoutClaimed = displayStamp = scanoutOwned = 0;
    mockScanoutAllowed = true;
    userStatus = {};
    userSession = {};
    fileOpens = fileWrites = serviceOpens = surfaceServiceOpens = reportStage = reportResult = 0;
    surfaceResult = 0;
    onceMarker = false;
    auto &state = bootPort.stable;
    for (unsigned index = 0; index < gpuSubmitCount; index++)
        assert(FairladyGpuSubmitNext(&bootPort.boot, &state) == kIOReturnSuccess);
    for (unsigned index = 0; index < gpuBlitRounds; index++)
        assert(FairladyGpuBlitNext(&bootPort.boot, &state) == kIOReturnSuccess);
    assert(FairladyGpuVmTest(&bootPort.boot, &state) == kIOReturnSuccess);
    assert(FairladyGpuUserInitialize(&bootPort.boot, state));
}

static void testUserProbe()
{
    for (unsigned mode = 1; mode <= 11; mode++) {
        prepareUserProbe();
        surfaceFault = mode;
        assert(fgpu_probe_main() == 1);
        const unsigned stages[] = {0, 23, 24, 32, 25, 22, 22, 22, 26, 27, 62, 63};
        const uint32_t results[] = {0, 1, 4, 0xe00002e2U, 1, 0xffffffffU, 0xe00002e2U, 0xe00002bcU, 0x35, 0x35, 0x35, 0x35};
        assert(reportStage == stages[mode] && reportResult == results[mode]);
        assert(userStatus.fills == 8 && userStatus.reads == 8 && !userStatus.imports);
        assert(!userPoisoned && !userSession.poisoned && !userSession.finished);
        assert(!descriptorCreates && !descriptorReleases && !testVm.allocated && !testVm.mappedHandle);
        assert(FairladyGpuUserClose(userSession) == kIOReturnSuccess);
        for (auto *surface : hostSurfaces) if (surface && surface->references) CFRelease(surface);
    }
    puts("PASS: actual C probe distinguishes eleven creation/access/fast-lock failures, before-vs-inside trap, preserving KERN_DENIED/IOReturn");
    prepareUserProbe();
    surfaceReleases = 0;
    surfaceFault = 0;
    assert(fgpu_probe_main() == 0);
    assert(fileWrites > 50 && fileOpens == fileWrites + 1 && serviceOpens == 1 && surfaceServiceOpens == 1);
    assert(reportStage == 0x650f && !reportResult);
    assert(userStatus.finished == 1 && userStatus.opens == 1 && userStatus.fills == 16 && userStatus.reads == 16);
    assert(userStatus.imports == 2 && userStatus.surfaceFills == 8 && userStatus.surfaceReads == 8);
    assert(userStatus.submits == 8 && userStatus.waits == 8 && bootPort.batchFetches == 20);
    assert(userStatus.batchIbs == 20 && userStatus.commandsCreated == 10 && userStatus.commandsFreed == 10);
    assert(userStatus.gpuCommandsPublished == 36 && userStatus.gpuCommandIbs == 54 && userStatus.gpuCommandsFreed == 36);
    assert(bootPort.commandPool.published == 36 && bootPort.commandPool.fetched == 54 && bootPort.commandPool.freed == 36);
    assert(userStatus.cpuMaps == 3 && userStatus.residentPeak == 4);
    assert(ownedCreates == ownedReleases && ownedMaps == ownedUnmaps);
    assert(userSession.resources.created == 7 && userSession.resources.freed == 7);
    assert(userSession.resources.programsCreated == 8 && userSession.resources.programsFreed == 8);
    assert(userSession.resources.submitted == 16 && userSession.resources.waited == 16);
    assert(userSession.resources.readFrames == 16 && userSession.resources.presents == 16);
    assert(bootPort.composeFetches == 10 && bootPort.composeBatches == 4 && userStatus.composed == 4 && userStatus.composeWaits == 4);
    assert(bootPort.renderFetches == 24 && bootPort.renderBatches == 12);
    assert(gpuCommandPoolValid(bootPort.commandPool));
    for (unsigned word = 0; word < 1024; word++) assert(!bootPort.commandWords[word]);
    for (const auto &slot : bootPort.commandPool.slots) assert(!slot.id && !slot.references);
    for (unsigned parts = 1; parts <= 4; parts++) assert(bootPort.batchSizes[parts] == 2);
    assert(!bootPort.activeIndirect && !bootPort.activeBatch && gpuBlitLedgerValid(bootPort.gpuMemory, gpuBlitRounds));
    puts("PASS: actual immutable command create/reuse/free, eight 1/2/3/4/4/3/2/1-IB batches (20 GPU fetches), 15/19/23/27-word parent envelopes, distinct complete pixel partitions, device fence waits and resource retirement");
    uint32_t accepted = 0, draws = 0;
    fairlady_gpu_present_status(&accepted, &draws);
    assert(userStatus.presents == 8 && userSession.presents == 8 && accepted == 24 && !draws);
    assert(descriptorCreates == 6 && descriptorPrepares == 6 && descriptorCompletes == 6 && descriptorReleases == 6);
    assert(surfaceReleases == 6 && cacheOperations && cacheBarriers && cachePins && !cacheDepth);
    std::vector<uint32_t> display(640 * 480, 0xff000000);
    unsigned panic = 0;
    assert(fairlady_gpu_present_draw(display.data(), 640, 480, 640, 80, 0, &panic) == 1);
    fairlady_gpu_present_status(&accepted, &draws);
    assert(accepted == 24 && draws == 1);
    for (unsigned tile = 0; tile < 4; tile++) {
        for (unsigned pixel = 0; pixel < 1024; pixel++) {
            const uint32_t expected = fgpuProbeScenePixel(tile + 1, (pixel % 32) * 16, (pixel / 32) * 12);
            assert(fgpuCompositePixelEqual(display[(288 + pixel / 32 * 4) * 640 + 52 + tile * 136 + pixel % 32 * 4], expected, tile));
        }
    }
    FILE *preview = fopen("gpu-composition-preview.ppm", "wb"); assert(preview);
    fprintf(preview, "P6\n640 480\n255\n");
    for (uint32_t pixel : display) {
        const unsigned char color[3] = {uint8_t(pixel >> 16), uint8_t(pixel >> 8), uint8_t(pixel)};
        assert(fwrite(color, 1, 3, preview) == 3);
    }
    assert(!fclose(preview));
    assert(fairlady_gpu_present_draw(display.data(), 640, 480, 640, 80, 0, &panic) == 0);
    assert(fairlady_gpu_present_draw(display.data(), 640, 480, 640, 80, 1, &panic) == 1);
    panic = 1;
    assert(fairlady_gpu_present_draw(display.data(), 640, 480, 640, 80, 1, &panic) == 0);
    assert(userSession.finished && !userSession.poisoned && !testVm.allocated && !testVm.mappedHandle);
    assert(!bootPort.rawInFlight && !bootPort.resets && !bootPort.activeDrawMemory && !bootPort.activeFill);
    const unsigned calls = userStatus.calls;
    assert(fgpu_probe_main() == 0 && calls == userStatus.calls && serviceOpens == 1);
    assert(FairladyGpuUserPoll() == kIOReturnSuccess);
    bootPort.submitBusy = 1;
    assert(FairladyGpuUserPoll() == kIOReturnBusy && !userPoisoned);
    bootPort.submitBusy = 0;
    FgpuInfo output = {};
    assert(FairladyGpuUserCall(userSession, FGPU_QUERY, nullptr, 0, &output, sizeof(output) - 1) == kIOReturnBadArgument);
    FgpuHandle invalid = {123456, 0};
    assert(FairladyGpuUserCall(userSession, FGPU_FREE, &invalid, sizeof(invalid), nullptr, 0) == kIOReturnNotFound);
    FgpuFinish forged = {8, 8, {1, 0}};
    assert(FairladyGpuUserCall(userSession, FGPU_FINISH, &forged, sizeof(forged), nullptr, 0) == kIOReturnBadArgument);
    assert(!userPoisoned);
    FairladyGpuUserSession abandoned = {};
    const FgpuAlloc allocate = {FGPU_ABI, 0};
    FgpuHandle owned = {};
    assert(FairladyGpuUserCall(abandoned, FGPU_ALLOC, &allocate, sizeof(allocate), &owned, sizeof(owned)) == kIOReturnSuccess);
    FgpuFill fill = {owned.handle, 0xff554433, {0, 0}};
    FgpuFence fence = {};
    assert(FairladyGpuUserCall(abandoned, FGPU_FILL, &fill, sizeof(fill), &fence, sizeof(fence)) == kIOReturnSuccess);
    assert(FairladyGpuUserClose(abandoned) == kIOReturnSuccess && !testVm.allocated && !testVm.mappedHandle);
    FairladyGpuUserSession failed = {};
    assert(FairladyGpuUserCall(failed, FGPU_ALLOC, &allocate, sizeof(allocate), &owned, sizeof(owned)) == kIOReturnSuccess);
    fill.handle = owned.handle;
    bootPort.badMode = 206;
    assert(FairladyGpuUserCall(failed, FGPU_FILL, &fill, sizeof(fill), &fence, sizeof(fence)) == kIOReturnError);
    assert(failed.poisoned && userPoisoned && bootPort.rawInFlight && !bootPort.resets);
    assert(FairladyGpuUserClose(failed) != kIOReturnSuccess && testVm.allocated && testVm.mappedHandle);
    assert(gpuVmFind(testVm, owned.handle)->references == 1);
    puts("PASS: actual C probe via IOKit mock and real runtime/BO/VM/RAW/PM4: 16 fills/reads, two IOSurfaces, eight direct surface pixel/guard checks, private fences, pin/free/close/once and malformed calls");
}

