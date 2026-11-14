#include "GpuPower.h"
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IOLib.h>

namespace {
constexpr uint64_t kGpuCcBase = 0x03d90000;
constexpr uint64_t kGpuCcBytes = 0x9800;

struct IokitPort {
    uintptr_t base;
    uint32_t read(unsigned offset)
    {
        return *reinterpret_cast<volatile uint32_t *>(base + offset);
    }
    void write(unsigned offset, uint32_t value)
    {
        *reinterpret_cast<volatile uint32_t *>(base + offset) = value;
        __asm__ volatile("dsb sy" ::: "memory");
    }
    void delay(unsigned microseconds) { IODelay(microseconds); }
};
}

IOReturn FairladyGpuPowerOn(FairladyGpuPowerReport *report)
{
    if (!report) return kIOReturnBadArgument;
    *report = {};
    IODeviceMemory *memory = IODeviceMemory::withRange(kGpuCcBase, kGpuCcBytes);
    if (!memory) return report->status = kIOReturnNoMemory;
    IOMemoryMap *map = memory->map(kIOMapAnywhere | kIOMapInhibitCache);
    memory->release();
    if (!map) return report->status = kIOReturnVMError;
    uintptr_t base = static_cast<uintptr_t>(map->getVirtualAddress());
    if (!base) { map->release(); return report->status = kIOReturnVMError; }
    report->mapped = 1;
    IokitPort port = { base };
    int result = gpuPowerSequence(port, &report->steps);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    map->release();
    switch (result) {
    case kGpuPowerOk:            report->status = kIOReturnSuccess; break;
    case kGpuPowerNoRegister:    report->status = kIOReturnNoDevice; break;
    default:                     report->status = kIOReturnTimeout; break;
    }
    return report->status;
}
