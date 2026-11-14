#include <cassert>
#include <cstdio>
#include <cstring>
#include "GmuHfiPrepare.h"

using IOOptionBits = unsigned;
using IOByteCount = size_t;
static constexpr unsigned kIODirectionInOut = 3, kIOMemoryPhysicallyContiguous = 16;
static constexpr unsigned kIOMemoryMapperNone = 0x800, kIOMapInhibitCache = 0x100;
static constexpr unsigned kernel_task = 0, kIOReturnSuccess = 0;
static unsigned lastOptions, cachedZeroCalls;

struct IOBufferMemoryDescriptor {
    alignas(4096) static uint8_t storage[0xa7000];
    static size_t length;
    static IOBufferMemoryDescriptor *inTaskWithOptions(unsigned task, unsigned options, size_t bytes, size_t alignment)
    {
        assert(!task && alignment == 4096 && bytes <= sizeof(storage));
        lastOptions = options;
        length = bytes;
        static IOBufferMemoryDescriptor memory;
        memset(storage, 0xa5, sizeof(storage));
        return &memory;
    }
    unsigned prepare() { return 0; }
    uint64_t getPhysicalSegment(unsigned offset, IOByteCount *contiguous, unsigned options)
    {
        assert(!offset && options == kIOMemoryMapperNone);
        *contiguous = length;
        return 0x130000000;
    }
    void *getBytesNoCopy() { return storage; }
};
alignas(4096) uint8_t IOBufferMemoryDescriptor::storage[0xa7000];
size_t IOBufferMemoryDescriptor::length;

static void checkedBzero(void *buffer, size_t bytes)
{
    assert(!(lastOptions & kIOMapInhibitCache));
    cachedZeroCalls++;
    memset(buffer, 0, bytes);
}

@ALLOCATE@

static void put32(uint8_t *destination, uint32_t value)
{
    for (unsigned index = 0; index < 4; index++) destination[index] = uint8_t(value >> (index * 8));
}

int main()
{
    IOBufferMemoryDescriptor *memory = nullptr;
    uint64_t physical = 0;
    auto *allocated = allocate(0xa7000, &memory, &physical, true);
    assert(allocated && !cachedZeroCalls && (lastOptions & kIOMapInhibitCache));
    for (size_t index = 0; index < 0xa7000; index++) assert(!allocated[index]);
    assert(allocate(65536, &memory, &physical) && cachedZeroCalls == 1);
    assert(!(lastOptions & kIOMapInhibitCache));

    alignas(4) uint8_t destination[64];
    uint8_t source[65];
    for (unsigned index = 0; index < sizeof(source); index++) source[index] = uint8_t(index * 7);
    memset(destination, 0xa5, sizeof(destination));
    assert(gmuZeroHostMemory(destination + 4, 56));
    for (unsigned index = 0; index < sizeof(destination); index++)
        assert(destination[index] == (index >= 4 && index < 60 ? 0 : 0xa5));
    assert(gmuCopyHostMemory(destination + 4, source + 1, 56));
    assert(!memcmp(destination + 4, source + 1, 56));
    uint8_t before[64];
    memcpy(before, destination, sizeof(before));
    assert(!gmuZeroHostMemory(nullptr, 4));
    assert(!gmuZeroHostMemory(destination + 1, 4));
    assert(!gmuZeroHostMemory(destination, 3));
    assert(!gmuCopyHostMemory(destination, nullptr, 4));
    assert(!gmuCopyHostMemory(destination + 1, source, 4));
    assert(!gmuCopyHostMemory(destination, source, 3));
    assert(gmuZeroHostMemory(destination, 0));
    assert(gmuCopyHostMemory(destination, source, 0));
    assert(!memcmp(before, destination, sizeof(before)));

    FairladyGmuMemoryPlan plan = {};
    plan.count = 1;
    plan.bytes = 16;
    plan.regions[0] = {0x60000000, 16, 0};
    uint8_t image[36] = {};
    put32(image, 0x60000000);
    put32(image + 8, 1);
    put32(image + 12, 16);
    put32(image + 16, 0x60000000);
    put32(image + 20, 4);
    put32(image + 32, 0x98765432);
    assert(!gmuMemoryPlan(image, sizeof(image), &plan));
    assert(gmuCopyDdr(image, sizeof(image), plan, allocated, 0xa7000));
    assert(fairlady_gmu_seq::loadLe32(allocated) == 0x98765432);
    put32(image + 16, 0x60000001);
    assert(!gmuCopyDdr(image, sizeof(image), plan, allocated, 0xa7000));
    assert(gmuMemoryPlan(image, sizeof(image), &plan) == 8);

    alignas(4) uint8_t boot[20480];
    memset(boot, 0xa5, sizeof(boot));
    FairladyGmuHfiLayout layout = {0, 0, 0, 0, 0x60018000, 0, 0x60019000, 4096};
    assert(gmuInitializeBootMemory(boot, sizeof(boot), layout));
    layout.vrbOffset = 1;
    assert(!gmuInitializeBootMemory(boot, sizeof(boot), layout));
    layout.vrbOffset = 0;
    layout.traceOffset = 4097;
    assert(!gmuInitializeBootMemory(boot, sizeof(boot), layout));
    puts("PASS: actual NC allocator avoids bzero; aligned volatile32 zero/copy/readback and invalid-access refusals");
}
