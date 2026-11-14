#include "GmuMemory.h"
#include "GmuMemoryAccess.h"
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

static IOBufferMemoryDescriptor *arenaMemory, *tableMemory;
struct SmmuWindow : Window {
    Window tbu;
    uint32_t tbuRead32(size_t offset) { return tbu.read32(offset); }
    uint64_t tbuRead64(size_t offset) { return tbu.read64(offset); }
    void tbuWrite32(size_t offset, uint32_t value) { tbu.write32(offset, value); }
    void tbuWrite64(size_t offset, uint64_t value) { tbu.write64(offset, value); }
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
    report->phase = 2;
    uint8_t *arena = allocate(report->plan.bytes, &arenaMemory, &report->arenaPhysical, true);
    uint8_t *tableBytes = allocate(16 * 4096, &tableMemory, &report->tablePhysical);
    if (!arena || !tableBytes) return report->status = kIOReturnNoMemory;
    if (!gmuCopyDdr(image->data, image->bytes, report->plan, arena, report->plan.bytes))
        return report->status = kIOReturnError;
    if (!gmuInitializeHfi(arena + report->hfi.hfiOffset, 4 * 4096, report->hfi.hfiAddress))
        return report->status = kIOReturnBadArgument;
    if (!gmuInitializeBootMemory(arena, report->plan.bytes, report->hfi))
        return report->status = kIOReturnBadArgument;
    report->hostUncached = 1;
    ArmSmmu4KRange ranges[16] = {};
    for (uint32_t index = 0; index < report->plan.count; index++) {
        const auto &region = report->plan.regions[index];
        const unsigned permissions = gmuMemoryPermissions(region.address);
        ranges[index] = { region.address, report->arenaPhysical + region.offset, region.bytes,
                         permissions, 1, 3 };
    }
    ArmSmmu4KConfig config = {32, 36, report->tablePhysical, 1024};
    ArmSmmu4KResult tables = {};
    report->detail = ArmSmmu4KBuild(&config, ranges, report->plan.count,
        reinterpret_cast<uint64_t *>(tableBytes), 16, &tables);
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
    report->detail = uint32_t(gmuPublishHfiRegisters(gmu, report->hfi));
    report->reset = gmu.read32(resetOffset);
    if (report->detail) return report->status = kIOReturnError;
    report->hfiConfigured = 1;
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
