#include "GmuMemory.h"
#include "GmuMemoryAccess.h"
#include "GpuHostPlatform.h"
#include "GpuMmio.h"
#include "GpuVmSeq.h"
#include "GpuNativeVm.h"
#include "GpuOwnedBuffer.h"
#include "GpuTaskImport.h"
#include "GpuCommandPool.h"
#include "arm-smmu/ArmSmmu4KAudit.h"
#include "fairlady/FairladyGpuPreflight.h"
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IOLib.h>

extern "C" {
extern const FairladyGpuFirmware fairlady_gpu_firmware[];
extern const size_t fairlady_gpu_firmware_count;
}

namespace {
struct Window {
    IOMemoryMap *mapping = nullptr;
    uintptr_t base = 0;

    bool map(uint64_t address, size_t bytes)
    {
        IODeviceMemory *memory = IODeviceMemory::withRange(address, bytes);
        if (!memory) return false;
        mapping = memory->map(kIOMapAnywhere | kIOMapInhibitCache);
        memory->release();
        base = mapping ? uintptr_t(mapping->getVirtualAddress()) : 0;
        return base != 0;
    }
    uint32_t read32(size_t offset)
    {
        const uint32_t value = *reinterpret_cast<volatile uint32_t *>(base + offset);
        __asm__ volatile("dmb sy" ::: "memory");
        return value;
    }
    uint64_t read64(size_t offset)
    {
        const uint64_t value = *reinterpret_cast<volatile uint64_t *>(base + offset);
        __asm__ volatile("dmb sy" ::: "memory");
        return value;
    }
    void write32(size_t offset, uint32_t value)
    {
        *reinterpret_cast<volatile uint32_t *>(base + offset) = value;
        __asm__ volatile("dsb sy" ::: "memory");
    }
    void write64(size_t offset, uint64_t value)
    {
        *reinterpret_cast<volatile uint64_t *>(base + offset) = value;
        __asm__ volatile("dsb sy" ::: "memory");
    }
    void delay() { IODelay(1); }
};

static IOBufferMemoryDescriptor *arenaMemory, *tableMemory, *gpuTableMemory;
static FairladyGmuServiceMemory serviceMemory;
static uint64_t *gpuTables;
static uint64_t gpuTablePhysical, serviceArenaPhysical;
static ArmSmmu4KResult gpuTableResult;
static size_t serviceArenaBytes;
static IOBufferMemoryDescriptor *gpuLowerMemory;
static uint64_t gpuLowerPhysical;
static ArmSmmu4KResult gpuLowerResult;
static bool gpuTablesActive;
static unsigned gpuInputBits;
static FairladyGpuVm gpuVm;
static FairladyGpuTaskImport surfaceImports[gpuVmSlots];
static FairladyGpuOwnedBuffer ownedBuffers[gpuVmSlots];
static IOBufferMemoryDescriptor *gpuBoMemory;
static ArmSmmu4KRange gpuUpperRanges[gmuServiceCapacity];
static unsigned gpuUpperCount;
static FairladyGpuBootMemory gpuActiveMemory;
static FairladyGmuTranslationReport gpuLpacTranslation;
static unsigned gpuLpacReportReady;
static uint64_t gmuTablePhysical;
static FairladyGpuHostReport hostReport;
static unsigned hostReportReady;
struct HostPort {
    uint64_t translate(uintptr_t address) { return gpuHostTranslation(address); }
};

static bool verifyHostBuffer(IOBufferMemoryDescriptor *memory, uint64_t physical, size_t bytes,
    unsigned region, bool uncached, FairladyGpuHostReport &state)
{
    state.region = region;
    HostPort port;
    const uintptr_t address = memory ? reinterpret_cast<uintptr_t>(memory->getBytesNoCopy()) : 0;
    return gpuVerifyHostRange(port, address, physical, bytes, uncached, state);
}

static bool publishHostReport(const FairladyGpuHostReport &state, bool passed)
{
    __atomic_store_n(&hostReportReady, 0U, __ATOMIC_RELEASE);
    hostReport = state;
    __atomic_store_n(&hostReportReady, 1U, __ATOMIC_RELEASE);
    return passed;
}

static bool verifyHostGraph()
{
    FairladyGpuHostReport state = {};
    state.stage = 2;
    const bool passed = verifyHostBuffer(arenaMemory, serviceArenaPhysical, serviceArenaBytes, 1, true, state) &&
        verifyHostBuffer(tableMemory, gmuTablePhysical, gmuServiceTablePages * 4096, 2, false, state) &&
        verifyHostBuffer(gpuTableMemory, gpuTablePhysical, gmuServiceTablePages * 4096, 3, false, state) &&
        verifyHostBuffer(gpuLowerMemory, gpuLowerPhysical, gpuVmTablePages * 4096, 4, false, state) &&
        verifyHostBuffer(gpuBoMemory, gpuVm.physical, gpuVmPoolPages * 4096, 5, true, state);
    return publishHostReport(state, passed);
}
struct SmmuWindow : Window {
    Window tbu;
    void write32(size_t offset, uint32_t value) { gpuMmioWrite32(base + offset, value); }
    void write64(size_t offset, uint64_t value) { gpuMmioWrite64(base + offset, value); }
    uint32_t tbuRead32(size_t offset) { return tbu.read32(offset); }
    uint64_t tbuRead64(size_t offset) { return tbu.read64(offset); }
    void tbuWrite32(size_t offset, uint32_t value) { gpuMmioWrite32(tbu.base + offset, value); }
    void tbuWrite64(size_t offset, uint64_t value) { gpuMmioWrite64(tbu.base + offset, value); }
};

static Window gpucc, gmu;
static SmmuWindow smmu;

static uint8_t *allocate(size_t bytes, IOBufferMemoryDescriptor **memory, uint64_t *physical, bool uncached = false)
{
    const IOOptionBits options = static_cast<IOOptionBits>(kIODirectionInOut) |
        static_cast<IOOptionBits>(kIOMemoryPhysicallyContiguous) |
        static_cast<IOOptionBits>(kIOMemoryMapperNone) |
        (uncached ? static_cast<IOOptionBits>(kIOMapInhibitCache) : 0);
    *memory = IOBufferMemoryDescriptor::inTaskWithOptions(kernel_task, options, bytes, 4096);
    if (!*memory || (*memory)->prepare() != kIOReturnSuccess) return nullptr;
    IOByteCount contiguous = 0;
    *physical = (*memory)->getPhysicalSegment(0, &contiguous, kIOMemoryMapperNone);
    uint8_t *buffer = static_cast<uint8_t *>((*memory)->getBytesNoCopy());
    if (!buffer || !*physical || (*physical & 4095) || contiguous < bytes ||
        *physical >= (UINT64_C(1) << 36) || bytes > (UINT64_C(1) << 36) - *physical) return nullptr;
    if (uncached) {
        if (!gmuZeroHostMemory(buffer, bytes)) return nullptr;
    } else {
        bzero(buffer, bytes);
    }
    return buffer;
}

static void publish(void *buffer, size_t bytes)
{
    uint64_t cacheType = 0;
    __asm__ volatile("mrs %0, ctr_el0" : "=r"(cacheType));
    const uintptr_t line = uintptr_t(4) << ((cacheType >> 16) & 15u);
    const uintptr_t start = reinterpret_cast<uintptr_t>(buffer);
    for (uintptr_t address = start & ~(line - 1); address < start + bytes; address += line)
        __asm__ volatile("dc cvac, %0" :: "r"(address) : "memory");
    __asm__ volatile("dsb sy" ::: "memory");
}
}

IOReturn FairladyGmuMemoryTest(FairladyGmuMemoryReport *report)
{
    if (!report) return kIOReturnBadArgument;
    *report = {};
    report->status = kIOReturnNotReady;
    report->phase = 1;
    const FairladyGpuFirmware *image = nullptr;
    for (size_t index = 0; index < fairlady_gpu_firmware_count; index++)
        if (!strcmp(fairlady_gpu_firmware[index].name, "gen80200_gmu.bin")) image = &fairlady_gpu_firmware[index];
    if (!image) return report->status = kIOReturnNotFound;
    report->detail = uint32_t(gmuMemoryPlan(image->data, image->bytes, &report->plan));
    if (report->detail) return report->status = kIOReturnBadArgument;
    if (!gmuAddHfiMemory(&report->plan, &report->hfi)) return report->status = kIOReturnBadArgument;
    if (!gmuAddServiceMemory(&report->plan, &report->services)) return report->status = kIOReturnBadArgument;
    report->phase = 2;
    uint8_t *arena = allocate(report->plan.bytes, &arenaMemory, &report->arenaPhysical, true);
    uint8_t *tableBytes = allocate(gmuServiceTablePages * 4096, &tableMemory, &report->tablePhysical);
    uint8_t *gpuTableBytes = allocate(gmuServiceTablePages * 4096, &gpuTableMemory, &gpuTablePhysical);
    if (!arena || !tableBytes || !gpuTableBytes) return report->status = kIOReturnNoMemory;
    if (!gmuCopyDdr(image->data, image->bytes, report->plan, arena, report->plan.bytes))
        return report->status = kIOReturnError;
    if (!gmuInitializeHfi(arena + report->hfi.hfiOffset, 4 * 4096, report->hfi.hfiAddress))
        return report->status = kIOReturnBadArgument;
    if (!gmuInitializeBootMemory(arena, report->plan.bytes, report->hfi))
        return report->status = kIOReturnBadArgument;
    FairladyGpuHostReport host = {};
    host.stage = 1;
    const bool visible = verifyHostBuffer(arenaMemory, report->arenaPhysical, report->plan.bytes, 1, true, host);
    publishHostReport(host, visible);
    if (!visible) { report->detail = 171; return report->status = kIOReturnNotReady; }
    report->hostUncached = 1;
    ArmSmmu4KRange ranges[24] = {};
    for (uint32_t index = 0; index < report->plan.count; index++) {
        const auto &region = report->plan.regions[index];
        unsigned permissions = gmuMemoryPermissions(region.address), writeback = 1;
        for (unsigned pool = 0; pool < gmuServicePoolCount; pool++) {
            if (report->services.pools[pool].address == region.address) {
                permissions = gmuServicePermissions(pool);
                writeback = 0;
            }
        }
        ranges[index] = { region.address, report->arenaPhysical + region.offset, region.bytes,
                         permissions, writeback, 3 };
    }
    ArmSmmu4KConfig config = {32, 36, report->tablePhysical, gmuServicePageBudget};
    ArmSmmu4KResult tables = {};
    report->detail = ArmSmmu4KBuild(&config, ranges, report->plan.count,
        reinterpret_cast<uint64_t *>(tableBytes), gmuServiceTablePages, &tables);
    if (report->detail) return report->status = kIOReturnError;
    report->tablePages = tables.table_pages;
    __asm__ volatile("dsb sy" ::: "memory");
    publish(tableBytes, tables.table_pages * 4096);
    report->phase = 3;
    if (!gpucc.map(0x03d90000, 0x9800) || !gmu.map(kGmuWindowBase, kGmuWindowBytes))
        return report->status = kIOReturnVMError;
    constexpr size_t resetOffset = 0x1f800u * 4u - 0x37000u;
    static_assert(resetOffset < kGmuWindowBytes, "CM3 reset inside GMU window");
    report->reset = gmu.read32(resetOffset);
    if (!(report->reset & 1u)) {
        gmu.write32(resetOffset, 1);
        report->reset = gmu.read32(resetOffset);
    }
    if (report->reset != 1) return report->status = kIOReturnNotReady;
    report->clock = gpucc.read32(0x7000);
    if (report->clock == 0xffffffffu) return report->status = kIOReturnNoDevice;
    gpucc.write32(0x7000, report->clock | 1u);
    for (unsigned poll = 0; poll < 1000; poll++) {
        report->clock = gpucc.read32(0x7000);
        if (!(report->clock & 0x80000000u)) break;
        IODelay(1);
    }
    if ((report->clock & 0x80000001u) != 1u) return report->status = kIOReturnTimeout;
    report->phase = 4;
    if (!smmu.map(0x03da0000, 0x40000)) return report->status = kIOReturnVMError;
    if ((smmu.read32(0x20) & (1u << 26)) && !smmu.tbu.map(0x03de8000, 0x1000))
        return report->status = kIOReturnVMError;
    report->detail = uint32_t(gmuTestTranslations(smmu, 0x40000, config, tables,
        ranges, report->plan.count, &report->translation, true));
    if (report->detail) return report->status = kIOReturnError;
    report->phase = 5;
    gpuInputBits = gmuGpuInputBits(report->translation.id2);
    if (!gpuInputBits) return report->status = kIOReturnUnsupported;
    report->detail = uint32_t(gmuPublishHfiRegisters(gmu, report->hfi));
    report->reset = gmu.read32(resetOffset);
    if (report->detail) return report->status = kIOReturnError;
    report->hfiConfigured = 1;
    serviceMemory = report->services;
    gmuTablePhysical = report->tablePhysical;
    serviceArenaPhysical = report->arenaPhysical;
    serviceArenaBytes = report->plan.bytes;
    gpuTables = reinterpret_cast<uint64_t *>(gpuTableBytes);
    return report->status = kIOReturnSuccess;
}

bool FairladyGmuGetHfi(const FairladyGmuMemoryReport &report, volatile uint32_t **words)
{
    if (!words || !arenaMemory || !report.hostUncached || report.status || !report.translation.attached ||
        report.hfi.hfiOffset > report.plan.bytes || report.plan.bytes - report.hfi.hfiOffset < 16384)
        return false;
    auto *buffer = static_cast<uint8_t *>(arenaMemory->getBytesNoCopy());
    if (!buffer) return false;
    *words = reinterpret_cast<volatile uint32_t *>(buffer + report.hfi.hfiOffset);
    return true;
}

bool FairladyGmuGetVrb(const FairladyGmuMemoryReport &report, volatile uint32_t **words)
{
    if (!words || !arenaMemory || !report.hostUncached || report.status || !report.translation.attached ||
        report.hfi.vrbOffset > report.plan.bytes || report.plan.bytes - report.hfi.vrbOffset < 4096)
        return false;
    auto *buffer = static_cast<uint8_t *>(arenaMemory->getBytesNoCopy());
    if (!buffer) return false;
    *words = reinterpret_cast<volatile uint32_t *>(buffer + report.hfi.vrbOffset);
    return true;
}

namespace {
struct ServiceBacking {
    bool commit(const FairladyGmuServiceMemory &memory, const FairladyGmuAllocation &entry)
    {
        if (!arenaMemory || !gpuTables || entry.offset > serviceArenaBytes ||
            entry.bytes > serviceArenaBytes - entry.offset) return false;
        if (!(entry.flags & 1U)) return true;
        if (gpuTablesActive) return false;
        if (!gmuBuildServiceGpuTables(memory, entry, serviceArenaPhysical, gpuTablePhysical,
            gpuTables, &gpuTableResult, true, gpuInputBits)) return false;
        publish(gpuTables, gpuTableResult.table_pages * 4096);
        return true;
    }
};
}

bool FairladyGmuServicesReady(const FairladyGmuMemoryReport &report)
{
    return !report.status && report.services.prepared && serviceMemory.prepared && gpuTables &&
        serviceArenaPhysical == report.arenaPhysical && serviceArenaBytes == report.plan.bytes &&
        report.translation.total == report.plan.bytes / 4096 &&
        report.translation.tested == report.translation.total;
}

int FairladyGmuAllocate(FairladyGmuMemRequest *request, FairladyGmuServiceReport *report, bool bootGpu)
{
    ServiceBacking backing;
    const int result = gmuServiceAllocate(backing, serviceMemory, request, bootGpu);
    report->allocations = serviceMemory.count;
    report->bytes = serviceMemory.bytes;
    return result;
}

namespace {
static bool gpuOwnBuffer(unsigned handle, uint32_t bytes, bool readonly, FairladyGpuBuffer *buffer,
    const FairladyGpuFirmware *image = nullptr, bool privileged = true)
{
    FairladyGmuMemRequest request = {0, readonly ? 0x301U : privileged ? 0x307U : 0x305U, 0, 0, handle, 0, bytes, 0};
    FairladyGmuServiceReport report = {};
    if (FairladyGmuAllocate(&request, &report, true) || !request.gpuAddress) return false;
    for (unsigned index = 0; index < serviceMemory.count; index++) {
        auto &entry = serviceMemory.entries[index];
        if (entry.handle != handle || entry.kind != 0) continue;
        if (entry.offset > serviceArenaBytes || entry.bytes > serviceArenaBytes - entry.offset) return false;
        auto *arena = static_cast<uint8_t *>(arenaMemory->getBytesNoCopy());
        if (!arena) return false;
        buffer->address = entry.gpuAddress; buffer->bytes = entry.bytes;
        buffer->host = reinterpret_cast<volatile uint32_t *>(arena + entry.offset);
        if (image) {
            if (image->bytes < 8 || (image->bytes & 3U) || image->bytes - 4 != bytes ||
                !gmuCopyHostMemory(arena + entry.offset, image->data + 4, bytes)) return false;
            entry.executable = true;
        }
        return true;
    }
    return false;
}
}

bool FairladyGpuPrepareMemory(FairladyGpuBootMemory *memory)
{
    if (!memory || memory->prepared || gpuTablesActive || !serviceMemory.prepared) return false;
    const FairladyGpuFirmware *sqe = nullptr, *aqe = nullptr;
    for (size_t index = 0; index < fairlady_gpu_firmware_count; index++) {
        const auto &image = fairlady_gpu_firmware[index];
        if (!__builtin_strcmp(image.name, "gen80200_sqe.fw")) { if (sqe) return false; sqe = &image; }
        if (!__builtin_strcmp(image.name, "gen80200_aqe.fw")) { if (aqe) return false; aqe = &image; }
    }
    if (!sqe || !aqe || sqe->bytes > 512 * 1024 || aqe->bytes > 512 * 1024 ||
        sqe->bytes < 8 || aqe->bytes < 8 || (sqe->bytes & 3U) || (aqe->bytes & 3U)) return false;
    if (!gpuOwnBuffer(0xf0000000U, uint32_t(sqe->bytes - 4), true, &memory->sqe, sqe) ||
        !gpuOwnBuffer(0xf0000001U, uint32_t(aqe->bytes - 4), true, &memory->aqe, aqe) ||
        !gpuOwnBuffer(0xf0000002U, 4096, false, &memory->pwrup) ||
        !gpuOwnBuffer(0xf0000003U, 4096, false, &memory->fence) ||
        !gpuOwnBuffer(0xf0000004U, 16384, false, &memory->ring, nullptr, false) ||
        !gpuOwnBuffer(0xf0000005U, 4096, false, &memory->memptrs, nullptr, false)) return false;
    const uint64_t ringAddress = (memory->ring.address + 8191U) & ~UINT64_C(8191);
    const uint32_t ringOffset = uint32_t(ringAddress - memory->ring.address);
    if (ringOffset > memory->ring.bytes || memory->ring.bytes - ringOffset < 12288) return false;
    memory->ring.host += ringOffset / 4;
    memory->ring.address = ringAddress;
    memory->ring.bytes = 8192;
    uint8_t *lower = allocate(gpuVmTablePages * 4096, &gpuLowerMemory, &gpuLowerPhysical);
    uint8_t *pool = allocate(gpuVmPoolPages * 4096, &gpuBoMemory, &gpuVm.physical, true);
    if (!lower || !pool || gpuInputBits != 39) return false;
    gpuVm.host = reinterpret_cast<volatile uint32_t *>(pool);
    gpuVm.arena = {{gpuInputBits, 36, gpuLowerPhysical, gpuVmLeafBudget}, gpuVmAddress, gpuVmBytes, 0,
        reinterpret_cast<volatile uint64_t *>(lower), gpuVmTablePages, nullptr, 0};
    if (ArmSmmu4KLivePrepare(&gpuVm.arena, &gpuVm.live) != ArmSmmu4KSuccess ||
        gpuVm.live.tables.table_pages != gpuVmTablePages || !gpuVmAudit(gpuVm)) return false;
    gpuLowerResult = gpuVm.live.tables;
    publish(lower, gpuVmTablePages * 4096);
    const FairladyGmuAllocation unused = {};
    if (!gmuBuildServiceGpuTables(serviceMemory, unused, serviceArenaPhysical, gpuTablePhysical,
        gpuTables, &gpuTableResult, false, gpuInputBits)) return false;
    publish(gpuTables, gpuTableResult.table_pages * 4096);
    if (!verifyHostGraph()) return false;
    memory->prepared = 1;
    return true;
}

bool FairladyGpuActivateMemory(FairladyGpuBootMemory *memory)
{
    if (!memory || !memory->prepared || gpuTablesActive || serviceMemory.count > gmuServiceCapacity ||
        !smmu.base || !smmu.tbu.base || !gpuInputBits ||
        gpuInputBits != gmuGpuInputBits(smmu.read32(0x28)) ||
        !gpuGxCollapsed(gmu.read32(gpuGfxPowerClockStatus * 4 - 0x37000))) return false;
    ArmSmmu4KRange ranges[gmuServiceCapacity] = {};
    unsigned count = 0;
    for (unsigned index = 0; index < serviceMemory.count; index++) {
        const auto &entry = serviceMemory.entries[index];
        if (!(entry.flags & 1U)) continue;
        const unsigned permissions = ArmSmmu4KRead |
            ((entry.flags & 2U) ? unsigned(ArmSmmu4KPrivileged) : 0U) |
            ((entry.flags & 4U) ? unsigned(ArmSmmu4KWrite) : 0U) |
            (entry.executable ? unsigned(ArmSmmu4KExecute) : 0U);
        const uint64_t address = gmuGpuTableAddress(entry.gpuAddress);
        if (!address || entry.bytes > gmuGpuGlobalBytes - (entry.gpuAddress - gmuGpuGlobalBase)) return false;
        ranges[count++] = {address, serviceArenaPhysical + entry.offset, entry.bytes, permissions, 0, 3};
    }
    for (unsigned index = 1; index < count; index++) {
        const auto range = ranges[index];
        unsigned slot = index;
        while (slot && ranges[slot - 1].iova > range.iova) { ranges[slot] = ranges[slot - 1]; slot--; }
        ranges[slot] = range;
    }
    gpuUpperCount = count;
    for (unsigned index = 0; index < count; index++) gpuUpperRanges[index] = ranges[index];
    const ArmSmmu4KConfig config = {gpuInputBits, 36, gpuTablePhysical, gmuServicePageBudget};
    if (!gpuLowerMemory || !gpuLowerPhysical || !gpuTableResult.upper_region) return false;
    const ArmSmmu4KConfig lower = {gpuInputBits, 36, gpuLowerPhysical, gmuServicePageBudget};
    gpuTablesActive = true;
    memory->frozen = 1;
    if (gmuTestTranslations(smmu, 0x40000, config, gpuTableResult, ranges, count,
        &memory->translation, true, 0, 0, &lower, &gpuLowerResult)) return false;
    const int result = gmuTestTranslations(smmu, 0x40000, config, gpuTableResult, ranges, count,
        &memory->lpac, true, 1, 1, &lower, &gpuLowerResult);
    gpuLpacTranslation = memory->lpac;
    __atomic_store_n(&gpuLpacReportReady, 1U, __ATOMIC_RELEASE);
    if (!result) gpuActiveMemory = *memory;
    return !result;
}

namespace {
static bool vmOwnedRoute(unsigned bank)
{
    const auto &translation = bank ? gpuActiveMemory.lpac : gpuActiveMemory.translation;
    if (!translation.attached || translation.bank != bank || translation.result) return false;
    const unsigned slots = smmu.read32(0x20) & 255U;
    unsigned found = 0;
    for (unsigned slot = 0; slot < slots; slot++) {
        const uint32_t match = smmu.read32(0x800 + slot * 4);
        const uint32_t route = smmu.read32(0xc00 + slot * 4);
        if (!(match & 0x80000000U)) continue;
        const unsigned mask = (match >> 16) & 0x7fffU;
        if (!((match ^ bank) & 0x7fffU & ~mask)) {
            if (match != (0x80000000U | bank) || route != gpuSmmuRoute(bank) ||
                slot != translation.ecats.slot) return false;
            found++;
        } else if (!(route & (3U << 16)) && (route & 255U) == bank) return false;
    }
    return found == 1;
}

struct VmPort {
    FairladyQtb500State halt = {};
    bool idle()
    {
        return gpuTablesActive && gpuActiveMemory.frozen &&
            gmu.read32(0x1f800U * 4 - 0x37000) == 0 &&
            !(gmu.read32(0x23b0cU * 4 - 0x37000) & (1U << 23));
    }
    bool observe()
    {
        const auto &primary = gpuActiveMemory.translation;
        if (!idle() || smmu.read32(0x20) != primary.id0 || smmu.read32(0x24) != primary.id1 ||
            smmu.read32(0x28) != primary.id2 || smmu.read32(0) != primary.scr0) return false;
        const size_t stride = size_t(1) << ((primary.id1 >> 31) ? 16 : 12);
        const size_t pages = size_t(1) << (((primary.id1 >> 28) & 7U) + 1);
        const ArmSmmu4KConfig upper = {gpuInputBits, 36, gpuTablePhysical, gmuServicePageBudget};
        for (unsigned bank = 0; bank < 2; bank++) {
            if (!vmOwnedRoute(bank)) return false;
            const size_t context = size_t(bank ? gpuActiveMemory.lpac.context : primary.context);
            if (context != (pages + bank) * stride) return false;
            const ArmSmmu4KContextConfig config = {&gpuVm.arena.config, &upper,
                &gpuVm.live.tables, &gpuTableResult, primary.id0, primary.id2, 0x100U + bank, 1, 0, 1};
            ArmSmmu4KContextImage image = {};
            if (ArmSmmu4KEncodeContext(&config, &image) != ArmSmmu4KSuccess) return false;
            image.sctlr &= ~(1U << 6);
            if (((smmu.read32(context) ^ image.sctlr) & ~0x1000U) ||
                smmu.read32(context + 4) != 0x32b || smmu.read64(context + 0x20) != image.ttbr0 ||
                smmu.read64(context + 0x28) != image.ttbr1 || smmu.read32(context + 0x30) != image.tcr ||
                ((smmu.read32(context + 0x10) ^ image.tcr2) & ~0x60U) ||
                smmu.read32(context + 0x38) != image.mair0 || smmu.read32(context + 0x3c) != image.mair1 ||
                smmu.read32(stride + bank * 4) != image.cbar ||
                smmu.read32(stride + 0x800 + bank * 4) != image.cba2r ||
                (smmu.read32(context + 0x58) & 0xc00001feU)) return false;
        }
        return true;
    }
    static int readDescriptor(void *, uint64_t physical, uint64_t *value)
    {
        if (!value || physical < gpuTablePhysical || (physical & 7U) ||
            physical - gpuTablePhysical >= gmuServiceTablePages * UINT64_C(4096)) return 1;
        *value = reinterpret_cast<volatile uint64_t *>(gpuTables)[(physical - gpuTablePhysical) / 8];
        return 0;
    }
    bool auditUpper()
    {
        unsigned char visited[gmuServiceTablePages] = {};
        const ArmSmmu4KTableIo io = {nullptr, readDescriptor};
        const ArmSmmu4KAuditRegion region = {gpuUpperRanges, gpuUpperCount, gmuServiceTablePages,
            gmuServiceTablePages * 512, visited, sizeof(visited)};
        const ArmSmmu4KConfig config = {gpuInputBits, 36, gpuTablePhysical, gmuServicePageBudget};
        ArmSmmu4KTableAuditResult result = {};
        return ArmSmmu4KAuditTables(&io, &config, &gpuTableResult, &region,
            gpuTablePhysical, &result) == ArmSmmu4KSuccess;
    }
    bool hold()
    {
        halt.routeRestored = halt.tbuRestored = 1;
        halt.originalFence = smmu.tbuRead64(0x410);
        if ((halt.originalFence & 1U) || (smmu.tbuRead64(0x418) & 1U) || smmu.tbuRead64(0x448)) return false;
        for (unsigned index = 0; index < 3; index++) halt.originalInput[index] = smmu.tbuRead64(0x430 + index * 8);
        halt.tbuChanged = 1;
        halt.tbuRestored = 0;
        smmu.tbuWrite64(0x410, halt.originalFence | 1U);
        for (unsigned poll = 0; poll < 1000; poll++) {
            if (smmu.tbuRead64(0x418) & 1U) return smmu.tbuRead64(0x410) == (halt.originalFence | 1U);
            smmu.delay();
        }
        return false;
    }
    bool publish(volatile uint64_t *page)
    {
        ::publish(const_cast<uint64_t *>(page), 4096);
        return true;
    }
    bool sync(unsigned bank)
    {
        return bank < 2 && gmuTestTlbSync(smmu, size_t(bank ? gpuActiveMemory.lpac.context :
            gpuActiveMemory.translation.context));
    }
    void blockOwned()
    {
        for (unsigned bank = 0; bank < 2; bank++) if (vmOwnedRoute(bank)) {
            const auto &translation = bank ? gpuActiveMemory.lpac : gpuActiveMemory.translation;
            smmu.write32(0xc00 + translation.ecats.slot * 4, gpuSmmuBlockedRoute);
        }
    }
    bool resume() { return !halt.tbuChanged || qcomQtb500Finish(smmu, &halt); }
};
}

namespace {
struct OwnedPort {
    void *create(uint64_t bytes)
    {
        const IOOptionBits options = static_cast<IOOptionBits>(kIODirectionInOut) |
            static_cast<IOOptionBits>(kIOMemoryPhysicallyContiguous) |
            static_cast<IOOptionBits>(kIOMemoryMapperNone) | static_cast<IOOptionBits>(kIOMapInhibitCache);
        return IOBufferMemoryDescriptor::inTaskWithOptions(kernel_task, options, bytes, 4096);
    }
    bool prepare(void *descriptor) { return static_cast<IOBufferMemoryDescriptor *>(descriptor)->prepare() == kIOReturnSuccess; }
    bool complete(void *descriptor) { return static_cast<IOBufferMemoryDescriptor *>(descriptor)->complete() == kIOReturnSuccess; }
    void release(void *descriptor) { static_cast<IOBufferMemoryDescriptor *>(descriptor)->release(); }
    bool describe(FairladyGpuOwnedBuffer &state)
    {
        auto *descriptor = static_cast<IOBufferMemoryDescriptor *>(state.descriptor);
        IOByteCount length = 0;
        state.physical = descriptor->getPhysicalSegment(0, &length, kIOMemoryMapperNone);
        state.host = static_cast<volatile uint32_t *>(descriptor->getBytesNoCopy());
        return length >= state.bytes && descriptor->getLength() == state.bytes;
    }
    bool verify(const FairladyGpuOwnedBuffer &state)
    {
        FairladyGpuHostReport report = {};
        return verifyHostBuffer(static_cast<IOBufferMemoryDescriptor *>(state.descriptor), state.physical,
            state.bytes, 6, true, report);
    }
    void barrier() { __asm__ volatile("dsb sy" ::: "memory"); }
    void *map(void *descriptor, uint64_t *address)
    {
        auto *mapping = static_cast<IOBufferMemoryDescriptor *>(descriptor)->createMappingInTask(current_task(), 0,
            kIOMapAnywhere | kIOMapReadOnly | kIOMapInhibitCache);
        if (mapping && mapping->getSize() != static_cast<IOBufferMemoryDescriptor *>(descriptor)->getLength()) {
            mapping->release(); return nullptr;
        }
        if (mapping) *address = mapping->getAddress();
        return mapping;
    }
    void unmap(void *mapping) { static_cast<IOMemoryMap *>(mapping)->release(); }
};
}

uint32_t FairladyGpuBoAllocate(unsigned pages) { return gpuVmAllocate(gpuVm, pages); }
bool FairladyGpuVmHealthy() { return gpuVm.live.prepared && !gpuVm.poisoned && !gpuVm.live.poisoned; }

bool FairladyGpuNativeAvailable()
{
    return gpuNativeVmAvailable(gpuVm);
}

bool FairladyGpuNativeActivate(bool active)
{
    VmPort port;
    return gpuNativeVmActivate(port, gpuVm, active);
}

int FairladyGpuNativeMap(uint32_t handle, uint64_t address, const uint64_t *physical,
    unsigned pages, unsigned permissions, unsigned shareability, bool map)
{
    VmPort port;
    return gpuNativeVmChange(port, gpuVm, handle, address, physical, pages, permissions, shareability, map);
}
bool FairladyGpuBoFree(uint32_t handle)
{
    auto *object = gpuVmFind(gpuVm, handle);
    if (!object || gpuVm.poisoned || object->references || object->mapped) return false;
    OwnedPort ownedPort;
    if (object->owned && !gpuOwnedRelease(ownedPort, ownedBuffers[object - gpuVm.objects])) {
        gpuVm.poisoned = 1; return false;
    }
    if (object->external[0] && !object->owned && !object->scanout && FairladyGpuTaskImportUnbind(surfaceImports[object - gpuVm.objects])) {
        gpuVm.poisoned = 1;
        return false;
    }
    return gpuVmFree(gpuVm, handle);
}
bool FairladyGpuBoReference(uint32_t handle, bool acquire)
{
    auto *object = gpuVmFind(gpuVm, handle);
    if (!object || !gpuVmReference(gpuVm, handle, acquire)) return false;
    if (acquire) object->readStamp = 0;
    if (object->external[0] && !object->owned && !object->scanout) {
        auto &imported = surfaceImports[object - gpuVm.objects];
        const IOReturn status = acquire ? FairladyGpuTaskImportAcquire(imported) :
            FairladyGpuTaskImportRetire(imported, true);
        if (status) { gpuVm.poisoned = 1; return false; }
    }
    return true;
}
bool FairladyGpuBoImported(uint32_t handle)
{
    const auto *object = gpuVmFind(gpuVm, handle);
    return object && object->external[0] && !object->owned && !object->scanout;
}
IOReturn FairladyGpuBoImport(const FgpuImport &request, uint32_t *handle)
{
    if (!handle || request.version != FGPU_ABI || request.width != 32 || request.height != 32 ||
        request.rowBytes != 128 || request.pixelFormat != FGPU_BGRA8888 ||
        request.reserved[0] || request.reserved[1]) return kIOReturnBadArgument;
    *handle = 0;
    const uint32_t allocated = gpuVmAllocate(gpuVm, 4);
    auto *object = gpuVmFind(gpuVm, allocated);
    if (!object) return kIOReturnNoResources;
    auto &imported = surfaceImports[object - gpuVm.objects];
    const IOReturn status = FairladyGpuTaskImportBind(imported, current_task(), request.address,
        request.bytes, 36, request.initialColor);
    if (status) {
        if (imported.quarantined || !gpuVmFree(gpuVm, allocated)) gpuVm.poisoned = 1;
        return status;
    }
    for (unsigned index = 0; index < 4; index++) object->external[index] = imported.physical[index];
    *handle = allocated;
    return kIOReturnSuccess;
}
bool FairladyGpuSurfaceSync(uint32_t handle)
{
    const auto *object = gpuVmFind(gpuVm, handle);
    return object && object->external[0] && !gpuVm.poisoned &&
        FairladyGpuTaskImportSync(surfaceImports[object - gpuVm.objects]);
}
bool FairladyGpuSurfaceLedger(uint32_t handle, uint32_t color, uint32_t stamp)
{
    return FairladyGpuSurfacePatternLedger(handle, fgpuUniformPattern(color), stamp);
}

bool FairladyGpuSurfacePatternLedger(uint32_t handle, const FgpuPattern &pattern, uint32_t stamp)
{
    const auto *object = gpuVmFind(gpuVm, handle);
    if (!object || !object->external[0] || gpuVm.poisoned ||
        !FairladyGpuTaskImportPatternLedger(surfaceImports[object - gpuVm.objects], pattern)) return false;
    const volatile uint32_t *privateWords = gpuVm.host + object->first * 1024;
    for (unsigned index = 0; index < 4096; index++)
        if (privateWords[index] != (index == 2048 ? stamp : 0)) return false;
    return true;
}
int FairladyGpuBoMap(uint32_t handle, bool map)
{
    VmPort port;
    return gpuVmChange(port, gpuVm, handle, map);
}
bool FairladyGpuBoView(uint32_t handle, FairladyGpuBootMemory *memory, uint64_t *physical)
{
    const auto *object = gpuVmFind(gpuVm, handle);
    if (!object || !memory || !physical || gpuVm.poisoned || object->pages != 4) return false;
    *memory = gpuActiveMemory;
    volatile uint32_t *privateWords = gpuVm.host + object->first * 1024;
    if (object->external[0]) {
        const auto &imported = surfaceImports[object - gpuVm.objects];
        if (!imported.descriptor || !imported.prepared || imported.quarantined) return false;
        memory->ring = {gpuVmAddress, 8192, imported.aliases[0]};
        memory->memptrs = {gpuVmAddress + 16384, 4096, privateWords + 2048};
        *physical = object->external[0];
    } else {
        memory->ring = {gpuVmAddress, 8192, privateWords};
        memory->memptrs = {gpuVmAddress + 8192, 4096, privateWords + 2048};
        *physical = gpuVm.physical + object->first * UINT64_C(4096);
    }
    return true;
}
bool FairladyGpuVmReleased()
{
    if (gpuVm.poisoned || gpuVm.mappedHandle || gpuVm.allocated || !gpuVmAudit(gpuVm) ||
        gpuVm.live.generation != 4 || gpuVm.syncs != 8) return false;
    for (const auto &object : gpuVm.objects) if (object.handle || object.references || object.mapped) return false;
    return true;
}

IOReturn FairladyGpuResourceCreate(const FgpuResourceCreate &request, uint32_t *handle)
{
    if (!handle || request.version != FGPU_ABI || request.reserved ||
        !fgpuLayoutValid(&request.layout, request.kind) ||
        (request.kind == FGPU_RESOURCE_BO ? request.address != 0 :
            !request.address || (request.address & 4095) || request.address > UINT64_MAX - request.layout.bytes))
        return kIOReturnBadArgument;
    *handle = 0;
    if (gpuVm.mappedHandle) return kIOReturnBusy;
    const uint32_t allocated = gpuVmAllocate(gpuVm, 4);
    auto *object = gpuVmFind(gpuVm, allocated);
    if (!object) return kIOReturnNoResources;
    object->generic = 1; object->layout = request.layout; object->initialColor = request.initialColor;
    object->address = gpuVmAddress + (object - gpuVm.objects) * gpuVmStride;
    if (request.kind == FGPU_RESOURCE_SURFACE) {
        auto &imported = surfaceImports[object - gpuVm.objects];
        const IOReturn status = FairladyGpuTaskImportBind(imported, current_task(), request.address,
            request.layout.bytes, 36, request.initialColor, &request.layout);
        if (status) {
            if (imported.quarantined || !gpuVmFree(gpuVm, allocated)) gpuVm.poisoned = 1;
            return status;
        }
        for (unsigned index = 0; index < imported.pages; index++) object->external[index] = imported.physical[index];
    } else {
        object->owned = 1;
        auto &owned = ownedBuffers[object - gpuVm.objects];
        OwnedPort port;
        if (!gpuOwnedCreate(port, owned, request.layout.bytes, request.initialColor)) {
            if (owned.quarantined || !gpuVmFree(gpuVm, allocated)) gpuVm.poisoned = 1;
            return gpuVm.poisoned ? kIOReturnError : kIOReturnNoMemory;
        }
        for (unsigned index = 0; index < request.layout.bytes / 4096; index++)
            object->external[index] = owned.physical + index * UINT64_C(4096);
    }
    if (FairladyGpuBoMap(allocated, true)) {
        if (!gpuVm.poisoned && !FairladyGpuBoFree(allocated)) gpuVm.poisoned = 1;
        return kIOReturnError;
    }
    *handle = allocated;
    return kIOReturnSuccess;
}

bool FairladyGpuResourceView(uint32_t handle, FairladyGpuBootMemory *memory)
{
    const auto *object = gpuVmFind(gpuVm, handle);
    if (!object || !object->generic || !object->mapped || !memory || gpuVm.poisoned) return false;
    *memory = gpuActiveMemory;
    volatile uint32_t *words = gpuVm.host + object->first * 1024;
    const uint64_t fence = object->address + object->layout.bytes;
    memory->ring = {object->address, 8192, object->owned ? ownedBuffers[object - gpuVm.objects].host :
        surfaceImports[object - gpuVm.objects].aliases[0]};
    memory->memptrs = {fence, 4096, words + 2048};
    return true;
}

#include "GpuComposeMemory.h"

bool FairladyGpuResourceLedger(uint32_t handle, const FgpuFrame &frame, uint32_t stamp)
{
    const auto *object = gpuVmFind(gpuVm, handle);
    if (!object || !object->generic || !object->mapped || gpuVm.poisoned ||
        (frame.count && !fgpuFrameValid(&object->layout, &frame))) return false;
    if (object->source) return !stamp && gpuCompositionSourceValid(*object);
    if (object->composed) return gpuCompositionLedger(*object, stamp);
    const volatile uint32_t *privateWords = gpuVm.host + object->first * 1024;
    if (object->owned) {
        const auto &owned = ownedBuffers[object - gpuVm.objects];
        if (!owned.descriptor || !owned.prepared || owned.quarantined) return false;
        for (uint64_t word = 0; word < object->layout.bytes / 4; word++)
            if (owned.host[word] != fgpuFrameWord(&object->layout, &frame, object->initialColor, word)) return false;
    } else {
        auto &imported = surfaceImports[object - gpuVm.objects];
        if (!FairladyGpuTaskImportSync(imported) || !FairladyGpuTaskImportFrameLedger(imported, frame)) return false;
    }
    for (unsigned word = 0; word < 4096; word++)
        if (privateWords[word] != (word == 2048 ? stamp : 0)) return false;
    return true;
}

bool FairladyGpuResourceRead(uint32_t handle, const FgpuFrame &frame, uint32_t stamp,
    unsigned offset, unsigned count, uint32_t *output)
{
    auto *object = gpuVmFind(gpuVm, handle);
    if (!object || !object->generic || !object->mapped || gpuVm.poisoned || !output || !stamp ||
        !count || count > 1024 || offset > object->layout.bytes / 4 || count > object->layout.bytes / 4 - offset) return false;
    if (object->readStamp != stamp) {
        if (!FairladyGpuResourceLedger(handle, frame, stamp)) return false;
        object->readStamp = stamp;
    }
    if (!object->owned) {
        auto &imported = surfaceImports[object - gpuVm.objects];
        const unsigned first = offset / 1024, pages = (offset + count - 1) / 1024 - first + 1;
        if (!FairladyGpuTaskImportSyncRange(imported, first, pages)) return false;
    }
    for (unsigned index = 0; index < 1024; index++) {
        const unsigned word = offset + index;
        const uint32_t value = index >= count ? 0 : object->owned ?
            ownedBuffers[object - gpuVm.objects].host[word] :
            surfaceImports[object - gpuVm.objects].aliases[word / 1024][word % 1024];
        if (index < count && (object->composed ? !fgpuCompositePixelEqual(value, gpuCompositionWord(*object, word),
                fgpuPixelCoordinates(&object->layout, word, nullptr, nullptr) ? object->composition.count - 1 : 0) :
            value != fgpuFrameWord(&object->layout, &frame, object->initialColor, word))) return false;
        output[index] = value;
    }
    return true;
}

bool FairladyGpuResourceSnapshot(uint32_t handle, const FgpuFrame &frame, uint32_t stamp, uint32_t *output)
{
    const auto *object = gpuVmFind(gpuVm, handle);
    if (!object || !output || !FairladyGpuResourceLedger(handle, frame, stamp)) return false;
    for (unsigned vertical = 0; vertical < 32; vertical++)
        for (unsigned horizontal = 0; horizontal < 32; horizontal++) {
            const uint64_t word = object->layout.offset / 4 +
                uint64_t(vertical * object->layout.height / 32) * (object->layout.rowBytes / 4) +
                horizontal * object->layout.width / 32;
            output[vertical * 32 + horizontal] = object->owned ?
                ownedBuffers[object - gpuVm.objects].host[word] :
                surfaceImports[object - gpuVm.objects].aliases[word / 1024][word % 1024];
        }
    return true;
}

bool FairladyGpuResourceCpuMap(uint32_t handle, bool map, FgpuCpuMapping *output)
{
    const auto *object = gpuVmFind(gpuVm, handle);
    if (!object || !object->generic || !object->owned || !object->mapped || gpuVm.poisoned ||
        object->references || (map && !output)) return false;
    auto &owned = ownedBuffers[object - gpuVm.objects];
    OwnedPort port;
    if (!gpuOwnedMap(port, owned, map)) return false;
    if (map) *output = {owned.userAddress, owned.bytes};
    return true;
}

bool FairladyGpuScanoutEmpty()
{
    if (gpuVm.poisoned || gpuVm.allocated || gpuVm.mappedHandle || !gpuVmAudit(gpuVm)) return false;
    for (const auto &object : gpuVm.objects) if (object.handle || object.references || object.mapped) return false;
    return true;
}

IOReturn FairladyGpuScanoutBind(const FgpuLayout &layout, const uint64_t *pages,
    unsigned count, uint32_t *handle, bool readonly)
{
    if (!handle || !pages || !count || count + 1 > FGPU_MAX_RESOURCE_PAGES ||
        !fgpuLayoutValid(&layout, FGPU_RESOURCE_SURFACE) || layout.bytes != uint64_t(count + 1) * 4096)
        return kIOReturnBadArgument;
    *handle = 0;
    for (unsigned index = 0; index < count; index++) {
        if (!pages[index] || (pages[index] & 4095) || pages[index] >= (UINT64_C(1) << 36)) return kIOReturnBadArgument;
        if (!readonly) for (unsigned previous = 0; previous < index; previous++)
            if (pages[index] == pages[previous]) return kIOReturnBadArgument;
    }
    if (gpuVm.mappedHandle) return kIOReturnBusy;
    const uint32_t allocated = gpuVmAllocate(gpuVm, 4);
    auto *object = gpuVmFind(gpuVm, allocated);
    if (!object) return kIOReturnNoResources;
    object->generic = 1; object->scanout = readonly ? 2U : 1U; object->layout = layout;
    object->address = gpuVmAddress + (object - gpuVm.objects) * gpuVmStride;
    for (unsigned index = 0; index < count; index++) object->external[index] = pages[index];
    object->external[count] = gpuVm.physical + uint64_t(object->first) * 4096;
    if (FairladyGpuBoMap(allocated, true)) {
        if (!gpuVm.poisoned && !FairladyGpuBoFree(allocated)) gpuVm.poisoned = 1;
        return kIOReturnError;
    }
    *handle = allocated;
    return kIOReturnSuccess;
}

bool FairladyGpuScanoutResident()
{
    if (gpuVm.poisoned || gpuVm.live.poisoned || gpuVm.mappedHandle) return false;
    bool resident = false;
    for (const auto &object : gpuVm.objects) {
        if (!object.handle) continue;
        if (!object.scanout || !object.generic || !object.mapped || object.references) return false;
        resident = true;
    }
    return resident || FairladyGpuScanoutEmpty();
}

IOReturn FairladyGpuScanoutBindFrame(uint64_t bytes, const uint64_t *pages,
    unsigned count, uint32_t *handle, bool readonly)
{
    if (!handle || !pages || !count || count + 1 > gpuVmExternalPages ||
        bytes != uint64_t(count) * 4096 || bytes + 8192 > gpuVmStride) return kIOReturnBadArgument;
    *handle = 0;
    for (unsigned index = 0; index < count; index++) {
        if (!pages[index] || (pages[index] & 4095) || pages[index] >= (UINT64_C(1) << 36)) return kIOReturnBadArgument;
        if (!readonly && index && pages[index] != pages[0] + uint64_t(index) * 4096) return kIOReturnBadArgument;
    }
    if (gpuVm.mappedHandle) return kIOReturnBusy;
    const uint32_t allocated = gpuVmAllocate(gpuVm, 4, gpuVmStride);
    auto *object = gpuVmFind(gpuVm, allocated);
    if (!object) return kIOReturnNoResources;
    object->generic = 1; object->scanout = readonly ? 2U : 1U;
    object->scanoutBytes = bytes; object->layout.bytes = bytes + 4096;
    object->address = gpuVmAddress + (object - gpuVm.objects) * gpuVmStride;
    for (unsigned index = 0; index < count; index++) object->external[index] = pages[index];
    object->external[count] = gpuVm.physical + uint64_t(object->first) * 4096;
    if (FairladyGpuBoMap(allocated, true)) {
        if (!gpuVm.poisoned && !FairladyGpuBoFree(allocated)) gpuVm.poisoned = 1;
        return kIOReturnError;
    }
    *handle = allocated;
    return kIOReturnSuccess;
}

bool FairladyGpuScanoutRange(uint32_t handle, uint64_t offset, const FgpuLayout &layout, bool readonly)
{
    const auto *object = gpuVmFind(gpuVm, handle);
    return object && object->scanout == (readonly ? 2U : 1U) && object->scanoutBytes && object->mapped &&
        !gpuVm.poisoned && !(offset & 4095) && fgpuLayoutValid(&layout, FGPU_RESOURCE_SURFACE) &&
        layout.bytes >= 8192 && offset <= object->scanoutBytes &&
        layout.bytes - 4096 <= object->scanoutBytes - offset;
}

bool FairladyGpuScanoutView(uint32_t handle, FairladyGpuBootMemory *memory)
{
    const auto *object = gpuVmFind(gpuVm, handle);
    if (!object || !object->scanout || !object->mapped || !memory || gpuVm.poisoned) return false;
    *memory = gpuActiveMemory;
    memory->ring = {object->address, 8192, nullptr};
    memory->memptrs = {object->address + object->layout.bytes, 4096, gpuVm.host + object->first * 1024 + 2048};
    return true;
}

bool FairladyGpuScanoutLedger(uint32_t handle, uint32_t stamp)
{
    const auto *object = gpuVmFind(gpuVm, handle);
    if (!object || !object->scanout || !object->mapped || gpuVm.poisoned) return false;
    const volatile uint32_t *words = gpuVm.host + object->first * 1024;
    for (unsigned word = 0; word < 4096; word++)
        if (words[word] != (word == 2048 ? stamp : 0)) return false;
    return true;
}

bool FairladyGpuCommandArena(FairladyGpuBuffer *arena)
{
    if (!arena || !gpuTablesActive || !gpuActiveMemory.frozen || !gpuActiveMemory.ring.host) return false;
    for (unsigned index = 0; index < serviceMemory.count; index++) {
        const auto &entry = serviceMemory.entries[index];
        if (entry.handle == 0xf0000004U && !entry.kind && entry.flags == 0x305U && !entry.executable)
            return gpuCommandArenaSlice(gpuActiveMemory, entry.gpuAddress, entry.bytes, arena);
    }
    return false;
}

bool FairladyGpuMemoryFault(FairladyGpuBootMemory &memory, FairladyGpuExecReport *report)
{
    if (!report || !memory.translation.attached) return true;
    const size_t context = size_t(memory.translation.context);
    report->smmuFsr = smmu.read32(context + 0x58);
    const uint32_t high = smmu.read32(context + 0x64), low = smmu.read32(context + 0x60);
    const bool faulted = (report->smmuFsr & 0xc00001feU) != 0;
    if (faulted) report->smmuFar = (uint64_t(high) << 32) | low;
    return faulted;
}

bool FairladyGpuHostStatus(FairladyGpuHostReport *report)
{
    if (!report || !__atomic_load_n(&hostReportReady, __ATOMIC_ACQUIRE)) return false;
    *report = hostReport;
    return true;
}

bool FairladyGpuLpacStatus(FairladyGmuTranslationReport *report)
{
    if (!report || !__atomic_load_n(&gpuLpacReportReady, __ATOMIC_ACQUIRE)) return false;
    *report = gpuLpacTranslation;
    return true;
}

