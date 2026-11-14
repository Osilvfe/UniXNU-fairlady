#include "GpuZapPlan.h"
#include "GpuAperture.h"
#include "fairlady/FairladyGpuPreflight.h"
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IOLib.h>

extern "C" {
extern const FairladyGpuFirmware fairlady_gpu_firmware[];
extern const size_t fairlady_gpu_firmware_count;
}

namespace {
struct ZapPort {
    IOBufferMemoryDescriptor *metadataMemory = nullptr;
    IOMemoryMap *reservedMapping = nullptr;
    uint8_t *metadata = nullptr, *reserved = nullptr;
    uint64_t physical = 0;
    unsigned checkpointPhase = 27;
    void apertureDelay() { IOSleep(30); }
    void fence() { __asm__ volatile("dsb sy" ::: "memory"); }
    void smc(uint64_t values[8])
    {
        gpuCheckpoint(checkpointPhase, 3, uint32_t(values[0]), values[2]);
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
    bool pasAvailable(FairladyGpuZapReport &state) { return gpuZapAvailable(*this, state); }
    bool prepare()
    {
        const IOOptionBits options = static_cast<IOOptionBits>(kIODirectionInOut) |
            static_cast<IOOptionBits>(kIOMemoryPhysicallyContiguous) |
            static_cast<IOOptionBits>(kIOMemoryMapperNone) | static_cast<IOOptionBits>(kIOMapInhibitCache);
        metadataMemory = IOBufferMemoryDescriptor::inTaskWithOptions(kernel_task, options, 4096, 4096);
        if (!metadataMemory || metadataMemory->prepare() != kIOReturnSuccess) return false;
        IOByteCount bytes = 0;
        physical = metadataMemory->getPhysicalSegment(0, &bytes, kIOMemoryMapperNone);
        metadata = static_cast<uint8_t *>(metadataMemory->getBytesNoCopy());
        if (!metadata || !physical || (physical & 4095U) || bytes < 4096 ||
            physical >= (UINT64_C(1) << 36)) return false;
        IODeviceMemory *memory = IODeviceMemory::withRange(0x9959a000, 4096);
        if (!memory) return false;
        reservedMapping = memory->map(kIOMapAnywhere | kIOMapInhibitCache);
        memory->release();
        if (!reservedMapping) return false;
        reserved = reinterpret_cast<uint8_t *>(reservedMapping->getVirtualAddress());
        return reserved != nullptr;
    }
};
static ZapPort port;
}

bool FairladyGpuConfigureAperture(unsigned bank, FairladyGpuApertureReport *report)
{
    ZapPort setup;
    setup.checkpointPhase = 21;
    return gpuApertureConfigure(setup, bank, report);
}

bool FairladyGpuAuthenticateZap(FairladyGpuZapReport *report)
{
    const FairladyGpuFirmware *image = nullptr;
    for (size_t index = 0; index < fairlady_gpu_firmware_count; index++)
        if (!__builtin_strcmp(fairlady_gpu_firmware[index].name, "gen80200_zap.mbn")) {
            if (image) return false;
            image = &fairlady_gpu_firmware[index];
        }
    if (!report || !image || !port.prepare()) return false;
    return !gpuZapAuthenticate(port, image->data, image->bytes, port.metadata, port.physical, port.reserved, report);
}
