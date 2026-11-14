#include <cassert>
#include <cstdint>
#include <cstdio>
#include <initializer_list>

using IOReturn = int;
using IOOptionBits = unsigned;
using IOByteCount = uint64_t;
using task_t = void *;
enum { kIOReturnSuccess, kIOReturnBusy, kIOReturnNotPermitted, kIOReturnBadArgument,
    kIOReturnNoMemory, kIOReturnUnsupported, kIOReturnNotReady, kIOReturnNoResources };
enum { kIODirectionInOut = 1, kIOMemoryMapperNone = 2, kIOMemoryPersistent = 4 };
static task_t kernel_task = reinterpret_cast<task_t>(1);
static task_t current_task() { return reinterpret_cast<task_t>(2); }
static unsigned created, prepared, completed, released, walked;
static bool failCreate;
static IOReturn prepareStatus, completeStatus;
static uint64_t actualLength = 16384;
static uint64_t physicalPages[] = {0x810000000, 0x820000000, 0x830000000, 0x840000000};
static unsigned shortPage = 4;

class IOMemoryDescriptor {
public:
    static IOMemoryDescriptor *withAddressRange(uint64_t address, uint64_t bytes, IOOptionBits options, task_t task)
    {
        assert(address == 0x100000000 && bytes == 16384 && task == current_task());
        assert(options == (kIODirectionInOut | kIOMemoryMapperNone | kIOMemoryPersistent));
        created++;
        return failCreate ? nullptr : new IOMemoryDescriptor;
    }
    IOReturn prepare() { prepared++; return prepareStatus; }
    IOReturn complete() { completed++; return completeStatus; }
    void release() { released++; delete this; }
    uint64_t getLength() { return actualLength; }
    uint64_t getPhysicalSegment(uint64_t offset, IOByteCount *length, IOOptionBits options)
    {
        assert(!(offset % 4096) && offset / 4096 < 4 && options == kIOMemoryMapperNone);
        walked++;
        *length = offset / 4096 == shortPage ? 4095 : 4096;
        return physicalPages[offset / 4096];
    }
};

@HEADER@
@IMPLEMENTATION@

static IOReturn bind(FairladyGpuTaskImport &state)
{
    return FairladyGpuTaskImportBind(state, current_task(), 0x100000000, 16384, 36);
}

int main()
{
    FairladyGpuTaskImport state = {};
    assert(FairladyGpuTaskImportAcquire(state) == kIOReturnNotReady);
    assert(FairladyGpuTaskImportRetire(state, true) == kIOReturnBadArgument);
    assert(FairladyGpuTaskImportBind(state, nullptr, 0x100000000, 16384, 36) == kIOReturnNotPermitted);
    assert(FairladyGpuTaskImportBind(state, kernel_task, 0x100000000, 16384, 36) == kIOReturnNotPermitted);
    assert(FairladyGpuTaskImportBind(state, reinterpret_cast<task_t>(3), 0x100000000, 16384, 36) == kIOReturnNotPermitted);
    assert(FairladyGpuTaskImportBind(state, current_task(), 0, 16384, 36) == kIOReturnBadArgument);
    assert(FairladyGpuTaskImportBind(state, current_task(), 1, 16384, 36) == kIOReturnBadArgument);
    assert(FairladyGpuTaskImportBind(state, current_task(), UINT64_MAX - 4095, 16384, 36) == kIOReturnBadArgument);
    assert(FairladyGpuTaskImportBind(state, current_task(), 0x100000000, 4096, 36) == kIOReturnBadArgument);
    assert(FairladyGpuTaskImportBind(state, current_task(), 0x100000000, 16384, 48) == kIOReturnBadArgument);
    assert(!created);
    failCreate = true;
    assert(bind(state) == kIOReturnNoMemory && !state.descriptor);
    failCreate = false;
    prepareStatus = kIOReturnNotPermitted;
    assert(bind(state) == prepareStatus && !state.descriptor && released == 1 && !completed);
    prepareStatus = kIOReturnSuccess;
    actualLength--;
    assert(bind(state) == kIOReturnUnsupported && !state.descriptor && completed == 1);
    actualLength++;
    for (unsigned index = 0; index < 4; index++) {
        const uint64_t original = physicalPages[index];
        for (uint64_t invalid : {UINT64_C(0), UINT64_C(1), UINT64_C(1) << 36}) {
            physicalPages[index] = invalid;
            assert(bind(state) == kIOReturnUnsupported && !state.descriptor);
        }
        physicalPages[index] = original;
        shortPage = index;
        assert(bind(state) == kIOReturnUnsupported && !state.descriptor);
        shortPage = 4;
    }
    physicalPages[3] = physicalPages[0];
    assert(bind(state) == kIOReturnUnsupported && !state.descriptor);
    physicalPages[3] = 0x840000000;
    assert(bind(state) == kIOReturnSuccess && state.prepared && !state.quarantined);
    const unsigned oldReleased = released;
    assert(bind(state) == kIOReturnBusy && released == oldReleased);
    for (unsigned index = 0; index < 4; index++) assert(state.physical[index] == physicalPages[index]);
    assert(FairladyGpuTaskImportAcquire(state) == kIOReturnSuccess);
    assert(FairladyGpuTaskImportUnbind(state) == kIOReturnBusy && released == oldReleased);
    assert(FairladyGpuTaskImportRetire(state, true) == kIOReturnSuccess);
    assert(FairladyGpuTaskImportUnbind(state) == kIOReturnSuccess && released == oldReleased + 1);
    assert(!state.descriptor && !state.physical[3]);
    assert(bind(state) == kIOReturnSuccess);
    state.references = UINT32_MAX;
    assert(FairladyGpuTaskImportAcquire(state) == kIOReturnNoResources);
    state.references = 1;
    assert(FairladyGpuTaskImportRetire(state, false) == kIOReturnNotReady);
    const unsigned quarantinedCompleted = completed;
    assert(FairladyGpuTaskImportUnbind(state) == kIOReturnBusy && completed == quarantinedCompleted);
    assert(FairladyGpuTaskImportAcquire(state) == kIOReturnNotReady);
    assert(FairladyGpuTaskImportRetire(state, true) == kIOReturnNotReady && state.references == 1);
    state.descriptor->release();
    state = {};
    assert(bind(state) == kIOReturnSuccess);
    completeStatus = kIOReturnUnsupported;
    const unsigned beforeFailedComplete = released;
    assert(FairladyGpuTaskImportUnbind(state) == completeStatus && state.quarantined && state.descriptor);
    assert(released == beforeFailedComplete);
    assert(FairladyGpuTaskImportUnbind(state) == kIOReturnBusy);
    state.descriptor->release();
    assert(prepared + 1 == created && released == prepared && walked >= 4);
    std::puts("PASS: persistent own-task 16KiB import, four real segments, failure cleanup, in-flight and quarantine lifetime");
}
