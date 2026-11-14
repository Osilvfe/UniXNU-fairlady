#include "GpuTaskImport.h"
#include <IOKit/IOMemoryDescriptor.h>

IOReturn FairladyGpuTaskImportUnbind(FairladyGpuTaskImport &state)
{
    if (state.references || state.quarantined) return kIOReturnBusy;
    if (state.descriptor) {
        if (state.prepared) {
            const IOReturn status = state.descriptor->complete();
            if (status != kIOReturnSuccess) {
                state.quarantined = true;
                return status;
            }
        }
        state.descriptor->release();
    }
    state = {};
    return kIOReturnSuccess;
}

IOReturn FairladyGpuTaskImportBind(FairladyGpuTaskImport &state, task_t task,
    uint64_t address, uint64_t bytes, unsigned physicalBits)
{
    if (state.descriptor || state.references || state.prepared || state.quarantined) return kIOReturnBusy;
    if (!task || task == kernel_task || task != current_task()) return kIOReturnNotPermitted;
    if (!address || address % FGPU_IMPORT_PAGE_BYTES || bytes != FGPU_IMPORT_BYTES ||
        address > UINT64_MAX - bytes || physicalBits != 36) return kIOReturnBadArgument;
    const IOOptionBits options = static_cast<IOOptionBits>(kIODirectionInOut) |
        static_cast<IOOptionBits>(kIOMemoryMapperNone) | static_cast<IOOptionBits>(kIOMemoryPersistent);
    state.descriptor = IOMemoryDescriptor::withAddressRange(address, bytes, options, task);
    if (!state.descriptor) return kIOReturnNoMemory;
    IOReturn status = state.descriptor->prepare();
    if (status != kIOReturnSuccess) {
        state.descriptor->release();
        state = {};
        return status;
    }
    state.prepared = true;
    status = kIOReturnUnsupported;
    const uint64_t limit = UINT64_C(1) << physicalBits;
    if (state.descriptor->getLength() == bytes) {
        for (unsigned index = 0; index < FGPU_IMPORT_PAGES; index++) {
            IOByteCount length = 0;
            const uint64_t physical = state.descriptor->getPhysicalSegment(
                index * FGPU_IMPORT_PAGE_BYTES, &length, kIOMemoryMapperNone);
            if (!physical || physical % FGPU_IMPORT_PAGE_BYTES || length < FGPU_IMPORT_PAGE_BYTES ||
                physical >= limit || FGPU_IMPORT_PAGE_BYTES > limit - physical) goto failed;
            for (unsigned previous = 0; previous < index; previous++)
                if (state.physical[previous] == physical) goto failed;
            state.physical[index] = physical;
        }
        return kIOReturnSuccess;
    }
failed:
    const IOReturn cleanup = FairladyGpuTaskImportUnbind(state);
    return cleanup == kIOReturnSuccess ? status : cleanup;
}

IOReturn FairladyGpuTaskImportAcquire(FairladyGpuTaskImport &state)
{
    if (!state.descriptor || !state.prepared || state.quarantined) return kIOReturnNotReady;
    if (state.references == UINT32_MAX) return kIOReturnNoResources;
    state.references++;
    return kIOReturnSuccess;
}

IOReturn FairladyGpuTaskImportRetire(FairladyGpuTaskImport &state, bool completed)
{
    if (!state.descriptor || !state.prepared || !state.references) return kIOReturnBadArgument;
    if (!completed || state.quarantined) {
        state.quarantined = true;
        return kIOReturnNotReady;
    }
    state.references--;
    return kIOReturnSuccess;
}
