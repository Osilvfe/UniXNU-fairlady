#include "GmuLoad.h"
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IOLib.h>
#include <stddef.h>
#include "fairlady/FairladyGpuPreflight.h"

extern "C" {
extern const FairladyGpuFirmware fairlady_gpu_firmware[];
extern const size_t fairlady_gpu_firmware_count;
}

namespace {
// qcom,gmu@3d37000 in the DTB: "gmu" 0x3d37000 + 0x68000; qcom,kgsl-3d0 is at
// 0x3d00000. GMU register numbers are word indices into the GPU register space,
// exactly like mainline's GMU_BYTE_OFFSET(gmu, reg) = (reg << 2) - mmio_offset,
// with mmio_offset = gmu_start - gpu_start = 0x37000. So ITCM word 0x1b400 sits
// at byte 0x36000 inside this mapping, not 0x6d000.
constexpr uint64_t kGpuBase = 0x03d00000;
constexpr uint64_t kGmuBase = 0x03d37000;
constexpr uint64_t kGmuBytes = 0x68000;
constexpr uint32_t kGmuMmioOffsetWords = (kGmuBase - kGpuBase) / 4;   // 0xdc00
// Highest register used here is GEN8_GMU_CM3_DTCM_START + 0xffc = 0x1d3fc.
static_assert(kGmuBase - kGpuBase == 0x37000, "gmu mmio_offset");
static_assert((kGmuItcmStart - kGmuMmioOffsetWords) < (kGmuBytes / 4), "ITCM inside gmu window");
static_assert((kGmuDtcmStart + 0x1000 - kGmuMmioOffsetWords) <= (kGmuBytes / 4), "DTCM inside gmu window");

struct IokitPort {
    uintptr_t base;
    uintptr_t byteAddress(unsigned wordOffset) const
    {
        return base + 4u * (wordOffset - kGmuMmioOffsetWords);
    }
    uint32_t read(unsigned wordOffset)
    {
        return *reinterpret_cast<volatile uint32_t *>(byteAddress(wordOffset));
    }
    void write(unsigned wordOffset, uint32_t value)
    {
        *reinterpret_cast<volatile uint32_t *>(byteAddress(wordOffset)) = value;
    }
};

const FairladyGpuFirmware *findImage(const char *name)
{
    for (size_t index = 0; index < fairlady_gpu_firmware_count; index++)
        if (fairlady_gpu_firmware[index].name && fairlady_gpu_firmware[index].data &&
            __builtin_strcmp(fairlady_gpu_firmware[index].name, name) == 0)
            return &fairlady_gpu_firmware[index];
    return nullptr;
}
}

IOReturn FairladyGmuLoad(FairladyGmuLoadReport *report)
{
    if (!report) return kIOReturnBadArgument;
    *report = {};
    const FairladyGpuFirmware *image = findImage("gen80200_gmu.bin");
    if (!image || !image->data || image->bytes < 16) return report->status = kIOReturnNotFound;
    report->imageBytes = static_cast<uint32_t>(image->bytes);
    IODeviceMemory *memory = IODeviceMemory::withRange(kGmuBase, kGmuBytes);
    if (!memory) return report->status = kIOReturnNoMemory;
    IOMemoryMap *map = memory->map(kIOMapAnywhere | kIOMapInhibitCache);
    memory->release();
    if (!map) return report->status = kIOReturnVMError;
    report->base = static_cast<uintptr_t>(map->getVirtualAddress());
    if (!report->base) { map->release(); return report->status = kIOReturnVMError; }
    IokitPort port = { report->base };
    int result = gmuLoadImage(port, image->data, image->bytes, &report->steps);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    map->release();
    report->mapped = 1;
    report->status = result == kGmuLoadOk ? kIOReturnSuccess : kIOReturnError;
    return report->status;
}
