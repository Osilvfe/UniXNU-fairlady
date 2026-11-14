#include "GmuRails.h"
#include "RpmhGuard.h"
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IOLib.h>

static unsigned rpmh_guard;

extern "C" bool fairlady_rpmh_acquire()
{
    for (unsigned attempt = 0; attempt < 1000; attempt++) {
        unsigned expected = 0;
        if (__atomic_compare_exchange_n(&rpmh_guard, &expected, 1U, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            return true;
        IOSleep(1);
    }
    return false;
}

extern "C" void fairlady_rpmh_release() { __atomic_store_n(&rpmh_guard, 0U, __ATOMIC_RELEASE); }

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
    Window database, rsc, gmu, gic;
    uint32_t databaseRead(unsigned offset) { return database.read(offset); }
    uint32_t read32(unsigned offset) { return rsc.read(offset); }
    void write32(unsigned offset, uint32_t value) { rsc.write(offset, value); }
    uint32_t reset() { return gmu.read(0x47000); }
    bool pollingSafe()
    {
        const uint32_t type = gic.read(4), enabled = gic.read(0x104);
        return type != 0xffffffffU && ((type & 31U) + 1) * 32 > 37 && !(enabled & (1U << 5));
    }
    void delay(unsigned microseconds) { IODelay(microseconds); }
};
}

IOReturn FairladyGmuRailsInitialize(FairladyGmuRailsReport *report)
{
    if (!report) return kIOReturnBadArgument;
    *report = {};
    FairladyRpmhGuard guard;
    if (!guard) { report->result = 39; return kIOReturnBusy; }
    Port port;
    if (!port.database.map(0x81c60000, 0x20000) || !port.rsc.map(0x18920000, 0x10000) ||
        !port.gmu.map(0x03d37000, 0x68000) || !port.gic.map(0x17000000, 0x10000))
        { report->result = 40; return kIOReturnVMError; }
    return gmuRailsSequence(port, report) ? kIOReturnError : kIOReturnSuccess;
}

IOReturn FairladyGmuBusInitialize(FairladyGmuBusReport *report)
{
    if (!report) return kIOReturnBadArgument;
    *report = {};
    FairladyRpmhGuard guard;
    if (!guard) { report->result = 159; return kIOReturnBusy; }
    Port port;
    if (!port.database.map(0x81c60000, 0x20000) || !port.rsc.map(0x18920000, 0x10000) ||
        !port.gmu.map(0x03d37000, 0x68000) || !port.gic.map(0x17000000, 0x10000))
        { report->result = 160; return kIOReturnVMError; }
    return gmuBusSequence(port, report) ? kIOReturnError : kIOReturnSuccess;
}
