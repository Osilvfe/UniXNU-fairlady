#include "GpuScanout.h"
#include "GmuMemory.h"
#include "GpuScanoutSourceCache.h"
#include <kern/task.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <kern/thread_call.h>
#include <kern/cpu_data.h>
#include <vm/memory_types.h>
#include <pexpert/pexpert.h>

extern "C" uint64_t gPhysBase, gPhysSize;
extern "C" unsigned int pmap_cache_attributes(uint32_t);
extern "C" int boot_progress_gpu_scanout_allowed(void);
extern "C" void native_legacy_gpu_complete(void *, int);
extern "C" void fairlady_gpu_present_disable(void);

namespace {
struct ScanoutCachePort {
    uint64_t base() const { return gPhysBase; }
    uint64_t bytes() const { return gPhysSize; }
    unsigned attribute(uint64_t physical) const
    {
        return pmap_cache_attributes(uint32_t(physical >> 12)) & VM_WIMG_MASK;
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

struct ScanoutJob {
    IOMemoryDescriptor *source, *pinned;
    IOMemoryMap *mapping;
    uintptr_t mappedBase;
    IOService *display;
    FairladyGpuScanoutPlan plan;
    uint64_t sourcePages[GPU_SCANOUT_MAX_BYTES / 4096], destinationPages[GPU_SCANOUT_MAX_BYTES / 4096];
    volatile uint32_t *aliases[GPU_SCANOUT_MAX_BYTES / 4096];
    uint32_t sourceHandle, destinationHandle;
    unsigned attributes[GPU_SCANOUT_MAX_BYTES / 4096];
    bool prepared;
};
static IOMemoryDescriptor *cachedSource;
static uint64_t cachedLength, cachedBytes;
static uint32_t cachedStride, cachedWidth, cachedHeight, cachedBias, cacheHit;
static uint32_t importMilliseconds, gpuMilliseconds, verifyMilliseconds;
static IOMemoryMap *scanoutMapping;
static thread_call_t scanoutCall;
static ScanoutJob job;
static uint64_t scanoutPhysical, scanoutBytes, scanoutStride;
static uint32_t scanoutWidth, scanoutHeight, scanoutGate, stopped, active;
static uint32_t offers, frames, verified, bandsDone, fallbacks, stage, error, held, disabled, failedStage, detail, pageDetail, attributeDetail;
static volatile uint32_t *activeFence;
static uint32_t activeStamp, frameMilliseconds, peakMilliseconds;

static uint64_t ticks()
{
    uint64_t value;
    __asm__ volatile("isb\n\tmrs %0, cntpct_el0" : "=r"(value));
    return value;
}

static uint64_t clockFrequency()
{
    uint64_t value;
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(value));
    return value;
}

static bool sourcePages(bool resolve)
{
    const unsigned count = unsigned(job.plan.sourceBytes / 4096);
    if (resolve) for (unsigned index = 0; index < count; index++) {
        __atomic_store_n(&pageDetail, index, __ATOMIC_RELEASE);
        __atomic_store_n(&detail, 6U, __ATOMIC_RELEASE);
        IOByteCount length = 0;
        const uint64_t physical = job.pinned->getPhysicalSegment(uint64_t(index) * 4096, &length, kIOMemoryMapperNone);
        if (!physical || (physical & 4095) || physical >= (UINT64_C(1) << 36) || length < 4096 ||
            (physical >= scanoutPhysical && physical - scanoutPhysical < scanoutBytes)) return false;
        job.sourcePages[index] = physical;
    }
    ScanoutCachePort port;
    unsigned badPage = 0;
    __atomic_store_n(&detail, 7U, __ATOMIC_RELEASE);
    const bool valid = gpuScanoutSourceCache(port, job.sourcePages, job.aliases, job.attributes, count,
        job.mappedBase, job.plan.sourceBytes, &badPage);
    __atomic_store_n(&pageDetail, badPage, __ATOMIC_RELEASE);
    __atomic_store_n(&attributeDetail, job.attributes[badPage], __ATOMIC_RELEASE);
    if (valid) __atomic_store_n(&detail, 0U, __ATOMIC_RELEASE);
    return valid;
}

static bool verifyBand(const FairladyGpuScanoutBand &band, bool full)
{
    const auto *destination = reinterpret_cast<const volatile uint32_t *>(scanoutMapping->getVirtualAddress());
    if (!destination) return false;
    for (unsigned row = 0; row < band.rows; row++) {
        if (!full && row != 0 && row + 1 != band.rows && row != band.rows / 2) continue;
        for (unsigned column = 0; column < job.plan.width; column++) {
            const uint64_t relative = band.sourceOffset + band.source.offset + uint64_t(row) * job.plan.sourceStride + uint64_t(column) * 4;
            const uint32_t expected = job.aliases[relative / 4096][(relative & 4095) / 4];
            const uint32_t actual = destination[(uint64_t(band.firstRow + row) * scanoutStride) / 4 + column];
            if (actual != expected) return false;
        }
    }
    return true;
}

static bool releaseSource()
{
    if (job.sourceHandle) {
        if (FairladyGpuBoMap(job.sourceHandle, false) || !FairladyGpuBoFree(job.sourceHandle)) return false;
        job.sourceHandle = 0;
    }
    if (job.prepared) {
        if (job.pinned->complete(kIODirectionOut)) return false;
        job.prepared = false;
    }
    if (job.pinned) { job.pinned->release(); job.pinned = nullptr; }
    if (job.mapping) { job.mapping->release(); job.mapping = nullptr; }
    if (cachedSource) { cachedSource->release(); cachedSource = nullptr; }
    return true;
}

static bool releaseHandles()
{
    if (job.destinationHandle) {
        if (FairladyGpuBoMap(job.destinationHandle, false) || !FairladyGpuBoFree(job.destinationHandle)) return false;
        job.destinationHandle = 0;
    }
    return releaseSource();
}

static uint32_t elapsedMilliseconds(uint64_t started, uint32_t limit)
{
    const uint64_t frequency = clockFrequency();
    if (frequency < 1000 || frequency > 2000000000ULL) return limit;
    const uint64_t milliseconds = (ticks() - started) / (frequency / 1000);
    return milliseconds > limit ? limit : uint32_t(milliseconds);
}

static void runFrame(thread_call_param_t, thread_call_param_t)
{
    __atomic_store_n(&stage, 3U, __ATOMIC_RELEASE);
    const uint64_t frameStarted = ticks();
    bool locked = false, safe = true;
    IOReturn result = kIOReturnSuccess;
    for (unsigned attempt = 0; attempt < 16; attempt++) {
        result = FairladyGpuScanoutBegin(1);
        if (result != kIOReturnBusy || !fairlady_gpu_scanout_allowed()) break;
        IOSleep(1);
    }
    locked = !result;
    const bool reuse = cachedSource && cachedSource == job.source && cachedStride == job.plan.sourceStride &&
        cachedWidth == job.plan.width && cachedHeight == job.plan.height && cachedLength == job.source->getLength();
    __atomic_store_n(&cacheHit, reuse ? 1U : 0U, __ATOMIC_RELEASE);
    if (!result && !reuse && !releaseSource()) { safe = false; result = kIOReturnError; }
    if (!result && reuse) {
        job.plan.sourceBias = cachedBias; job.plan.sourceBytes = cachedBytes;
    }
    if (!result && !reuse) {
        __atomic_store_n(&detail, 1U, __ATOMIC_RELEASE);
        job.mapping = job.source->map(kIOMapAnywhere | kIOMapReadOnly);
        if (!job.mapping || !job.mapping->getVirtualAddress() || job.mapping->getLength() < job.plan.sourceBytes) result = kIOReturnBadArgument;
        if (!result) {
            const uintptr_t address = uintptr_t(job.mapping->getVirtualAddress());
            const uint64_t bias = address & 4095;
            job.mappedBase = address & ~uintptr_t(4095);
            const uint64_t bytes = (bias + job.plan.sourceBytes + 4095) & ~UINT64_C(4095);
            if (bytes > GPU_SCANOUT_MAX_BYTES || bytes > UINTPTR_MAX - job.mappedBase || (bias & 63)) result = kIOReturnBadArgument;
            else {
                job.plan.sourceBias = uint32_t(bias); job.plan.sourceBytes = bytes;
                __atomic_store_n(&detail, 2U, __ATOMIC_RELEASE);
                job.pinned = IOMemoryDescriptor::withAddressRange(job.mappedBase, bytes,
                    static_cast<IOOptionBits>(kIODirectionOut) | static_cast<IOOptionBits>(kIOMemoryMapperNone) |
                    static_cast<IOOptionBits>(kIOMemoryPersistent), kernel_task);
                if (!job.pinned) result = kIOReturnNoMemory;
            }
        }
        if (!result) {
            __atomic_store_n(&detail, 3U, __ATOMIC_RELEASE);
            result = job.pinned->prepare(kIODirectionOut); job.prepared = !result;
        }
        if (!result) {
            cachedSource = job.source; cachedSource->retain();
            cachedStride = job.plan.sourceStride; cachedWidth = job.plan.width; cachedHeight = job.plan.height;
            cachedLength = job.source->getLength(); cachedBias = job.plan.sourceBias; cachedBytes = job.plan.sourceBytes;
        }
    }
    if (!result) {
        __atomic_store_n(&stage, 5U, __ATOMIC_RELEASE);
        if (!sourcePages(!reuse)) result = kIOReturnBadArgument;
    }
    if (!result) {
        __atomic_store_n(&stage, 6U, __ATOMIC_RELEASE);
        if (!job.sourceHandle) result = FairladyGpuScanoutBindFrame(job.plan.sourceBytes, job.sourcePages,
            unsigned(job.plan.sourceBytes / 4096), &job.sourceHandle, true);
        if (!result && !job.destinationHandle) {
            for (unsigned page = 0; page < job.plan.destinationBytes / 4096; page++)
                job.destinationPages[page] = scanoutPhysical + uint64_t(page) * 4096;
            result = FairladyGpuScanoutBindFrame(job.plan.destinationBytes, job.destinationPages,
                unsigned(job.plan.destinationBytes / 4096), &job.destinationHandle, false);
        }
    }
    __atomic_store_n(&importMilliseconds, elapsedMilliseconds(frameStarted, 9999), __ATOMIC_RELEASE);
    if (!result) {
        __atomic_store_n(&stage, 7U, __ATOMIC_RELEASE);
        const uint64_t gpuStarted = ticks();
        result = FairladyGpuScanoutFrame(job.destinationHandle, job.sourceHandle, job.plan, &safe);
        __atomic_store_n(&gpuMilliseconds, elapsedMilliseconds(gpuStarted, 9999), __ATOMIC_RELEASE);
    }
    if (!result) {
        __atomic_store_n(&stage, 8U, __ATOMIC_RELEASE);
        const uint64_t verifyStarted = ticks();
        for (unsigned index = 0; index < job.plan.bands; index++) {
            FairladyGpuScanoutBand band = {};
            if (!gpuScanoutBand(job.plan, index, &band) || !verifyBand(band, frames < 2)) {
                result = kIOReturnIOError; break;
            }
            __atomic_add_fetch(&bandsDone, 1U, __ATOMIC_RELEASE);
        }
        __atomic_store_n(&verifyMilliseconds, elapsedMilliseconds(verifyStarted, 9999), __ATOMIC_RELEASE);
    }
    if (result) __atomic_store_n(&failedStage, __atomic_load_n(&stage, __ATOMIC_ACQUIRE), __ATOMIC_RELEASE);
    if (locked && !FairladyGpuVmHealthy()) safe = false;
    if (safe && result && locked && !releaseHandles()) {
        safe = false; result = kIOReturnError;
        __atomic_store_n(&failedStage, 13U, __ATOMIC_RELEASE);
    }
    if (locked) FairladyGpuScanoutEnd(safe);
    __atomic_store_n(&error, uint32_t(result), __ATOMIC_RELEASE);
    if (!safe) {
        __atomic_store_n(&held, 1U, __ATOMIC_RELEASE); __atomic_store_n(&disabled, 1U, __ATOMIC_RELEASE); __atomic_store_n(&stage, 11U, __ATOMIC_RELEASE);
        return;
    }
    if (!result) {
        const uint32_t milliseconds = elapsedMilliseconds(frameStarted, 999999);
        __atomic_store_n(&frameMilliseconds, milliseconds, __ATOMIC_RELEASE);
        if (milliseconds > peakMilliseconds) __atomic_store_n(&peakMilliseconds, milliseconds, __ATOMIC_RELEASE);
        __atomic_add_fetch(&frames, 1U, __ATOMIC_RELEASE); __atomic_add_fetch(&verified, 1U, __ATOMIC_RELEASE);
        __atomic_store_n(&stage, 9U, __ATOMIC_RELEASE);
    } else { __atomic_store_n(&disabled, 1U, __ATOMIC_RELEASE); __atomic_store_n(&stage, 10U, __ATOMIC_RELEASE); }
    if (!fairlady_gpu_scanout_allowed()) { __atomic_store_n(&held, 1U, __ATOMIC_RELEASE); __atomic_store_n(&disabled, 1U, __ATOMIC_RELEASE); __atomic_store_n(&stage, 12U, __ATOMIC_RELEASE); return; }
    IOService *display = job.display;
    job.source->release(); job.source = nullptr; job.display = nullptr;
    __atomic_store_n(&scanoutGate, 0U, __ATOMIC_RELEASE);
    native_legacy_gpu_complete(display, int(result));
    display->release();
}
}

extern "C" int fairlady_gpu_scanout_allowed(void)
{
    return !__atomic_load_n(&stopped, __ATOMIC_ACQUIRE) && boot_progress_gpu_scanout_allowed();
}

bool FairladyGpuScanoutArm(volatile uint32_t *fence, uint32_t stamp)
{
    if (!fence || !stamp || !fairlady_gpu_scanout_allowed() || __atomic_load_n(&active, __ATOMIC_ACQUIRE)) return false;
    activeFence = fence; activeStamp = stamp;
    __atomic_store_n(&active, 1U, __ATOMIC_RELEASE);
    if (!fairlady_gpu_scanout_allowed()) { __atomic_store_n(&active, 0U, __ATOMIC_RELEASE); return false; }
    return true;
}

void FairladyGpuScanoutDisarm() { __atomic_store_n(&active, 0U, __ATOMIC_RELEASE); }

extern "C" void fairlady_gpu_scanout_panic(void)
{
    __atomic_store_n(&stopped, 1U, __ATOMIC_RELEASE);
    if (!__atomic_load_n(&active, __ATOMIC_ACQUIRE)) return;
    const uint64_t frequency = clockFrequency();
    if (frequency < 1000 || frequency > 2000000000ULL) return;
    const uint64_t started = ticks();
    const volatile uint32_t *fence = activeFence;
    const uint32_t stamp = activeStamp;
    while (ticks() - started < frequency / 4) {
        __asm__ volatile("dsb sy" ::: "memory");
        if (fence && *fence == stamp) return;
    }
}

bool FairladyGpuScanoutRegister(IOMemoryMap *mapping, uint32_t width, uint32_t height, uint64_t stride)
{
    unsigned enable = 0, early = 1;
    PE_parse_boot_argn("fairlady-gpu-scanout", &enable, sizeof(enable));
    PE_parse_boot_argn("sheng-early-retire", &early, sizeof(early));
    if (enable != 1 || early || !mapping || scanoutMapping || !mapping->getVirtualAddress()) return false;
    const uint64_t physical = mapping->getPhysicalAddress(), bytes = mapping->getLength();
    FairladyGpuScanoutPlan plan;
    if (!physical || (physical & 4095) || physical >= (UINT64_C(1) << 36) ||
        bytes > (UINT64_C(1) << 36) - physical ||
        !gpuScanoutPlan(width, height, stride, bytes, stride, bytes, &plan)) return false;
    scanoutCall = thread_call_allocate(runFrame, nullptr);
    if (!scanoutCall) return false;
    mapping->retain(); scanoutMapping = mapping;
    scanoutPhysical = physical; scanoutBytes = bytes; scanoutStride = stride;
    scanoutWidth = width; scanoutHeight = height; __atomic_store_n(&stage, 1U, __ATOMIC_RELEASE);
    return true;
}

static bool scanoutRefused()
{
    __atomic_add_fetch(&fallbacks, 1U, __ATOMIC_RELEASE);
    return false;
}

bool FairladyGpuScanoutOffer(void *display, IOMemoryDescriptor *source, uint64_t stride,
    uint32_t width, uint32_t height)
{
    if (!scanoutMapping || !scanoutCall || __atomic_load_n(&disabled, __ATOMIC_ACQUIRE) ||
        !display || !source || !static_cast<IOService *>(display)->getWorkLoop() || width != scanoutWidth || height != scanoutHeight || !fairlady_gpu_scanout_allowed()) return scanoutRefused();
    unsigned expected = 0;
    if (!__atomic_compare_exchange_n(&scanoutGate, &expected, 1U, false, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) return scanoutRefused();
    FairladyGpuScanoutPlan plan = {};
    if (!gpuScanoutPlan(width, height, stride, source->getLength(), scanoutStride, scanoutBytes, &plan) ||
        !FairladyGpuScanoutReady()) {
        __atomic_store_n(&scanoutGate, 0U, __ATOMIC_RELEASE); return scanoutRefused();
    }
    job.source = source; job.display = static_cast<IOService *>(display); job.plan = plan;
    source->retain(); job.display->retain(); __atomic_add_fetch(&offers, 1U, __ATOMIC_RELEASE); __atomic_store_n(&stage, 2U, __ATOMIC_RELEASE);
    fairlady_gpu_present_disable();
    thread_call_enter(scanoutCall);
    return true;
}

void FairladyGpuScanoutFallback(int status) { __atomic_add_fetch(&fallbacks, 1U, __ATOMIC_RELEASE); if (status) __atomic_store_n(&error, uint32_t(status), __ATOMIC_RELEASE); }

extern "C" int fairlady_gpu_scanout_line(char *buffer, size_t capacity)
{
    if (!buffer || !capacity || !scanoutMapping ||
        (!__atomic_load_n(&offers, __ATOMIC_ACQUIRE) && !FairladyGpuScanoutReady())) return 0;
    if (!__atomic_load_n(&error, __ATOMIC_ACQUIRE) && !__atomic_load_n(&held, __ATOMIC_ACQUIRE) &&
        __atomic_load_n(&frames, __ATOMIC_ACQUIRE)) {
        snprintf(buffer, capacity, "GPUD n=%u ms=%u/%u t=%u/%u/%u r=%u w=%u h=0",
            __atomic_load_n(&frames, __ATOMIC_ACQUIRE), __atomic_load_n(&frameMilliseconds, __ATOMIC_ACQUIRE),
            __atomic_load_n(&peakMilliseconds, __ATOMIC_ACQUIRE), __atomic_load_n(&importMilliseconds, __ATOMIC_ACQUIRE),
            __atomic_load_n(&gpuMilliseconds, __ATOMIC_ACQUIRE), __atomic_load_n(&verifyMilliseconds, __ATOMIC_ACQUIRE),
            __atomic_load_n(&cacheHit, __ATOMIC_ACQUIRE), FairladyGpuScanoutWraps());
        return 1;
    }
    snprintf(buffer, capacity, "GPUD n=%u b=%u s=%u/%u/%x d=%u/%u a=%x h=%u",
        __atomic_load_n(&frames, __ATOMIC_ACQUIRE), __atomic_load_n(&bandsDone, __ATOMIC_ACQUIRE),
        __atomic_load_n(&stage, __ATOMIC_ACQUIRE),
        __atomic_load_n(&failedStage, __ATOMIC_ACQUIRE), __atomic_load_n(&error, __ATOMIC_ACQUIRE),
        __atomic_load_n(&detail, __ATOMIC_ACQUIRE), __atomic_load_n(&pageDetail, __ATOMIC_ACQUIRE),
        __atomic_load_n(&attributeDetail, __ATOMIC_ACQUIRE), __atomic_load_n(&held, __ATOMIC_ACQUIRE));
    return 1;
}
