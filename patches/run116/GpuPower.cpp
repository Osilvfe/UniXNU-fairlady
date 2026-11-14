#include "GpuPower.h"
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IOLib.h>

namespace {
constexpr uint64_t kGpuCcBase = 0x03d90000;
constexpr uint64_t kGpuCcBytes = 0x9800;
// gcc_gpu_memnoc_gfx lives at GCC + 0x71010. Map only the containing page.
constexpr uint64_t kGccMemnocPage = 0x081000;
constexpr unsigned kGccMemnocOffset = 0x0010;

struct IokitPort {
    uintptr_t base;
    uintptr_t gcc;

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
    bool gccMapped() const { return gcc != 0; }
    uint32_t gccRead()
    {
        return *reinterpret_cast<volatile uint32_t *>(gcc + kGccMemnocOffset);
    }
    void gccWrite(uint32_t value)
    {
        *reinterpret_cast<volatile uint32_t *>(gcc + kGccMemnocOffset) = value;
        __asm__ volatile("dsb sy" ::: "memory");
    }
};

IOMemoryMap *mapWindow(uint64_t address, uint64_t bytes, uintptr_t *base)
{
    *base = 0;
    IODeviceMemory *memory = IODeviceMemory::withRange(address, bytes);
    if (!memory) return nullptr;
    IOMemoryMap *map = memory->map(kIOMapAnywhere | kIOMapInhibitCache);
    memory->release();
    if (!map) return nullptr;
    *base = static_cast<uintptr_t>(map->getVirtualAddress());
    if (!*base) { map->release(); return nullptr; }
    return map;
}
}

IOReturn FairladyGpuPowerOn(FairladyGpuPowerReport *report)
{
    if (!report) return kIOReturnBadArgument;
    *report = {};
    IOMemoryMap *gpucc = mapWindow(kGpuCcBase, kGpuCcBytes, &report->probe.gpuccBase);
    if (!gpucc) return report->status = kIOReturnVMError;
    IOMemoryMap *gcc = mapWindow(kGccMemnocPage, 0x1000, &report->probe.gccBase);
    report->probe.gccMap = gcc != nullptr;
    IokitPort port;
    port.base = report->probe.gpuccBase;
    port.gcc = report->probe.gccBase;
    int result = gpuPowerSequence(port, &report->steps);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    if (gcc) gcc->release();
    gpucc->release();
    report->mapped = 1;
    switch (result) {
    case kGpuPowerOk:         report->status = kIOReturnSuccess; break;
    case kGpuPowerNoRegister: report->status = kIOReturnNoDevice; break;
    default:                  report->status = kIOReturnTimeout; break;
    }
    return report->status;
}
