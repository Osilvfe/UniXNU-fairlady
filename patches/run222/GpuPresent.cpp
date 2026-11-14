#include "GpuPresent.h"
#include "GpuPresentCore.h"

static GpuPresentStore presentStore;
static uint32_t scanoutTaken;
extern "C" void fairlady_gpu_present_disable(void) { __atomic_store_n(&scanoutTaken, 1U, __ATOMIC_RELEASE); }

extern "C" IOReturn FairladyGpuPresentPatternCopy(unsigned tile, const volatile uint32_t *pixels,
    const FgpuPattern *pattern, uint64_t fence)
{
    const unsigned result = gpuPresentPatternCopy(&presentStore, tile, pixels, pattern, fence);
    return result == GPU_PRESENT_OK ? kIOReturnSuccess :
        result == GPU_PRESENT_BUSY ? kIOReturnBusy : kIOReturnBadArgument;
}

extern "C" IOReturn FairladyGpuPresentCopy(unsigned tile, const volatile uint32_t *pixels,
    uint32_t color, uint64_t fence)
{
    const unsigned result = gpuPresentCopy(&presentStore, tile, pixels, color, fence);
    return result == GPU_PRESENT_OK ? kIOReturnSuccess :
        result == GPU_PRESENT_BUSY ? kIOReturnBusy : kIOReturnBadArgument;
}

extern "C" IOReturn FairladyGpuPresentResourceCopy(unsigned tile, const uint32_t *pixels, uint64_t fence)
{
    const unsigned result = gpuPresentResourceCopy(&presentStore, tile, pixels, fence);
    return result == GPU_PRESENT_OK ? kIOReturnSuccess :
        result == GPU_PRESENT_BUSY ? kIOReturnBusy : kIOReturnBadArgument;
}

extern "C" void fairlady_gpu_present_status(uint32_t *accepted, uint32_t *draws)
{
    if (accepted) *accepted = __atomic_load_n(&presentStore.accepted, __ATOMIC_ACQUIRE);
    if (draws) *draws = __atomic_load_n(&presentStore.draws, __ATOMIC_ACQUIRE);
}

extern "C" int fairlady_gpu_present_draw(void *framebuffer, unsigned width, unsigned height,
    unsigned stride, unsigned top, unsigned force, const volatile unsigned *panic)
{
    if (__atomic_load_n(&scanoutTaken, __ATOMIC_ACQUIRE)) return 0;
    return gpuPresentDraw(&presentStore, static_cast<volatile uint32_t *>(framebuffer),
        width, height, stride, top, force != 0, panic);
}

