#include "GpuZapPlan.h"
#include "GpuAperture.h"
#include "GpuSecureMemory.h"
#include "GpuZapPlatform.h"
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
    void fence() { gpuZapFence(); }
    void delayMilliseconds(unsigned milliseconds) { IOSleep(milliseconds); }
    bool secureReady() { return FairladyGpuSecureReady(); }
    void smc(uint64_t values[8])
    {
        gpuCheckpoint(checkpointPhase, 3, uint32_t(values[0]), values[2]);
        secureSmc64(values);
    }
    bool pasAvailable(FairladyGpuZapReport &state) { return gpuZapAvailable(*this, state); }
    bool prepareMetadata(uint8_t *host, uint64_t address, size_t bytes, FairladyGpuZapReport &state)
    {
        state.status = state.reply = 0;
        return host == metadata && address == physical && bytes == 4096 && secureReady();
    }
    bool publishMetadata(uint8_t *host, uint64_t address, size_t bytes)
    {
        if (host != metadata || address != physical || bytes != 4096 || !secureReady())
            return false;
        fence();
        return true;
    }
    bool prepare()
    {
        if (metadataMemory || !secureReady()) return false;
        const IOOptionBits options = static_cast<IOOptionBits>(kIODirectionInOut) |
            static_cast<IOOptionBits>(kIOMemoryPhysicallyContiguous) |
            static_cast<IOOptionBits>(kIOMemoryMapperNone) | static_cast<IOOptionBits>(kIOMapInhibitCache);
        metadataMemory = IOBufferMemoryDescriptor::inTaskWithOptions(kernel_task, options, 4096, 4096);
        if (!metadataMemory || metadataMemory->prepare() != kIOReturnSuccess) return false;
        IOByteCount bytes = 0;
        physical = metadataMemory->getPhysicalSegment(0, &bytes, kIOMemoryMapperNone);
        metadata = static_cast<uint8_t *>(metadataMemory->getBytesNoCopy());
        if (!metadata || (reinterpret_cast<uintptr_t>(metadata) & 4095U) || bytes < 4096 ||
            !fairlady_gpu_secure::physicalRange(physical, 4096, 4096) ||
            fairlady_gpu_secure::overlaps(physical, 4096, 0x9959a000U, 8192)) return false;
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
    if (!report) return false;
    *report = {};
    static unsigned attempted;
    if (__atomic_exchange_n(&attempted, 1U, __ATOMIC_ACQ_REL)) { report->result = 129; return false; }
    const FairladyGpuFirmware *image = nullptr;
    for (size_t index = 0; index < fairlady_gpu_firmware_count; index++)
        if (!__builtin_strcmp(fairlady_gpu_firmware[index].name, "gen80200_zap.mbn")) {
            if (image) return false;
            image = &fairlady_gpu_firmware[index];
        }
    if (!image) { report->result = 120; return false; }
    if (!port.prepare()) { report->phase = 1; report->result = 128; return false; }
    return !gpuZapAuthenticate(port, image->data, image->bytes, port.metadata, port.physical, port.reserved, report);
}
