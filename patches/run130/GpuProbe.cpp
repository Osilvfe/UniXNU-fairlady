#include "GpuProbe.h"
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IOLib.h>

namespace {
constexpr uint64_t kGpuCcBase = 0x03d90000;
constexpr uint64_t kGpuCcBytes = 0x9800;
constexpr unsigned kGpuCcWindow = 0x9000;   // GDSC/branch area starts here
constexpr unsigned kGpuCcEnd = 0x9200;   // stay in the GDSC/branch page

uint32_t readRegister(uintptr_t base, unsigned offset)
{
    return *reinterpret_cast<volatile uint32_t *>(base + offset);
}
}

IOReturn FairladyGpuProbe(FairladyGpuProbeReport *report)
{
    if (!report) return kIOReturnBadArgument;
    *report = {};
    report->status = kIOReturnNotReady;
    IODeviceMemory *memory = IODeviceMemory::withRange(kGpuCcBase, kGpuCcBytes);
    if (!memory) return report->status = kIOReturnNoMemory;
    IOMemoryMap *map = memory->map(kIOMapAnywhere | kIOMapInhibitCache);
    memory->release();
    if (!map) return report->status = kIOReturnVMError;
    uintptr_t base = static_cast<uintptr_t>(map->getVirtualAddress());
    if (!base) { map->release(); return report->status = kIOReturnVMError; }
    // Only reads: the clock controller is in the always-on CX domain, so it is
    // reachable before any GPU GDSC or GPU clock exists.
    report->cx_gdscr = readRegister(base, 0x9080);
    report->cx_gds_hw = readRegister(base, 0x9094);
    report->gx_gdscr = readRegister(base, 0x905c);
    report->gx_clamp = readRegister(base, 0x9504);
    report->ahb_branch = readRegister(base, 0x90bc);
    report->memnoc_branch = readRegister(base, 0x90ec);
    // Coarse map of the GDSC/branch page only: bit31 is GDSC POWER_ON. Reading
    // beyond this page could touch registers owned by a collapsed GX domain.
    for (unsigned offset = kGpuCcWindow; offset + 4 <= kGpuCcEnd; offset += 4) {
        uint32_t value = readRegister(base, offset);
        if (!(value & 0x80000000U) || value == 0xffffffffU) continue;
        if (!report->gdsc_like) report->gdsc_like_at = offset;
        report->gdsc_like++;
    }
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    map->release();
    return report->status = kIOReturnSuccess;
}
