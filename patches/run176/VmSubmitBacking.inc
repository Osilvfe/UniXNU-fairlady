static FairladyGpuVm testVm;
static bool staleTranslation;
alignas(4096) static uint64_t testTables[1536];
alignas(4096) static uint32_t testPool[gpuVmPoolPages * 1024];
struct TestVmPort {
    bool idle() { return !bootPort.rawInFlight && !bootPort.apPending; }
    bool observe() { return true; }
    bool auditUpper() { return true; }
    bool hold() { return true; }
    bool publish(volatile uint64_t *) { return true; }
    bool sync(unsigned bank) { return bank < 2; }
    void blockOwned() {}
    bool resume() { return true; }
};
static volatile uint32_t *vmTarget(uint64_t address)
{
    assert(address >= gpuVmAddress && address - gpuVmAddress < 16384);
    const unsigned leaf = unsigned((address - gpuVmAddress) / 4096);
    uint64_t physical = testTables[1024 + leaf] & UINT64_C(0x0000fffffffff000);
    if (staleTranslation && testVm.mappedHandle == 2) physical = testVm.physical + leaf * UINT64_C(4096);
    assert(physical >= testVm.physical && physical - testVm.physical < sizeof(testPool));
    return testPool + (physical - testVm.physical + (address & 4095U)) / 4;
}
static void resetVm()
{
    testVm = {};
    staleTranslation = false;
    testVm.host = testPool;
    testVm.physical = 0x2000000;
    testVm.arena = {{39, 36, 0x1000000, 512}, gpuVmAddress, 2 * 1024 * 1024, 0,
        testTables, 3, nullptr, 0};
    assert(ArmSmmu4KLivePrepare(&testVm.arena, &testVm.live) == ArmSmmu4KSuccess);
}
static uint32_t FairladyGpuBoAllocate(unsigned pages) { return gpuVmAllocate(testVm, pages); }
static bool FairladyGpuBoFree(uint32_t handle) { return gpuVmFree(testVm, handle); }
static bool FairladyGpuBoReference(uint32_t handle, bool acquire) { return gpuVmReference(testVm, handle, acquire); }
static int FairladyGpuBoMap(uint32_t handle, bool map)
{
    TestVmPort port;
    return gpuVmChange(port, testVm, handle, map);
}
static bool FairladyGpuBoView(uint32_t handle, FairladyGpuBootMemory *memory, uint64_t *physical)
{
    const auto *object = gpuVmFind(testVm, handle);
    if (!object || !memory || !physical || testVm.poisoned || object->pages != 4) return false;
    *memory = bootPort.gpuMemory;
    memory->ring = {gpuVmAddress, 8192, testPool + object->first * 1024};
    memory->memptrs = {gpuVmAddress + 8192, 4096, memory->ring.host + 2048};
    *physical = testVm.physical + object->first * UINT64_C(4096);
    return true;
}
static bool FairladyGpuVmReleased()
{
    return !testVm.poisoned && !testVm.mappedHandle && !testVm.allocated && gpuVmAudit(testVm) &&
        testVm.live.generation == 4 && testVm.syncs == 8;
}
