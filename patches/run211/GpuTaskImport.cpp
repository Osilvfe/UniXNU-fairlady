#include "GpuTaskImport.h"
#include <IOKit/IOMemoryDescriptor.h>
#include <kern/cpu_data.h>
#include <vm/memory_types.h>
#include "GpuSurfaceCache.h"

extern "C" uintptr_t phystokv(uint64_t);
extern "C" uint64_t gPhysBase, gPhysSize;
extern "C" unsigned int pmap_cache_attributes(uint32_t);

namespace {
struct ImportCachePort {
    uint64_t base() const { return gPhysBase; }
    uint64_t bytes() const { return gPhysSize; }
    bool cacheable(uint64_t physical) const
    {
        return (pmap_cache_attributes(uint32_t(physical >> 12)) & VM_WIMG_MASK) == VM_WIMG_DEFAULT;
    }
    volatile uint32_t *alias(uint64_t physical) const
    {
        return reinterpret_cast<volatile uint32_t *>(phystokv(physical));
    }
    void pin() { disable_preemption(); }
    void unpin() { enable_preemption(); }
    size_t lineBytes()
    {
        uint64_t control;
        __asm__ volatile("mrs %0, ctr_el0" : "=r"(control));
        return size_t(4) << ((control >> 16) & 15);
    }
    void barrier() { __asm__ volatile("dsb sy" ::: "memory"); }
    void maintain(uintptr_t address) { __asm__ volatile("dc civac, %0" :: "r"(address) : "memory"); }
};
}

bool FairladyGpuTaskImportSync(FairladyGpuTaskImport &state)
{
    if (!state.descriptor || !state.prepared || state.quarantined) return false;
    ImportCachePort port;
    return gpuSurfaceCache(port, state.physical, state.aliases, state.pages ? state.pages : 4);
}

bool FairladyGpuTaskImportSyncRange(FairladyGpuTaskImport &state, unsigned first, unsigned pages)
{
    if (!state.descriptor || !state.prepared || state.quarantined || !pages || first >= state.pages ||
        pages > state.pages - first) return false;
    ImportCachePort port;
    return gpuSurfaceCache(port, state.physical + first, state.aliases + first, pages);
}

bool FairladyGpuTaskImportLedger(const FairladyGpuTaskImport &state, uint32_t color)
{
    return FairladyGpuTaskImportPatternLedger(state, fgpuUniformPattern(color));
}

bool FairladyGpuTaskImportPatternLedger(const FairladyGpuTaskImport &state, const FgpuPattern &pattern)
{
    if (!state.descriptor || !state.prepared || state.quarantined || !fgpuPatternValid(&pattern)) return false;
    for (unsigned index = 0; index < 1024; index++)
        if (state.aliases[0][index] != fgpuPatternPixel(&pattern, index)) return false;
    for (unsigned page = 1; page < 4; page++)
        for (unsigned index = 0; index < 1024; index++)
            if (state.aliases[page][index] != state.guards[(page - 1) * 1024 + index]) return false;
    return true;
}

bool FairladyGpuTaskImportFrameLedger(const FairladyGpuTaskImport &state, const FgpuFrame &frame)
{
    if (!state.descriptor || !state.prepared || state.quarantined ||
        !fgpuLayoutValid(&state.layout, FGPU_RESOURCE_SURFACE) ||
        (frame.count && !fgpuFrameValid(&state.layout, &frame))) return false;
    for (uint64_t word = 0; word < state.layout.bytes / 4; word++)
        if (state.aliases[word / 1024][word % 1024] !=
            fgpuFrameWord(&state.layout, &frame, state.initialColor, word)) return false;
    return true;
}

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
    uint64_t address, uint64_t bytes, unsigned physicalBits, uint32_t initialColor, const FgpuLayout *layout)
{
    if (state.descriptor || state.references || state.prepared || state.quarantined) return kIOReturnBusy;
    if (!task || task == kernel_task || task != current_task()) return kIOReturnNotPermitted;
    if (!address || address % FGPU_IMPORT_PAGE_BYTES ||
        (layout ? !fgpuLayoutValid(layout, FGPU_RESOURCE_SURFACE) || bytes != layout->bytes : bytes != FGPU_IMPORT_BYTES) ||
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
    state.pages = unsigned(bytes / 4096); state.initialColor = initialColor;
    if (layout) state.layout = *layout;
    status = kIOReturnUnsupported;
    const uint64_t limit = UINT64_C(1) << physicalBits;
    if (state.descriptor->getLength() == bytes) {
        for (unsigned index = 0; index < state.pages; index++) {
            IOByteCount length = 0;
            const uint64_t physical = state.descriptor->getPhysicalSegment(
                index * FGPU_IMPORT_PAGE_BYTES, &length, kIOMemoryMapperNone);
            if (!physical || physical % FGPU_IMPORT_PAGE_BYTES || length < FGPU_IMPORT_PAGE_BYTES ||
                physical >= limit || FGPU_IMPORT_PAGE_BYTES > limit - physical) goto failed;
            for (unsigned previous = 0; previous < index; previous++)
                if (state.physical[previous] == physical) goto failed;
            state.physical[index] = physical;
        }
        if (!FairladyGpuTaskImportSync(state)) goto failed;
        if (layout) {
            const FgpuFrame initial = {};
            if (!FairladyGpuTaskImportFrameLedger(state, initial)) goto failed;
            return kIOReturnSuccess;
        }
        for (unsigned page = 1; page < 4; page++)
            for (unsigned index = 0; index < 1024; index++)
                state.guards[(page - 1) * 1024 + index] = state.aliases[page][index];
        if (!FairladyGpuTaskImportLedger(state, initialColor)) goto failed;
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

