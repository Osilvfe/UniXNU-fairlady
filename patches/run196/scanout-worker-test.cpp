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
static unsigned fault, completes, callbacks, copies, releases, prepares, gpuEnds, gpuHeld, disables, cacheOperations, beginCalls, sleeps;
static bool ready = true, allowed = true, queued;
static uint64_t mockTime;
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
    uint64_t bytes;
    bool normalized = false;
    std::vector<uint64_t> pages;
    IOMemoryMap *map(unsigned);
    static IOMemoryDescriptor *withAddressRange(uint64_t, uint64_t, unsigned, void *);
    explicit IOMemoryDescriptor(uint64_t size) : bytes(size)
    {
        for (uint64_t page = 0; page < (bytes + (fault == 14 && bytes ? 4096 : 0)) / 4096; page++) {
            const uint64_t physical = 0x1000000 + page * 8192;
            pages.push_back(physical);
            physicalPages[physical] = static_cast<uint32_t *>(std::aligned_alloc(4096, 4096));
            assert(physicalPages[physical]);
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
    IOReturn complete(unsigned direction) { assert(direction == kIODirectionOut); completes++; return fault == 7 ? kIOReturnError : 0; }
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
IOMemoryMap *IOMemoryDescriptor::map(unsigned options)
{
    assert(!normalized && options == (kIOMapAnywhere | kIOMapReadOnly));
    if (fault == 12) return nullptr;
    mappedOriginal = this;
    auto *mapping = new IOMemoryMap(pages.size() * 4096, false);
    mapping->bias = fault == 14 ? 64 : 0;
    for (unsigned index = 0; index < pages.size(); index++)
        memcpy(mapping->host + index * 1024, physicalPages.at(pages[index]), 4096);
    sourceMappings.push_back(mapping);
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
    size_t lineBytes() { return 64; }
    void barrier() {}
    void maintain(uintptr_t address)
    {
        assert(address >= uintptr_t(sourceMappings.back()->host) && address < uintptr_t(sourceMappings.back()->host) + sourceMappings.back()->bytes);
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
    assert(readonly == bindings.empty());
    if (fault == 4 && bindings.size() == 1) return kIOReturnError;
    *handle = ++nextHandle;
    bindings[*handle] = {layout, std::vector<uint64_t>(pages, pages + count)};
    return 0;
}
static volatile uint32_t *bindingPixel(const Binding &binding, unsigned row, unsigned column)
{
    const uint64_t relative = binding.layout.offset + uint64_t(row) * binding.layout.rowBytes + column * 4;
    return physicalPages.at(binding.pages[relative / 4096]) + (relative & 4095) / 4;
}
IOReturn FairladyGpuScanoutCopy(uint32_t target, uint32_t source, const FgpuLayout &destination, const FgpuLayout &, bool *safe)
{
    copies++; *safe = fault != 5;
    if (fault == 5) return kIOReturnTimeout;
    for (unsigned row = 0; row < destination.height; row++)
        for (unsigned column = 0; column < destination.width; column++)
            *bindingPixel(bindings.at(target), row, column) = *bindingPixel(bindings.at(source), row, column);
    if (fault == 6) *bindingPixel(bindings.at(target), 0, 0) ^= 1;
    return 0;
}
bool FairladyGpuVmHealthy() { return true; }
int FairladyGpuBoMap(uint32_t handle, bool map) { assert(!map && bindings.count(handle)); return fault == 8; }
bool FairladyGpuBoFree(uint32_t handle) { return bindings.erase(handle) == 1; }

#include "ScanoutWorker.inc"

int main(int argc, char **argv)
{
    for (unsigned attribute : {2U, 6U, 7U, 0xbU, 0x12U, 0x16U, 0x17U}) assert(gpuScanoutSourceAttribute(attribute));
    assert(!gpuScanoutSourceAttribute(0) && !gpuScanoutSourceAttribute(0xff));
    assert(gpuScanoutSourceCached(2) && gpuScanoutSourceCached(0xb) && gpuScanoutSourceCached(0x12));
    assert(!gpuScanoutSourceCached(6) && !gpuScanoutSourceCached(7) && !gpuScanoutSourceCached(0x16));
    assert(argc == 2); fault = unsigned(atoi(argv[1]));
    const unsigned width = 127, height = 300, sourceStride = 576, destinationStride = 640;
    const uint64_t sourceBytes = (uint64_t(sourceStride) * height + 4095) & ~UINT64_C(4095);
    const uint64_t destinationBytes = (uint64_t(destinationStride) * height + 4095) & ~UINT64_C(4095);
    IOMemoryMap mapping(destinationBytes);
    IOMemoryDescriptor source(sourceBytes);
    IOService display;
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
    if (fault == 5 || fault == 7 || fault == 8) {
        assert(held && disabled && !callbacks && source.references == 2 && display.references == 2);
        assert(!FairladyGpuScanoutOffer(&display, &source, sourceStride, width, height));
        assert(fault == 7 ? gpuEnds == 1 : gpuHeld == 1);
    } else {
        assert(!held && callbacks == 1 && source.references == 1 && display.references == 1 && bindings.empty());
        assert(fault && fault != 9 && fault != 10 && fault != 14 && fault != 16 ? callbackStatus != 0 : callbackStatus == 0);
        if (!fault) {
            assert(frames == 1 && bandsDone == 2 && copies == 2);
            for (unsigned repeat = 1; repeat < 257; repeat++) {
                assert(FairladyGpuScanoutOffer(&display, &source, sourceStride, width, height));
                queued = false; callback(nullptr, nullptr);
            }
            assert(frames == 257 && callbacks == 257);
            assert(!disabled);
            for (unsigned row = 0; row < height; row++)
                for (unsigned column = width; column < destinationStride / 4; column++)
                    assert(mapping.host[(uint64_t(row) * destinationStride) / 4 + column] == 0xa5a5a5a5);
        }
    }
    assert(disables >= 1);
    if (fault != 12 && fault != 13) assert(prepares >= 1);
    if (fault != 1 && fault != 12 && fault != 13) assert(completes >= (fault == 5 || fault == 8 ? 0U : 1U));
    if (!held) assert(releases >= 2);
    if (fault == 10) assert(cacheOperations == 0 && attributeDetail == 6);
    if (fault && fault != 9 && fault != 10 && fault != 14 && fault != 16) assert(failedStage != 0);
    if (!fault) {
        frames = verified = UINT32_MAX; mockWraps = UINT32_MAX;
        frameMilliseconds = peakMilliseconds = 999999;
    }
    char line[96]; assert(fairlady_gpu_scanout_line(line, sizeof(line)) && strlen(line) <= 80);
    if (fault == 15) assert(beginCalls == 16 && sleeps == 16);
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
    for (auto physical : source.pages) free(physicalPages.at(physical));
    for (auto *descriptor : normalizedDescriptors) delete descriptor;
    for (auto *sourceMapping : sourceMappings) { free(sourceMapping->host); delete sourceMapping; }
    free(mapping.host);
    printf("PASS: actual async display worker case %u, lifetime/retirement, bands, pixel check, safe fallback versus held DMA, continuous operation, bounded busy wait and panic fence wait\n", fault);
}
