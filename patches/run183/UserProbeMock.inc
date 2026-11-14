extern "C" {
uint32_t mach_task_self_ = 123;
int fgpu_probe_main(void);
}
static FairladyGpuUserSession userSession;
static unsigned fileOpens, fileWrites, serviceOpens;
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
    assert(!memcmp(text, "FGPU stage=", 11) && !memcmp(text + 27, "00000000", 8));
    fileWrites++; return long(bytes);
}
extern "C" int probe_close(int descriptor) { assert(descriptor == 42); return 0; }
extern "C" int probe_usleep(unsigned) { return 0; }
extern "C" void *IOServiceMatching(const char *name)
{
    assert(!strcmp(name, "FairladyGpu2D")); return &userSession;
}
extern "C" uint32_t IOServiceGetMatchingService(uint32_t master, void *dictionary)
{
    assert(!master && dictionary == &userSession); return 7;
}
extern "C" uint32_t IOServiceOpen(uint32_t service, uint32_t task, uint32_t type, uint32_t *connection)
{
    assert(service == 7 && task == 123 && !type);
    *connection = 9; serviceOpens++; assert(FairladyGpuUserOpened()); return 0;
}
extern "C" uint32_t IOObjectRelease(uint32_t service) { assert(service == 7); return 0; }
extern "C" uint32_t IOServiceClose(uint32_t connection)
{
    assert(connection == 9); return uint32_t(FairladyGpuUserClose(userSession));
}
extern "C" uint32_t IOConnectCallStructMethod(uint32_t connection, uint32_t method,
    const void *input, size_t inputBytes, void *output, size_t *outputBytes)
{
    assert(connection == 9 && outputBytes);
    return uint32_t(FairladyGpuUserCall(userSession, method, input, inputBytes, output, *outputBytes));
}

static void testUserProbe()
{
    resetPort(); resetVm();
    auto &state = bootPort.stable;
    for (unsigned index = 0; index < gpuSubmitCount; index++)
        assert(FairladyGpuSubmitNext(&bootPort.boot, &state) == kIOReturnSuccess);
    for (unsigned index = 0; index < gpuBlitRounds; index++)
        assert(FairladyGpuBlitNext(&bootPort.boot, &state) == kIOReturnSuccess);
    assert(FairladyGpuVmTest(&bootPort.boot, &state) == kIOReturnSuccess);
    assert(FairladyGpuUserInitialize(&bootPort.boot, state));
    assert(fgpu_probe_main() == 0);
    assert(fileWrites == 14 && fileOpens == 15 && serviceOpens == 1);
    assert(userStatus.finished == 1 && userStatus.opens == 1 && userStatus.fills == 16 && userStatus.reads == 16);
    assert(userStatus.imports == 2 && userStatus.surfaceFills == 8 && userStatus.surfaceReads == 8);
    assert(descriptorCreates == 2 && descriptorPrepares == 2 && descriptorCompletes == 2 && descriptorReleases == 2);
    assert(surfaceReleases == 2 && cacheOperations && cacheBarriers && cachePins && !cacheDepth);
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
