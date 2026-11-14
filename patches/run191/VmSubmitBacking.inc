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
    assert(address >= gpuVmAddress && address - gpuVmAddress < uint64_t(FGPU_MAX_RESOURCE_PAGES + 1) * 4096);
    const unsigned leaf = unsigned((address - gpuVmAddress) / 4096);
    uint64_t physical = testTables[1024 + leaf] & UINT64_C(0x0000fffffffff000);
    if (staleTranslation && testVm.mappedHandle == 2) physical = testVm.physical + leaf * UINT64_C(4096);
    unsigned importedPage = 0;
    if (auto *surface = hostSurfaceForPhysical(physical, &importedPage))
        return surface->device + importedPage * 1024 + (address & 4095U) / 4;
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
static FairladyGpuTaskImport surfaceImports[gpuVmSlots];
#define gpuVm testVm
#define gpuActiveMemory bootPort.gpuMemory
#define VmPort TestVmPort
#include "MemoryBoApi.inc"
#undef VmPort
#undef gpuActiveMemory
#undef gpuVm
