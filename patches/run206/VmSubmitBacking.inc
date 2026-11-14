static FairladyGpuVm testVm;
#include "GpuOwnedBuffer.h"
static FairladyGpuOwnedBuffer ownedBuffers[gpuVmSlots];
static bool staleTranslation;
alignas(4096) static uint64_t testTables[gpuVmTablePages * 512];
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
    assert(address >= gpuVmAddress && address - gpuVmAddress < gpuVmBytes);
    const unsigned leaf = unsigned((address - gpuVmAddress) / 4096);
    uint64_t physical = *gpuVmLeaf(testVm, address) & UINT64_C(0x0000fffffffff000);
    if (staleTranslation && testVm.mappedHandle == 2) physical = testVm.physical + leaf * UINT64_C(4096);
    for (const auto &owned : ownedBuffers) if (owned.descriptor && physical >= owned.physical &&
        physical - owned.physical < owned.bytes) return owned.host + (physical - owned.physical + (address & 4095U)) / 4;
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
    testVm.arena = {{39, 36, 0x1000000, gpuVmLeafBudget}, gpuVmAddress, gpuVmBytes, 0,
        testTables, gpuVmTablePages, nullptr, 0};
    assert(ArmSmmu4KLivePrepare(&testVm.arena, &testVm.live) == ArmSmmu4KSuccess);
}
static FairladyGpuTaskImport surfaceImports[gpuVmSlots];
#include "OwnedHostMemory.inc"
#define gpuVm testVm
#define gpuActiveMemory bootPort.gpuMemory
#define VmPort TestVmPort
#include "MemoryBoApi.inc"
#undef VmPort
#undef gpuActiveMemory
#undef gpuVm

