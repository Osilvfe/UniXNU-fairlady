#include <cassert>
#include <cstdio>
#include <map>
#include "GmuMemory.h"
#include "GpuVmSeq.h"
#include "arm-smmu/ArmSmmu4KAudit.h"

static FairladyGpuVm gpuVm;
static FairladyGpuBootMemory gpuActiveMemory;
static unsigned gpuInputBits = 39, gpuUpperCount = 1;
static bool gpuTablesActive = true;
static uint64_t gpuTablePhysical = 0x100000;
static ArmSmmu4KResult gpuTableResult;
static ArmSmmu4KRange gpuUpperRanges[1];
alignas(4096) static uint64_t upperStorage[gmuServiceTablePages * 512];
static uint64_t *gpuTables = upperStorage;
alignas(4096) static uint64_t lowerStorage[1536];
alignas(4096) static uint32_t poolStorage[gpuVmPoolPages * 1024];
static unsigned mode, published, synchronize[2], routeWrites, holds, resumes;

struct SmmuMock {
    std::map<size_t, uint64_t> registers, tbu;
    uint32_t read32(size_t offset)
    {
        if (offset == 0x207f4 && mode == 1) return 1;
        if (offset == 0x217f4 && mode == 2) return 1;
        return uint32_t(registers[offset]);
    }
    uint64_t read64(size_t offset) { return registers[offset]; }
    void write32(size_t offset, uint32_t value)
    {
        registers[offset] = value;
        if (offset == 0x20618) synchronize[0]++;
        if (offset == 0x21618) synchronize[1]++;
        if (offset == 0xc00 || offset == 0xc04) routeWrites++;
    }
    uint64_t tbuRead64(size_t offset) { return tbu[offset]; }
    void tbuWrite64(size_t offset, uint64_t value)
    {
        tbu[offset] = value;
        if (offset == 0x410) {
            if (value & 1U) { holds++; if (mode != 3) tbu[0x418] = 1; }
            else { resumes++; if (mode != 4) tbu[0x418] = 0; }
        }
    }
    void delay() {}
};
static SmmuMock smmu;
struct GmuMock {
    uint32_t read32(size_t) { return mode == 5 ? 0xffffffffU : 0; }
};
static GmuMock gmu;
static void publish(void *page, size_t bytes)
{
    assert(page == lowerStorage + 1024 && bytes == 4096);
    published++;
    if (mode == 6) lowerStorage[1024] ^= 1;
}
#include "MemoryVmPort.inc"

static uint32_t reset()
{
    gpuVm = {};
    smmu = {};
    mode = published = routeWrites = holds = resumes = 0;
    synchronize[0] = synchronize[1] = 0;
    gpuVm.host = poolStorage;
    gpuVm.physical = 0x300000;
    gpuVm.arena = {{39, 36, 0x200000, 512}, gpuVmAddress, 2 * 1024 * 1024, 0,
        lowerStorage, 3, nullptr, 0};
    assert(ArmSmmu4KLivePrepare(&gpuVm.arena, &gpuVm.live) == ArmSmmu4KSuccess);
    gpuUpperRanges[0] = {UINT64_C(0xffffff8000010000), 0x400000, 4096,
        ArmSmmu4KRead | ArmSmmu4KWrite | ArmSmmu4KPrivileged, 0, 3};
    const ArmSmmu4KConfig upper = {39, 36, gpuTablePhysical, gmuServicePageBudget};
    assert(ArmSmmu4KBuildUpper(&upper, gpuUpperRanges, 1, upperStorage, gmuServiceTablePages,
        &gpuTableResult) == ArmSmmu4KSuccess);
    auto &primary = gpuActiveMemory.translation;
    gpuActiveMemory.prepared = gpuActiveMemory.frozen = 1;
    primary = {};
    primary.id0 = (1U << 30) | (1U << 27) | (1U << 26) | 8;
    primary.id1 = (4U << 28) | 8;
    primary.id2 = 0x1330;
    smmu.registers[0x20] = primary.id0;
    smmu.registers[0x24] = primary.id1;
    smmu.registers[0x28] = primary.id2;
    for (unsigned bank = 0; bank < 2; bank++) {
        auto &translation = bank ? gpuActiveMemory.lpac : primary;
        translation.attached = 1;
        translation.bank = translation.ecats.slot = bank;
        translation.context = 0x20000 + bank * 4096;
        const ArmSmmu4KContextConfig config = {&gpuVm.arena.config, &upper, &gpuVm.live.tables,
            &gpuTableResult, primary.id0, primary.id2, 0x100U + bank, 1, 0, 1};
        ArmSmmu4KContextImage image = {};
        assert(ArmSmmu4KEncodeContext(&config, &image) == ArmSmmu4KSuccess);
        const size_t context = size_t(translation.context);
        smmu.registers[context] = image.sctlr & ~(1U << 6);
        smmu.registers[context + 4] = 0x32b;
        smmu.registers[context + 0x10] = image.tcr2 | 0x60;
        smmu.registers[context + 0x20] = image.ttbr0;
        smmu.registers[context + 0x28] = image.ttbr1;
        smmu.registers[context + 0x30] = image.tcr;
        smmu.registers[context + 0x38] = image.mair0;
        smmu.registers[context + 0x3c] = image.mair1;
        smmu.registers[0x1000 + bank * 4] = image.cbar;
        smmu.registers[0x1800 + bank * 4] = image.cba2r;
        smmu.registers[0x800 + bank * 4] = 0x80000000U | bank;
        smmu.registers[0xc00 + bank * 4] = gpuSmmuRoute(bank);
    }
    smmu.tbu[0x410] = 0x40;
    smmu.tbu[0x430] = 0xaaaa;
    smmu.tbu[0x438] = 0xbbbb;
    smmu.tbu[0x440] = 0xcccc;
    return gpuVmAllocate(gpuVm, 4);
}

int main()
{
    uint32_t handle = reset();
    VmPort port;
    assert(port.observe() && port.auditUpper() && gpuVmAudit(gpuVm));
    assert(gpuVmChange(port, gpuVm, handle, true) == 0);
    assert(published == 1 && synchronize[0] == 1 && synchronize[1] == 1);
    assert(gpuVmReference(gpuVm, handle, true));
    assert(!gpuVmFree(gpuVm, handle) && gpuVmChange(port, gpuVm, handle, false) == 181);
    assert(gpuVmReference(gpuVm, handle, false));
    assert(gpuVmChange(port, gpuVm, handle, false) == 0 && gpuVmFree(gpuVm, handle));
    const uint32_t next = gpuVmAllocate(gpuVm, 4);
    assert(next != handle && !gpuVmFree(gpuVm, handle));
    assert(gpuVmChange(port, gpuVm, next, true) == 0 && gpuVmChange(port, gpuVm, next, false) == 0);
    assert(gpuVm.live.generation == 4 && gpuVm.syncs == 8 && !gpuVm.live.poisoned);
    assert(gpuVmFree(gpuVm, next) && !gpuVm.allocated && gpuVmAudit(gpuVm));
    assert(holds == 4 && resumes == 4);
    assert(smmu.tbu[0x410] == 0x40 && !smmu.tbu[0x418] && smmu.tbu[0x430] == 0xaaaa &&
        smmu.tbu[0x438] == 0xbbbb && smmu.tbu[0x440] == 0xcccc && !routeWrites);
    for (unsigned fault = 1; fault <= 6; fault++) {
        handle = reset(); mode = fault;
        VmPort failing;
        const int result = gpuVmChange(failing, gpuVm, handle, true);
        assert(result != 0);
        if (fault == 5) assert(result == 182 && !published && !holds && !gpuVm.poisoned);
        else {
            assert(gpuVm.poisoned && gpuVm.live.poisoned && !gpuVmFree(gpuVm, handle));
            assert(gpuVm.allocated == 15 && !gpuVmAllocate(gpuVm, 4));
            assert(smmu.registers[0xc00] == gpuSmmuBlockedRoute && smmu.registers[0xc04] == gpuSmmuBlockedRoute);
        }
    }
    for (unsigned invalid = 0; invalid < 8; invalid++) {
        handle = reset();
        if (invalid == 0) smmu.registers[0x20020] ^= 4096;
        if (invalid == 1) smmu.registers[0x21028] ^= 4096;
        if (invalid == 2) smmu.registers[0x20058] = 2;
        if (invalid == 3) smmu.registers[0x808] = 0x80000000;
        if (invalid == 4) smmu.registers[0xc00] ^= 0x100;
        if (invalid == 5) lowerStorage[1025] = 3;
        if (invalid == 6) upperStorage[0] ^= 3;
        if (invalid == 7) smmu.registers[0x20000] ^= 1;
        VmPort failing;
        assert(gpuVmChange(failing, gpuVm, handle, true) == 183);
        assert(!published && !holds && gpuVm.poisoned && !gpuVmFree(gpuVm, handle));
    }
    reset();
    assert(!gpuVmAllocate(gpuVm, 0) && !gpuVmAllocate(gpuVm, 17));
    assert(gpuVmAllocate(gpuVm, 12) && !gpuVmAllocate(gpuVm, 1));
    puts("PASS: production VmPort and real upstream graphs: A/B lifetime, dual CB/ASID invalidation, exact upper/lower audit, TBU restore, stale handles, retained references, busy refusal, both TLB failures, halt/resume failures, descriptor corruption, foreign routes/context/faults, quarantine retention");
}
