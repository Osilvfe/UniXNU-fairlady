#include "GmuClock.h"
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IOLib.h>

namespace {
struct Window {
    IOMemoryMap *mapping = nullptr;
    uintptr_t base = 0;
    ~Window() { if (mapping) mapping->release(); }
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
    Window gpucc, gcc, gmu;
    uint32_t read(unsigned offset) { return gpucc.read(offset); }
    void write(unsigned offset, uint32_t value) { gpucc.write(offset, value); }
    uint32_t globalRead(unsigned offset) { return gcc.read(offset); }
    void globalWrite(unsigned offset, uint32_t value) { gcc.write(offset, value); }
    uint32_t reset() { return gmu.read(0x47000); }
    void delay(unsigned microseconds) { IODelay(microseconds); }
};
}

IOReturn FairladyGmuClockInitialize(const FairladyGmuRailsReport &rails, FairladyGmuClockReport *report)
{
    if (!report) return kIOReturnBadArgument;
    *report = {};
    Port port;
    if (!port.gpucc.map(0x03d90000, 0x9800) || !port.gcc.map(0x00100000, 0x1f4200) ||
        !port.gmu.map(0x03d37000, 0x68000)) { report->result = 50; return kIOReturnVMError; }
    return gmuClockSequence(port, rails, report) ? kIOReturnError : kIOReturnSuccess;
}
