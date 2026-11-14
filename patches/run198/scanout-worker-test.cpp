#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <vector>
#include "GpuScanout.h"
#include "GpuScanoutSourceCache.h"

using IOByteCount = uint64_t;
using IOOptionBits = unsigned;
using thread_call_param_t = void *;
using thread_call_t = void (*)(void *, void *);
enum { kIODirectionOut = 4, kIOMemoryMapperNone = 2, kIOReturnIOError = 50,
    kIOMapAnywhere = 8, kIOMapReadOnly = 16, kIOMemoryPersistent = 32 };
static void *kernel_task = reinterpret_cast<void *>(1);
static unsigned binds, maps, unmaps, frameSubmits;
static unsigned fault, completes, callbacks, copies, releases, prepares, gpuEnds, gpuHeld, disables, cacheOperations, beginCalls, sleeps;
static bool ready = true, allowed = true, queued;
static uint64_t mockTime;
static unsigned nextBacking;
static bool forceFailure;
static std::vector<uint32_t *> allocatedPages;
static uint32_t mockWraps;
static int callbackStatus;
static std::map<uint64_t, uint32_t *> physicalPages;
static uint64_t gPhysBase = 0x100000, gPhysSize = 0x10000000;
static thread_call_t callback;
class IOService {
public:
    unsigned references = 1;
    void *getWorkLoop() { return this; }
    void retain() { references++; }
    void release() { assert(references); references--; releases++; }
};
class IOMemoryMap;
class IOMemoryDescriptor : public IOService {
public:
    uint64_t bytes, mapBias = 0;
    bool normalized = false;
    std::vector<uint64_t> pages;
    IOMemoryMap *map(unsigned);
    static IOMemoryDescriptor *withAddressRange(uint64_t, uint64_t, unsigned, void *);
    explicit IOMemoryDescriptor(uint64_t size) : bytes(size)
    {
        const unsigned backing = size ? nextBacking++ : 0;
        for (uint64_t page = 0; page < (bytes + (fault == 14 && bytes ? 4096 : 0)) / 4096; page++) {
            const uint64_t physical = 0x1000000 + uint64_t(backing) * 0x2000000 + page * 8192;
            pages.push_back(physical);
            physicalPages[physical] = static_cast<uint32_t *>(std::aligned_alloc(4096, 4096));
            assert(physicalPages[physical]);
            allocatedPages.push_back(physicalPages[physical]);
            for (unsigned word = 0; word < 1024; word++) physicalPages[physical][word] = uint32_t(page * 1024 + word) | 0xff000000;
        }
    }
    uint64_t getLength() const { return bytes; }
    uint64_t getPhysicalSegment(uint64_t offset, IOByteCount *length, unsigned options)
    {
        assert(normalized && options == kIOMemoryMapperNone && offset < bytes && !(offset & 4095));
        *length = fault == 3 ? 4095 : 4096;
        return pages[offset / 4096];
    }
    IOReturn prepare(unsigned direction) { assert(normalized && direction == kIODirectionOut); prepares++; return fault == 1 ? kIOReturnError : 0; }
    IOReturn complete(unsigned direction) { assert(direction == kIODirectionOut); completes++; return fault == 7 || fault == 26 ? kIOReturnError : 0; }
};
class IOMemoryMap : public IOService {
public:
    uint64_t physical = 0x8000000, bytes, bias = 0;
    uint32_t *host;
    explicit IOMemoryMap(uint64_t size, bool device = true) : bytes(size)
    {
        host = static_cast<uint32_t *>(std::aligned_alloc(4096, bytes));
        assert(host); memset(host, 0xa5, bytes);
        if (device) for (uint64_t page = 0; page < bytes / 4096; page++) physicalPages[physical + page * 4096] = host + page * 1024;
    }
    uint64_t getVirtualAddress() const { return uintptr_t(host) + bias; }
    uint64_t getPhysicalAddress() const { return physical; }
    uint64_t getLength() const { return bytes - bias; }
};
static IOMemoryDescriptor *mappedOriginal;
static std::vector<IOMemoryDescriptor *> normalizedDescriptors;
static std::vector<IOMemoryMap *> sourceMappings;
static std::map<IOMemoryMap *, std::vector<uint64_t>> mappingPages;
IOMemoryMap *IOMemoryDescriptor::map(unsigned options)
{
    assert(!normalized && options == (kIOMapAnywhere | kIOMapReadOnly));
    maps++;
    if (fault == 12) return nullptr;
    mappedOriginal = this;
    auto *mapping = new IOMemoryMap(pages.size() * 4096, false);
    mapping->bias = fault == 14 ? 64 : mapBias;
    for (unsigned index = 0; index < pages.size(); index++)
        memcpy(mapping->host + index * 1024, physicalPages.at(pages[index]), 4096);
    sourceMappings.push_back(mapping);
    mappingPages[mapping] = pages;
    return mapping;
}
IOMemoryDescriptor *IOMemoryDescriptor::withAddressRange(uint64_t address, uint64_t bytes, unsigned options, void *task)
{
    assert(task == kernel_task && options == (kIODirectionOut | kIOMemoryMapperNone | kIOMemoryPersistent));
    assert(!sourceMappings.empty() && address == uintptr_t(sourceMappings.back()->host) && !(bytes & 4095));
    if (fault == 13) return nullptr;
    auto *descriptor = new IOMemoryDescriptor(0);
    descriptor->normalized = true; descriptor->bytes = bytes; descriptor->pages = mappedOriginal->pages;
    normalizedDescriptors.push_back(descriptor);
    return descriptor;
}
struct ScanoutCachePort {
    uint64_t base() { return gPhysBase; }
    uint64_t bytes() { return gPhysSize; }
    unsigned attribute(uint64_t physical) { assert(physicalPages.count(physical)); return fault == 11 ? 0xff : fault == 10 ? 6 : 2; }
    void pin() {}
    void unpin() {}
    size_t lineBytes() { return fault == 21 ? 3 : 64; }
    void barrier() {}
    void maintain(uintptr_t address)
    {
        bool found = false;
        for (auto *mapping : sourceMappings) if (mapping->references && address >= uintptr_t(mapping->host) &&
            address < uintptr_t(mapping->host) + mapping->bytes) found = true;
        assert(found);
        cacheOperations++;
    }
};
static void PE_parse_boot_argn(const char *name, unsigned *value, size_t)
{
    *value = !strcmp(name, "fairlady-gpu-scanout") ? 1 : 0;
}
static thread_call_t thread_call_allocate(thread_call_t action, void *) { callback = action; return action; }
static void thread_call_enter(thread_call_t action) { assert(action == callback && !queued); queued = true; }
extern "C" int boot_progress_gpu_scanout_allowed(void) { return allowed; }
extern "C" void fairlady_gpu_present_disable(void) { disables++; }
extern "C" void native_legacy_gpu_complete(void *display, int status)
{
    assert(display); callbacks++; callbackStatus = status;
}
static uint64_t ticks() { return ++mockTime; }
static uint64_t clockFrequency() { return 1000000; }
static void IOSleep(unsigned milliseconds) { assert(milliseconds == 1); sleeps++; }
uint32_t FairladyGpuScanoutWraps() { return mockWraps; }
bool FairladyGpuScanoutReady() { return ready; }
IOReturn FairladyGpuScanoutBegin(unsigned bands)
{
    assert(bands); beginCalls++;
    if (fault == 15 || (fault == 16 && beginCalls <= 2)) return kIOReturnBusy;
    return fault == 2 ? kIOReturnNotReady : 0;
}
void FairladyGpuScanoutEnd(bool safe) { gpuEnds++; if (!safe) gpuHeld++; }
struct Binding { FgpuLayout layout; std::vector<uint64_t> pages; };
static std::map<uint32_t, Binding> bindings;
static uint32_t nextHandle;
IOReturn FairladyGpuScanoutBind(const FgpuLayout &layout, const uint64_t *pages, unsigned count, uint32_t *handle, bool readonly)
{
    (void)readonly;
    if (fault == 4 && bindings.size() == 1) return kIOReturnError;
    *handle = ++nextHandle;
    bindings[*handle] = {layout, std::vector<uint64_t>(pages, pages + count)};
    return 0;
}
IOReturn FairladyGpuScanoutBindFrame(uint64_t bytes, const uint64_t *pages, unsigned count, uint32_t *handle, bool readonly)
{
    binds++;
    assert(bytes == uint64_t(count) * 4096);
    if ((fault == 4 && !readonly) || fault == 18) return kIOReturnError;
    *handle = ++nextHandle;
    Binding binding = {};
    binding.layout.bytes = bytes;
    binding.pages.assign(pages, pages + count);
    bindings[*handle] = binding;
    return 0;
}
static volatile uint32_t *bindingPixel(const Binding &binding, const FgpuLayout &layout,
    uint64_t base, unsigned row, unsigned column)
{
    const uint64_t relative = base + layout.offset + uint64_t(row) * layout.rowBytes + column * 4;
    return physicalPages.at(binding.pages[relative / 4096]) + (relative & 4095) / 4;
}
IOReturn FairladyGpuScanoutFrame(uint32_t target, uint32_t source, const FairladyGpuScanoutPlan &plan, bool *safe)
{
    frameSubmits++; *safe = fault != 5;
    if (fault == 7 && forceFailure) return kIOReturnError;
    for (auto *mapping : sourceMappings) if (mapping->references)
        for (unsigned page = 0; page < mappingPages.at(mapping).size(); page++)
            memcpy(mapping->host + page * 1024, physicalPages.at(mappingPages.at(mapping)[page]), 4096);
    if (fault == 5) return kIOReturnTimeout;
    if (fault == 8) return kIOReturnError;
    for (unsigned index = 0; index < plan.bands; index++) {
        FairladyGpuScanoutBand band = {};
        assert(gpuScanoutBand(plan, index, &band));
        if (fault == 17 && index == 1) continue;
        copies++;
        for (unsigned row = 0; row < band.rows; row++)
            for (unsigned column = 0; column < plan.width; column++)
                *bindingPixel(bindings.at(target), band.destination, band.destinationOffset, row, column) =
                    *bindingPixel(bindings.at(source), band.source, band.sourceOffset, row, column);
    }
    if (fault == 6) {
        FairladyGpuScanoutBand band = {};
        assert(gpuScanoutBand(plan, 0, &band));
        *bindingPixel(bindings.at(target), band.destination, 0, 0, 0) ^= 1;
    }
    return 0;
}
bool FairladyGpuVmHealthy() { return fault != 18; }
int FairladyGpuBoMap(uint32_t handle, bool map)
{
    assert(!map && bindings.count(handle)); unmaps++;
    return fault == 8 || (fault == 25 && unmaps == 1);
}
bool FairladyGpuBoFree(uint32_t handle) { return bindings.erase(handle) == 1; }

#include "ScanoutWorker.inc"

static void performFrame(IOService &display, IOMemoryDescriptor &source,
    unsigned stride, unsigned width, unsigned height)
{
    assert(FairladyGpuScanoutOffer(&display, &source, stride, width, height));
    assert(queued);
    queued = false; callback(nullptr, nullptr);
}

int main(int argc, char **argv)
{
    for (unsigned attribute : {2U, 6U, 7U, 0xbU, 0x12U, 0x16U, 0x17U}) assert(gpuScanoutSourceAttribute(attribute));
    assert(!gpuScanoutSourceAttribute(0) && !gpuScanoutSourceAttribute(0xff));
    assert(gpuScanoutSourceCached(2) && gpuScanoutSourceCached(0xb) && gpuScanoutSourceCached(0x12));
    assert(!gpuScanoutSourceCached(6) && !gpuScanoutSourceCached(7) && !gpuScanoutSourceCached(0x16));
    assert(argc == 2); fault = unsigned(atoi(argv[1]));
    const unsigned width = fault == 20 ? 1216 : 127, height = fault == 20 ? 2640 : 600;
    const unsigned sourceStride = fault == 20 ? 4928 : 576, destinationStride = fault == 20 ? 4864 : 640;
    const uint64_t sourceBytes = (uint64_t(sourceStride) * height + 4095) & ~UINT64_C(4095);
    const uint64_t destinationBytes = (uint64_t(destinationStride) * height + 4095) & ~UINT64_C(4095);
    IOMemoryMap mapping(destinationBytes);
    IOMemoryDescriptor source(sourceBytes);
    IOService display;
    std::vector<IOMemoryDescriptor *> extraSources;
    assert(FairladyGpuScanoutRegister(&mapping, width, height, destinationStride));
    assert(!FairladyGpuScanoutRegister(&mapping, width, height, destinationStride));
    ready = false;
    assert(!FairladyGpuScanoutOffer(&display, &source, sourceStride, width, height));
    ready = true;
    assert(!FairladyGpuScanoutOffer(&display, &source, sourceStride - 1, width, height));
    assert(FairladyGpuScanoutOffer(&display, &source, sourceStride, width, height));
    assert(source.references == 2 && display.references == 2 && queued && callbacks == 0);
    assert(!FairladyGpuScanoutOffer(&display, &source, sourceStride, width, height));
    queued = false; callback(nullptr, nullptr);
    if (fault == 7) {
        assert(frames == 1 && imports[0].source == &source && !completes);
        forceFailure = true;
        performFrame(display, source, sourceStride, width, height);
    }
    if (fault == 22 || fault == 24 || fault == 25) {
        const unsigned count = fault == 22 ? 3 : 4;
        for (unsigned index = 1; index < count; index++) extraSources.push_back(new IOMemoryDescriptor(sourceBytes));
        const unsigned repeats = fault == 22 ? 257 : fault == 24 ? 9 : 4;
        for (unsigned repeat = 1; repeat < repeats; repeat++) {
            auto &current = repeat % count ? *extraSources[repeat % count - 1] : source;
            physicalPages.at(current.pages[0])[0] ^= 0x00010101;
            performFrame(display, current, sourceStride, width, height);
            if (held) break;
        }
        if (fault == 22) {
            assert(frames == repeats && binds == 4 && prepares == 3 && maps == 3 &&
                !unmaps && !completes && importCount == 3 && cacheHit == 1 && bindings.size() == 4);
        } else if (fault == 24) {
            assert(frames == repeats && binds == repeats + 1 && prepares == repeats &&
                unmaps == repeats - 3 && completes == unmaps && cacheHit == 0 &&
                importCount == 3 && bindings.size() == 4);
        } else {
            assert(frames == 3 && callbacks == 3 && held && disabled && gpuHeld == 1 &&
                candidate.prepared && candidate.source == extraSources.back() && imports[0].prepared);
        }
    } else if (fault == 23 || fault == 26) {
        for (unsigned repeat = 1; repeat < (fault == 23 ? 257U : 2U); repeat++) {
            auto *wrapper = new IOMemoryDescriptor(0);
            wrapper->bytes = source.bytes; wrapper->pages = source.pages;
            extraSources.push_back(wrapper);
            physicalPages.at(source.pages[0])[0] ^= 0x00010101;
            performFrame(display, *wrapper, sourceStride, width, height);
            if (held) break;
        }
        if (fault == 23) {
            assert(frames == 257 && binds == 2 && prepares == 257 && maps == 257 && completes == 256 &&
                !unmaps && importCount == 1 && cacheHit == 2 && bindings.size() == 2 &&
                cacheOperations == unsigned(sourceBytes / 4096) * 64 * 257);
        } else {
            assert(frames == 1 && callbacks == 1 && held && disabled && gpuHeld == 1 &&
                candidate.prepared && candidate.source == extraSources.back() && imports[0].prepared);
        }
    }
    if (fault == 27 || fault == 28) {
        auto *backing = new IOMemoryDescriptor(sourceBytes);
        auto *wrapper = new IOMemoryDescriptor(0);
        wrapper->bytes = source.bytes; wrapper->pages = source.pages;
        const unsigned middle = unsigned(source.pages.size() / 2);
        if (fault == 27) {
            wrapper->pages[middle] = backing->pages[middle];
            physicalPages.at(backing->pages[middle])[0] ^= 0x00123456;
        } else {
            wrapper->pages.push_back(backing->pages.back()); wrapper->mapBias = 64;
        }
        extraSources.push_back(backing); extraSources.push_back(wrapper);
        performFrame(display, *wrapper, sourceStride, width, height);
        assert(frames == 2 && callbacks == 2 && importCount == 2 && cacheHit == 0 &&
            binds == 3 && maps == 2 && prepares == 2 && !unmaps && !completes && !held && !disabled);
    }
    if (fault == 5 || fault == 7 || fault == 8 || fault == 18 || fault == 25 || fault == 26) {
        assert(held && disabled && source.references >= 2 && display.references == 2);
        assert(!FairladyGpuScanoutOffer(&display, &source, sourceStride, width, height));
        assert(gpuHeld == 1);
    } else if (fault && fault != 9 && fault != 10 && fault != 14 && fault != 16 &&
        fault != 20 && fault != 22 && fault != 23 && fault != 24 && fault != 27 && fault != 28) {
        assert(!held && callbacks == 1 && callbackStatus && disabled && bindings.empty());
        assert(source.references == 1 && display.references == 1);
    } else {
        assert(!held && !callbackStatus && display.references == 1);
        if (!fault || fault == 20) {
            assert(callbacks == 1 && source.references == 2 && bindings.size() == 2 &&
                prepares == 1 && !completes && !unmaps && binds == 2 && frameSubmits == 1);
            assert(frames == 1 && bandsDone == job.plan.bands && copies == job.plan.bands);
            const unsigned repeats = fault == 20 ? 3 : 257;
            for (unsigned repeat = 1; repeat < repeats; repeat++) {
                physicalPages.at(source.pages[0])[0] ^= 0x00010101;
                performFrame(display, source, sourceStride, width, height);
            }
            assert(frames == repeats && callbacks == repeats && !disabled && cacheHit == 1 &&
                prepares == 1 && maps == 1 && binds == 2 && !unmaps && !completes && frameSubmits == repeats);
        }
        for (unsigned row = 0; row < height; row++)
            for (unsigned column = width; column < destinationStride / 4; column++)
                assert(mapping.host[(uint64_t(row) * destinationStride) / 4 + column] == 0xa5a5a5a5);
        assert(releaseHandles() && bindings.empty() && source.references == 1 && !candidate.source && !importCount);
        for (const auto &entry : imports) assert(!entry.source && !entry.mapping && !entry.pinned && !entry.handle);
        for (auto *extra : extraSources) assert(extra->references == 1);
    }
    assert(disables >= 1 && gpuEnds <= beginCalls);
    if (callbacks) assert(releases >= 2);
    if (fault == 10) assert(cacheOperations == 0 && attributeDetail == 6);
    if (disabled) assert(failedStage != 0);
    if (!fault) {
        frames = verified = UINT32_MAX; mockWraps = UINT32_MAX;
        frameMilliseconds = peakMilliseconds = 999999;
        importMilliseconds = gpuMilliseconds = verifyMilliseconds = 9999; cacheHit = 2; importCount = 3;
    }
    char line[96]; assert(fairlady_gpu_scanout_line(line, sizeof(line)) && strlen(line) <= 80);
    if (fault == 15) assert(beginCalls == 16 && sleeps == 16 && !maps && !prepares);
    if (fault == 16) assert(beginCalls == 3 && sleeps == 2 && frames == 1);
    volatile uint32_t fence = 0;
    assert(FairladyGpuScanoutArm(&fence, 123));
    assert(!FairladyGpuScanoutArm(&fence, 124));
    if (fault == 9) fence = 123;
    const uint64_t panicStarted = mockTime;
    fairlady_gpu_scanout_panic();
    assert(!fairlady_gpu_scanout_allowed() && !FairladyGpuScanoutArm(&fence, 123));
    assert(mockTime - panicStarted <= 250003 && !queued);
    FairladyGpuScanoutDisarm();
    for (auto *allocation : allocatedPages) free(allocation);
    for (auto *descriptor : normalizedDescriptors) delete descriptor;
    for (auto *extra : extraSources) delete extra;
    for (auto *sourceMapping : sourceMappings) { free(sourceMapping->host); delete sourceMapping; }
    free(mapping.host);
    printf("PASS: actual resident multi-source worker case %u, descriptor/PA-cache reuse, bounded LRU, single frame submit, pixel guards and failed-cleanup retention\n", fault);
}
