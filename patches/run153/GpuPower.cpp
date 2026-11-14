#include "GpuPower.h"
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IOLib.h>

namespace {
constexpr uint64_t kGpuCcBase = 0x03d90000;
constexpr uint64_t kGpuCcBytes = 0x9800;

// GCC (clock-controller@100000) and its GPU memnoc branch. Run116 mapped page
// 0x081000 by hand instead of 0x100000 + 0x71000 and the first read took a
// kernel data abort at base+0x10 (panic FAR ...756010). Derive the page and the
// offset from the DTB-declared base so that arithmetic error cannot recur.
constexpr uint64_t kGccBase = 0x0100000;
constexpr uint64_t kGccBytes = 0x1f4200;     // DTB reg of clock-controller@100000
constexpr uint64_t kGccMemnoc = 0x071010;    // gcc_gpu_gemnoc_gfx
constexpr uint64_t kGccAddress = kGccBase + kGccMemnoc;
constexpr uint64_t kGccPage = kGccAddress & ~uint64_t(0xfff);
constexpr unsigned kGccOffset = static_cast<unsigned>(kGccAddress & 0xfff);
static_assert(kGccMemnoc < kGccBytes, "GCC memnoc branch must be inside the DTB window");
static_assert(kGccPage + kGccOffset == kGccAddress, "page/offset split");

struct IokitPort {
    uintptr_t base;
    uintptr_t gcc;
    bool gccWriteAllowed;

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
    bool gccWritable() const { return gcc != 0 && gccWriteAllowed; }
    uint32_t gccRead()
    {
        return *reinterpret_cast<volatile uint32_t *>(gcc + kGccOffset);
    }
    void gccWrite(uint32_t value)
    {
        *reinterpret_cast<volatile uint32_t *>(gcc + kGccOffset) = value;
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
    IOMemoryMap *gcc = mapWindow(kGccPage, 0x1000, &report->probe.gccBase);
    report->probe.gccMap = gcc != nullptr;
    IokitPort port;
    port.base = report->probe.gpuccBase;
    port.gcc = report->probe.gccBase;
    port.gccWriteAllowed = false;   // read-only until the branch is identified on hardware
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
