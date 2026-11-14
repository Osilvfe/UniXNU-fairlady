#include "GmuBoot.h"
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IOLib.h>
#include "fairlady/FairladyGpuPreflight.h"

extern "C" {
extern const FairladyGpuFirmware fairlady_gpu_firmware[];
extern const size_t fairlady_gpu_firmware_count;
}

namespace {
struct Window {
    IOMemoryMap *mapping = nullptr;
    uintptr_t base = 0;
    bool map(uint64_t physical, size_t bytes)
    {
        IODeviceMemory *memory = IODeviceMemory::withRange(physical, bytes);
        if (!memory) return false;
        mapping = memory->map(kIOMapAnywhere | kIOMapInhibitCache);
        memory->release();
        base = mapping ? uintptr_t(mapping->getVirtualAddress()) : 0;
        return base != 0;
    }
    uint32_t read(unsigned offset)
    {
        uint32_t value = *reinterpret_cast<volatile uint32_t *>(base + offset);
        __asm__ volatile("dmb sy" ::: "memory");
        return value;
    }
    void write(unsigned offset, uint32_t value)
    {
        *reinterpret_cast<volatile uint32_t *>(base + offset) = value;
        __asm__ volatile("dsb sy" ::: "memory");
    }
};

struct Port {
    Window gmu, gpu, gic, smmu, database;
    FairladyGmuHfiTables tables = {};
    uint32_t databaseOffset = 0, databaseValue = 0;
    unsigned context = 0;
    volatile uint32_t *hfi = nullptr;
    volatile uint32_t *vrb = nullptr;
    int allocate(FairladyGmuMemRequest &request, FairladyGmuServiceReport &report)
        { return FairladyGmuAllocate(&request, &report); }
    bool scaleGmu(unsigned level) { return level == 1; }
    uint32_t vrbRead(unsigned index) { uint32_t value = vrb[index]; fence(); return value; }
    void vrbWrite(unsigned index, uint32_t value) { vrb[index] = value; fence(); }
    bool prepareContext(FairladyGmuBootReport &state)
    {
        state.address = 0x3d9e21c;
        state.value = read(0x27887);
        if ((state.value & 15U) != (read(0x27887) & 15U)) {
            state.context.result = 1;
            state.replyData = 1;
            return false;
        }
        const FairladyGpuFirmware *image = nullptr;
        for (size_t index = 0; index < fairlady_gpu_firmware_count; index++) {
            const auto &candidate = fairlady_gpu_firmware[index];
            if (candidate.name && __builtin_strcmp(candidate.name, "gen80200_sqe.fw") == 0) {
                if (image) { state.replyData = 11; return false; }
                image = &candidate;
            }
        }
        if (!image || gmuPrepareContext(image->data, image->bytes, state.value, &state.context) ||
            !gmuPublishContext(*this, state.context)) {
            state.replyData = image ? uint32_t(state.context.result) : 2;
            return false;
        }
        return true;
    }
    uint32_t databaseRead(unsigned offset)
    {
        databaseOffset = offset;
        return databaseValue = database.read(offset);
    }
    bool prepareTables(FairladyGmuBootReport &state)
    {
        if (gmuBuildHfiTables(*this, &tables)) return true;
        state.address = 0x81c60000U + databaseOffset;
        state.value = databaseValue;
        return false;
    }
    uint32_t read(unsigned word)
    {
        if (word >= 0xdc00 && word < (0x37000 + 0x68000) / 4) return gmu.read(word * 4 - 0x37000);
        if (word < 0x4000) return gpu.read(word * 4);
        return 0xffffffffU;
    }
    void write(unsigned word, uint32_t value)
    {
        if (word >= 0xdc00 && word < (0x37000 + 0x68000) / 4) gmu.write(word * 4 - 0x37000, value);
        else if (word < 0x4000) gpu.write(word * 4, value);
    }
    uint32_t hfiRead(unsigned index) { uint32_t value = hfi[index]; fence(); return value; }
    void hfiWrite(unsigned index, uint32_t value) { hfi[index] = value; fence(); }
    void fence() { __asm__ volatile("dsb sy" ::: "memory"); }
    uint64_t ticks() { uint64_t value; __asm__ volatile("isb\n\tmrs %0, cntpct_el0" : "=r"(value)); return value; }
    uint64_t frequency() { uint64_t value; __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(value)); return value; }
    void delay() { IOSleep(1); }
    void capture(FairladyGmuBootReport &state)
    {
        state.bootMark = read(0x1c400 + 0xff7);
        state.aoStatus = read(gmuBootAoStatus);
        state.smmuFsr = smmu.read(context + 0x58);
        state.globalFsr = smmu.read(0x48);
        const uint32_t high = smmu.read(context + 0x64);
        const uint32_t low = smmu.read(context + 0x60);
        state.smmuFar = (uint64_t(high) << 32) | low;
        state.smmuSyndrome = smmu.read(context + 0x68);
        state.captured = 1;
    }
    bool pollingSafe()
    {
        const uint32_t type = gic.read(4), first = gic.read(0x10c), second = gic.read(0x128);
        return type != 0xffffffffU && ((type & 31U) + 1) * 32 > 337 &&
            first != 0xffffffffU && second != 0xffffffffU && !(first & (1U << 16)) && !(second & 0x31000U);
    }
};
static Port bootPort;
static FairladyGmuBootInput bootInput;
}

IOReturn FairladyGmuBoot(const FairladyGmuMemoryReport &memory,
    const FairladyGmuClockReport &clock, uint32_t hfiVersion, FairladyGmuBootReport *report)
{
    if (!report) return kIOReturnBadArgument;
    *report = {};
    Port &port = bootPort;
    if (!FairladyGmuGetHfi(memory, &port.hfi) || !FairladyGmuGetVrb(memory, &port.vrb))
        { report->result = 71; return kIOReturnNotReady; }
    if (!port.gmu.map(0x03d37000, 0x68000) || !port.gpu.map(0x03d00000, 0x10000) ||
        !port.gic.map(0x17000000, 0x10000) || !port.smmu.map(0x03da0000, 0x40000) ||
        !port.database.map(0x81c60000, 0x20000))
        { report->result = 70; return kIOReturnVMError; }
    if ((memory.translation.context & 4095U) || memory.translation.context < 0x20000 ||
        memory.translation.context > 0x40000 - 4096) { report->result = 71; return kIOReturnNotReady; }
    port.context = unsigned(memory.translation.context);
    const FairladyGmuBootInput input = {memory.hfi.hfiAddress, memory.hfi.logAddress, memory.hfi.vrbAddress, hfiVersion,
        clock.phase == 8 && !clock.result && clock.lock == 1 && clock.reset == 1,
        !memory.status && memory.translation.attached && memory.hfiConfigured &&
        memory.translation.tested == memory.translation.total && memory.translation.total == memory.plan.bytes / 4096 &&
        memory.translation.executeTotal != 0 && memory.translation.executeTested == memory.translation.executeTotal,
        memory.hostUncached == 1, FairladyGmuServicesReady(memory)};
    if (!input.startEnabled) { report->result = 94; return kIOReturnNotReady; }
    bootInput = input;
    return gmuBootSequence(port, input, report) ? kIOReturnError : kIOReturnSuccess;
}

IOReturn FairladyGmuPoll(FairladyGmuBootReport *report)
{
    if (!report) return kIOReturnBadArgument;
    if (bootPort.smmu.read(bootPort.context + 0x58) & 0xc00001feU) {
        report->phase = 13;
        gmuBootFail(bootPort, *report, 77);
        return kIOReturnError;
    }
    return gmuBootPoll(bootPort, bootInput, *report) ? kIOReturnError : kIOReturnSuccess;
}
