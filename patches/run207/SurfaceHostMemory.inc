#include <algorithm>
#include <array>
#include <initializer_list>
#include <IOKit/IOReturn.h>
#include "GpuTaskImport.h"
#include "GpuSurfaceCache.h"

task_t kernel_task = reinterpret_cast<task_t>(1);
task_t current_task() { return reinterpret_cast<task_t>(2); }
using IOOptionBits = unsigned;
using IOByteCount = uint64_t;
enum { kIODirectionInOut = 1, kIOMemoryMapperNone = 2, kIOMemoryPersistent = 4 };

struct HostValue { unsigned kind; };
struct HostNumber : HostValue { int64_t value; };
struct HostDictionary : HostValue { std::map<const void *, int64_t> values; };
struct HostSurface : HostValue {
    std::map<const void *, int64_t> values;
    unsigned identity, references, pins, kernelReferences;
    bool locked;
    bool contiguous = false;
    uint64_t allocationBytes;
    alignas(4096) uint32_t cpu[FGPU_MAX_RESOURCE_BYTES / 4] = {};
    uint32_t device[FGPU_MAX_RESOURCE_BYTES / 4] = {}, cached[FGPU_MAX_RESOURCE_BYTES / 4] = {};
    uint64_t physical[FGPU_MAX_RESOURCE_PAGES];
};
static std::vector<HostSurface *> hostSurfaces;
static unsigned descriptorCreates, descriptorPrepares, descriptorCompletes, descriptorReleases, surfaceReleases;
static unsigned cacheOperations, cacheBarriers, cachePins, cacheDepth, cacheMode;
static size_t cacheLine = 64;
static bool failDescriptor, readOnlyDescriptor;
static int failComplete;
static unsigned shortSegment = UINT32_MAX;
static unsigned surfaceFault, numberCreates;
static uint64_t surfaceResult;
extern "C" uint64_t fairlady_gpu_surface_result(void) { return surfaceResult; }

static HostSurface *hostSurfaceForPhysical(uint64_t physical, unsigned *page)
{
    if (physical < 0x3000000 || (physical & 4095)) return nullptr;
    const unsigned identity = unsigned((physical - 0x3000000) / 0x1000000);
    const uint64_t offset = (physical - 0x3000000) % 0x1000000;
    auto *surface = identity < hostSurfaces.size() ? hostSurfaces[identity] : nullptr;
    const unsigned index = unsigned(offset / (surface && surface->contiguous ? 4096 : 8192));
    if (!surface || index >= surface->allocationBytes / 4096 || surface->physical[index] != physical) return nullptr;
    if (page) *page = index;
    return surface;
}
static void hostMaybeDestroy(HostSurface *surface)
{
    if (surface->references || surface->kernelReferences || surface->pins) return;
    assert(hostSurfaces[surface->identity] == surface);
    hostSurfaces[surface->identity] = nullptr;
    delete surface;
    surfaceReleases++;
}
struct ImportCachePort {
    uint64_t base() const { return 0x1000000; }
    uint64_t bytes() const { return UINT64_C(0x100000000); }
    bool cacheable(uint64_t physical) const { return cacheMode != 1 && hostSurfaceForPhysical(physical, nullptr); }
    volatile uint32_t *alias(uint64_t physical)
    {
        unsigned page = 0;
        auto *surface = hostSurfaceForPhysical(physical, &page);
        return surface && cacheMode != 2 ? surface->cpu + page * 1024 : nullptr;
    }
    void pin() { assert(!cacheDepth); cacheDepth++; cachePins++; }
    void unpin() { assert(cacheDepth == 1); cacheDepth--; }
    size_t lineBytes() { return cacheLine; }
    void barrier() { assert(cacheDepth == 1); cacheBarriers++; }
    void maintain(uintptr_t address)
    {
        assert(cacheDepth == 1);
        cacheOperations++;
        if (cacheMode == 3) return;
        for (auto *surface : hostSurfaces) if (surface && address >= uintptr_t(surface->cpu) &&
            address - uintptr_t(surface->cpu) <= sizeof(surface->cpu) - cacheLine) {
            const unsigned first = unsigned((address - uintptr_t(surface->cpu)) / 4);
            for (unsigned index = first; index < first + cacheLine / 4; index++) {
                if (surface->cpu[index] != surface->cached[index]) surface->device[index] = surface->cpu[index];
                surface->cpu[index] = surface->cached[index] = surface->device[index];
            }
            return;
        }
        assert(false);
    }
};

class IOMemoryDescriptor {
    HostSurface *surface;
public:
    explicit IOMemoryDescriptor(HostSurface *value) : surface(value) { surface->kernelReferences++; }
    static IOMemoryDescriptor *withAddressRange(uint64_t address, uint64_t bytes, IOOptionBits options, task_t task)
    {
        assert(task == current_task() && bytes && !(bytes & 4095) && bytes <= FGPU_MAX_RESOURCE_BYTES);
        assert(options == (kIODirectionInOut | kIOMemoryMapperNone | kIOMemoryPersistent));
        descriptorCreates++;
        if (failDescriptor) return nullptr;
        for (auto *surface : hostSurfaces) if (surface && address == uintptr_t(surface->cpu) && bytes == surface->allocationBytes)
            return new IOMemoryDescriptor(surface);
        return nullptr;
    }
    IOReturn prepare()
    {
        descriptorPrepares++;
        if (readOnlyDescriptor) return kIOReturnNotPermitted;
        surface->pins++;
        return kIOReturnSuccess;
    }
    IOReturn complete()
    {
        descriptorCompletes++;
        if (failComplete) return kIOReturnError;
        assert(surface->pins);
        surface->pins--;
        return kIOReturnSuccess;
    }
    void release()
    {
        assert(surface->kernelReferences);
        surface->kernelReferences--;
        descriptorReleases++;
        hostMaybeDestroy(surface);
        delete this;
    }
    uint64_t getLength() { return surface->allocationBytes; }
    uint64_t getPhysicalSegment(uint64_t offset, IOByteCount *length, IOOptionBits options)
    {
        assert(!(offset % 4096) && offset < surface->allocationBytes && options == kIOMemoryMapperNone);
        *length = offset / 4096 == shortSegment ? 4095 : 4096;
        return surface->physical[offset / 4096];
    }
};

#include "TaskImportApi.inc"

extern "C" {
extern const unsigned char kCFTypeDictionaryKeyCallBacks[] = {0};
extern const unsigned char kCFTypeDictionaryValueCallBacks[] = {0};
const void *kIOSurfaceWidth = reinterpret_cast<void *>(10);
const void *kIOSurfaceHeight = reinterpret_cast<void *>(11);
const void *kIOSurfaceBytesPerRow = reinterpret_cast<void *>(12);
const void *kIOSurfaceBytesPerElement = reinterpret_cast<void *>(13);
const void *kIOSurfacePixelFormat = reinterpret_cast<void *>(14);
const void *kIOSurfaceAllocSize = reinterpret_cast<void *>(15);
const void *kIOSurfaceCacheMode = reinterpret_cast<void *>(16);
void *CFDictionaryCreateMutable(void *allocator, long capacity, const void *keys, const void *values)
{
    assert(!allocator && !capacity && keys == kCFTypeDictionaryKeyCallBacks && values == kCFTypeDictionaryValueCallBacks);
    numberCreates = 0;
    if (surfaceFault == 1) return nullptr;
    return new HostDictionary{{1}, {}};
}
void *CFNumberCreate(void *allocator, int type, const void *value)
{
    assert(!allocator && type == 4 && value);
    if (++numberCreates == 4 && surfaceFault == 2) return nullptr;
    return new HostNumber{{2}, *static_cast<const int64_t *>(value)};
}
void CFDictionarySetValue(void *dictionary, const void *key, const void *number)
{
    auto *value = static_cast<HostNumber *>(const_cast<void *>(number));
    assert(value->kind == 2);
    static_cast<HostDictionary *>(dictionary)->values[key] = value->value;
}
void CFRelease(const void *value)
{
    assert(value);
    switch (static_cast<const HostValue *>(value)->kind) {
    case 1: delete static_cast<const HostDictionary *>(value); break;
    case 2: delete static_cast<const HostNumber *>(value); break;
    case 3: {
        auto *surface = static_cast<HostSurface *>(const_cast<void *>(value));
        assert(surface->references);
        surface->references--;
        hostMaybeDestroy(surface);
        break;
    }
    default: assert(false);
    }
}
void *IOSurfaceCreate(void *dictionary)
{
    auto *values = static_cast<HostDictionary *>(dictionary);
    assert(values->kind == 1 && values->values.size() == 7);
    if (surfaceFault == 3) { surfaceResult = (UINT64_C(1) << 32) | 0xe00002e2U; return nullptr; }
    if (surfaceFault == 4) return nullptr;
    auto *surface = new HostSurface{};
    surface->kind = 3;
    surface->values = values->values;
    surface->identity = unsigned(hostSurfaces.size());
    surface->references = 1;
    surface->allocationBytes = uint64_t(surface->values[kIOSurfaceAllocSize]);
    assert(surface->allocationBytes && surface->allocationBytes <= FGPU_MAX_RESOURCE_BYTES);
    for (unsigned index = 0; index < surface->allocationBytes / 4096; index++)
        surface->physical[index] = 0x3000000 + surface->identity * UINT64_C(0x1000000) + index * 0x2000;
    hostSurfaces.push_back(surface);
    return surface;
}
void *IOSurfaceGetBaseAddress(void *value) { return static_cast<HostSurface *>(value)->cpu; }
size_t IOSurfaceGetWidth(void *value) { return size_t(static_cast<HostSurface *>(value)->values[kIOSurfaceWidth]); }
size_t IOSurfaceGetHeight(void *value) { return size_t(static_cast<HostSurface *>(value)->values[kIOSurfaceHeight]); }
size_t IOSurfaceGetBytesPerRow(void *value) { return size_t(static_cast<HostSurface *>(value)->values[kIOSurfaceBytesPerRow]); }
size_t IOSurfaceGetBytesPerElement(void *value) { return size_t(static_cast<HostSurface *>(value)->values[kIOSurfaceBytesPerElement]); }
size_t IOSurfaceGetAllocSize(void *value) { return size_t(static_cast<HostSurface *>(value)->values[kIOSurfaceAllocSize]); }
uint32_t IOSurfaceGetPixelFormat(void *value) { return uint32_t(static_cast<HostSurface *>(value)->values[kIOSurfacePixelFormat]); }
uint32_t IOSurfaceLock(void *value, uint32_t options, uint32_t *seed)
{
    auto *surface = static_cast<HostSurface *>(value);
    assert(options <= 1 && !seed && !surface->locked);
    if (surfaceFault == 8) return 0x35;
    if (surfaceFault == 10) { surfaceResult = (UINT64_C(3) << 32) | 0x35; return 0x35; }
    surface->locked = true;
    return 0;
}
uint32_t IOSurfaceUnlock(void *value, uint32_t options, uint32_t *seed)
{
    auto *surface = static_cast<HostSurface *>(value);
    assert(options <= 1 && !seed && surface->locked);
    if (surfaceFault == 9) return 0x35;
    if (surfaceFault == 11) { surfaceResult = (UINT64_C(4) << 32) | 0x35; return 0x35; }
    surface->locked = false;
    return 0;
}
}

