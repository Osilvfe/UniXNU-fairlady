#include "GmuCx.h"
#include "GpuCheckpoint.h"
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IOLib.h>
#include <machine/machine_routines.h>

namespace {
struct Port {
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
    uint32_t read32(size_t offset)
    {
        uint32_t value = *reinterpret_cast<volatile uint32_t *>(base + offset);
        __asm__ volatile("dmb sy" ::: "memory");
        return value;
    }
    void write32(size_t offset, uint32_t value)
    {
        if (offset >= 0x67040 && offset <= 0x67050)
            gpuCheckpoint(4, 2, uint32_t(0x3d37000 + offset), value);
        *reinterpret_cast<volatile uint32_t *>(base + offset) = value;
        __asm__ volatile("dsb sy" ::: "memory");
    }
    void smc(uint64_t values[8])
    {
        gpuCheckpoint(4, 3, uint32_t(values[0]), values[2]);
        register uint64_t first __asm__("x0") = values[0];
        register uint64_t second __asm__("x1") = values[1];
        register uint64_t third __asm__("x2") = values[2];
        register uint64_t fourth __asm__("x3") = values[3];
        register uint64_t fifth __asm__("x4") = values[4];
        register uint64_t sixth __asm__("x5") = values[5];
        register uint64_t seventh __asm__("x6") = values[6];
        register uint64_t eighth __asm__("x7") = values[7];
        __asm__ volatile("smc #0" : "+r"(first), "+r"(second), "+r"(third), "+r"(fourth),
            "+r"(fifth), "+r"(sixth), "+r"(seventh), "+r"(eighth) ::
            "x8", "x9", "x10", "x11", "x12", "x13", "x14", "x15", "x16", "x17", "cc", "memory");
        values[0] = first; values[1] = second; values[2] = third; values[3] = fourth;
        values[4] = fifth; values[5] = sixth; values[6] = seventh; values[7] = eighth;
    }
    uint64_t frequency()
    {
        uint64_t value;
        __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(value));
        return value;
    }
    uint64_t counter()
    {
        uint64_t value;
        __asm__ volatile("isb\n\tmrs %0, cntpct_el0" : "=r"(value) :: "memory");
        return value;
    }
    bool interrupts(bool enabled) { return ml_set_interrupts_enabled(enabled); }
    void delay(unsigned microseconds) { IODelay(microseconds); }
};
static Port gmu, gpucc;
}

IOReturn FairladyGmuCxInitialize(FairladyGmuCxReport *report)
{
    if (!report) return kIOReturnBadArgument;
    *report = {};
    if (!gmu.map(0x03d37000, 0x68000) || !gpucc.map(0x03d90000, 0x9800))
        return kIOReturnVMError;
    const int result = gmuCxPrerequisites(gmu, report);
    report->gmuConfig = gpucc.read32(0x931c);
    report->hubConfig = gpucc.read32(0x93f4);
    return result ? kIOReturnError : kIOReturnSuccess;
}
