#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
using IOReturn = uint32_t;
using IOOptionBits = uint32_t;
using UInt32 = uint32_t;
using IOByteCount = uint64_t;
using mach_vm_address_t = uint64_t;
using task_t = uintptr_t;
static constexpr task_t TASK_NULL = 0, kernel_task = 1;
static constexpr IOReturn kIOReturnSuccess = 0, kIOReturnBadArgument = 1, kIOReturnBusy = 2,
    kIOReturnNoMemory = 3, kIOReturnUnsupported = 4, kIOReturnIOError = 5, kIOReturnNotPermitted = 6;
static constexpr IOOptionBits kIODirectionInOut = 3, kIOMemoryMapperNone = 0x100,
    kIOMemoryPersistent = 0x200, kIOMemoryPageable = 0x20, kIOMapAnywhere = 1,
    kIOMapReadOnly = 2, kIOMapInhibitCache = 0x10, kIOMapWriteCombineCache = 0x30,
    kIOMapCacheMask = 0xf0, kIOMapUserOptionsMask = 0xff;
static constexpr unsigned NativeBoCount = 128, NativePrivateHandle = 0xfffffffeU;
static constexpr uint64_t nativeBytes = 64 * 1024 * 1024, nativeArenaBytes = 1024 * 1024 + 4096;
static uint64_t gPhysBase = 0x80000000, gPhysSize = 0x100000000;
static unsigned nativeNextHandle, nativeCpuMapCalls, nativeCpuMaps, nativeCpuMapError, nativeKobjectState;
static task_t caller = 2;
static bool allowed = true, failAllocate, failPrepare, failMap, failComplete, failUnmap;
static unsigned descriptors, mappings, poisons, kernelSharedMaps, userMaps;
static unsigned shortPage = UINT32_MAX;
static task_t current_task() { return caller; }
static int fairlady_gpu_probe_authorized() { return allowed; }
static void IOLockLock(void *) {}
static void IOLockUnlock(void *) {}
static int FairladyGpuNativeMap(uint32_t, uint64_t, const uint64_t *, unsigned, unsigned, unsigned, bool)
{ return failUnmap; }
static void FairladyGpuNativePoison() { ++poisons; }
class IOMemoryDescriptor;
class IOMemoryMap {
    IOMemoryDescriptor *descriptor;
    uint64_t address, bytes;
public:
    IOMemoryMap(IOMemoryDescriptor *, uint64_t, uint64_t);
    ~IOMemoryMap();
    void release() { delete this; }
    uint64_t getVirtualAddress() const { return address; }
    uint64_t getLength() const { return bytes; }
};
class IOMemoryDescriptor {
public:
    std::vector<uint32_t> storage;
    unsigned references = 1, pins = 0;
    bool shared, imported = false;
    explicit IOMemoryDescriptor(uint64_t bytes, bool value) : storage(bytes / 4, 0xabababab), shared(value) { ++descriptors; }
    virtual ~IOMemoryDescriptor() { assert(!pins); --descriptors; }
    void retain() { ++references; }
    void release() { assert(references); if (!--references) delete this; }
    uint64_t getLength() const { return storage.size() * 4; }
    IOReturn prepare() { if (failPrepare) return kIOReturnNoMemory; ++pins; return 0; }
    IOReturn complete() { if (failComplete) return kIOReturnIOError; assert(pins); --pins; return 0; }
    uint64_t getPhysicalSegment(uint64_t offset, IOByteCount *span, IOOptionBits options)
    {
        assert(pins && !(offset & 4095) && offset < getLength() && options == kIOMemoryMapperNone);
        *span = offset / 4096 == shortPage ? 4095 : 4096;
        return gPhysBase + offset * 2 + 0x200000;
    }
    IOMemoryMap *createMappingInTask(task_t target, uint64_t address, IOOptionBits options)
    {
        assert(pins);
        if (shared && (options & kIOMapCacheMask) != kIOMapWriteCombineCache) return nullptr;
        if (failMap) return nullptr;
        if (shared && target == kernel_task) ++kernelSharedMaps;
        if (target == 2) ++userMaps;
        return new IOMemoryMap(this, address ? address : uintptr_t(storage.data()), getLength());
    }
    static IOMemoryDescriptor *withAddressRange(uint64_t address, uint64_t bytes, IOOptionBits options, task_t task)
    {
        assert(address && !(address & 4095) && task == 2);
        assert(options == (kIODirectionInOut | kIOMemoryMapperNone | kIOMemoryPersistent));
        if (failAllocate) return nullptr;
        auto *descriptor = new IOMemoryDescriptor(bytes, false);
        descriptor->imported = true;
        return descriptor;
    }
};
IOMemoryMap::IOMemoryMap(IOMemoryDescriptor *value, uint64_t base, uint64_t length)
    : descriptor(value), address(base), bytes(length) { descriptor->retain(); ++mappings; }
IOMemoryMap::~IOMemoryMap() { descriptor->release(); --mappings; }
class IOBufferMemoryDescriptor : public IOMemoryDescriptor {
public:
    IOBufferMemoryDescriptor(uint64_t bytes, bool shared) : IOMemoryDescriptor(bytes, shared) {}
    void *getBytesNoCopy() { assert(!shared); return storage.data(); }
    static IOBufferMemoryDescriptor *inTaskWithOptions(task_t task, IOOptionBits options, uint64_t bytes, uint64_t alignment)
    {
        const bool shared = task == TASK_NULL;
        assert(options & kIOMemoryMapperNone);
        if (shared) assert(options == (kIODirectionInOut | kIOMemoryMapperNone | kIOMemoryPageable | kIOMapWriteCombineCache) && alignment == 4096);
        else assert(task == kernel_task && options == (kIODirectionInOut | kIOMemoryMapperNone | kIOMapInhibitCache));
        return failAllocate ? nullptr : new IOBufferMemoryDescriptor(bytes, shared);
    }
};
@BO@
struct NativeSession {
    NativeBo objects[NativeBoCount] = {};
    uint64_t physical[nativeBytes / 4096] = {};
    uint64_t allocated = 0;
    bool poisoned = false;
    bool cache(NativeBo &object) { return describe(object); }
@DESCRIBE@
@DESTROY@
@CREATE@
};
class IOUserClient {
public:
    virtual ~IOUserClient() = default;
    virtual IOReturn clientMemoryForType(UInt32, IOOptionBits *, IOMemoryDescriptor **) { return kIOReturnBadArgument; }
    IOMemoryMap *mapClientMemory64(IOOptionBits, task_t, IOOptionBits, mach_vm_address_t);
};
#define FAKE_STACK_FRAME(...) do {} while (0)
#define FAKE_STACK_FRAME_END() do {} while (0)
@MAP@
class FairladyNativeGpuClient : public IOUserClient {
public:
    NativeSession *state;
    task_t ownerTask = 2;
    void *gate = nullptr;
    bool active = true;
    explicit FairladyNativeGpuClient(NativeSession *value) : state(value) {}
@POLICY@
@MESSAGE@
@VIEW@
};
#define OSDynamicCast(type, object) dynamic_cast<type *>(object)
using io_object_t = IOUserClient *;
@GATE@
@KOBJECT@
@OBSERVER@
int main()
{
    NativeSession state;
    FairladyNativeGpuClient client(&state);
    auto &object = state.objects[0];
    assert(!state.create(object, 257 * 4096, 0, 2));
    assert(object.shared && !object.imported && object.mapping && object.prepared && kernelSharedMaps == 1);
    assert(state.allocated == object.bytes && object.host);
    object.token = 41;
    assert(!client.cpuMessagePolicy(2, 2863, 41, 0, 0, kIOMapAnywhere | kIOMapWriteCombineCache));
    object.leases = 1;
    assert(client.cpuMessagePolicy(2, 2863, 41, 0, 0, kIOMapAnywhere | kIOMapWriteCombineCache));
    assert(nativeKobjectState == 3);
    assert(client.cpuMessagePolicy(2, 2863, 41, 0x100000, object.bytes, kIOMapWriteCombineCache));
    assert(client.cpuMessagePolicy(2, 2864, 41, 0x100000, 0, 0));
    assert(nativeKobjectState == 15);
    assert(fairlady_gpu_native_kobject_grant(&client, 2, 2863, 41, 0, 0, kIOMapAnywhere | kIOMapWriteCombineCache));
    IOUserClient unrelatedGate;
    assert(!fairlady_gpu_native_kobject_grant(&unrelatedGate, 2, 2863, 41, 0, 0, kIOMapAnywhere | kIOMapWriteCombineCache));
    assert(!client.cpuMessagePolicy(3, 2863, 41, 0, 0, kIOMapAnywhere | kIOMapWriteCombineCache));
    caller = 3;
    assert(!client.cpuMessagePolicy(2, 2863, 41, 0, 0, kIOMapAnywhere | kIOMapWriteCombineCache));
    caller = 2;
    allowed = false;
    assert(!client.cpuMessagePolicy(2, 2863, 41, 0, 0, kIOMapAnywhere | kIOMapWriteCombineCache));
    allowed = true;
    client.active = false;
    assert(!client.cpuMessagePolicy(2, 2863, 41, 0, 0, kIOMapAnywhere | kIOMapWriteCombineCache));
    client.active = true;
    for (unsigned message : {0U, 100U, 2862U, 2865U})
        assert(!client.cpuMessagePolicy(2, message, 41, 0, 0, kIOMapAnywhere | kIOMapWriteCombineCache));
    assert(!client.cpuMessagePolicy(2, 2863, 42, 0, 0, kIOMapAnywhere | kIOMapWriteCombineCache));
    assert(!client.cpuMessagePolicy(2, 2863, 41, 0, 0, kIOMapAnywhere | kIOMapInhibitCache));
    assert(!client.cpuMessagePolicy(2, 2863, 41, 1, 0, kIOMapWriteCombineCache));
    assert(!client.cpuMessagePolicy(2, 2863, 41, 0xffff000000000000, 0, kIOMapWriteCombineCache));
    assert(!client.cpuMessagePolicy(2, 2863, 41, 0, 4096, kIOMapAnywhere | kIOMapWriteCombineCache));
    assert(!client.cpuMessagePolicy(2, 2864, 41, 0, 0, 0));
    assert(!client.cpuMessagePolicy(2, 2864, 41, 1, 0, 0));
    assert(!client.cpuMessagePolicy(2, 2864, 41, 0x100000, 0, kIOMapAnywhere));
    assert(!client.cpuMessagePolicy(2, 2864, 41, 0x100000, 4096, 0));
    state.poisoned = true;
    assert(!client.cpuMessagePolicy(2, 2863, 41, 0, 0, kIOMapAnywhere | kIOMapWriteCombineCache));
    state.poisoned = false;
    object.imported = true;
    assert(!client.cpuMessagePolicy(2, 2863, 41, 0, 0, kIOMapAnywhere | kIOMapWriteCombineCache));
    object.imported = false;
    object.shared = false;
    assert(!client.cpuMessagePolicy(2, 2863, 41, 0, 0, kIOMapAnywhere | kIOMapWriteCombineCache));
    object.shared = true;
    object.prepared = false;
    assert(!client.cpuMessagePolicy(2, 2863, 41, 0, 0, kIOMapAnywhere | kIOMapWriteCombineCache));
    object.prepared = true;
    object.leases = 0; object.token = 0;
    for (uint64_t index = 0; index < object.bytes / 4; ++index) assert(!object.host[index]);
    object.token = object.handle; object.leases = 1;
    const IOOptionBits options = kIOMapAnywhere | kIOMapWriteCombineCache;
    auto attempt = [&](IOUserClient *target, task_t task, IOOptionBits flags, uint64_t address) {
        IOReturn status = fairlady_gpu_native_cpu_map_policy(target, task, flags, address);
        IOMemoryMap *mapping = status ? nullptr : target->mapClientMemory64(object.token, task, flags, address);
        if (!status && !mapping) status = kIOReturnBadArgument;
        fairlady_gpu_native_cpu_map_observed(target, status);
        if (mapping) { assert(mapping->getLength() == object.bytes); mapping->release(); }
        return status;
    };
    assert(!attempt(&client, 2, options, 0) && nativeCpuMaps == 1 && nativeCpuMapCalls == 1 && !nativeCpuMapError);
    assert(!attempt(&client, 2, kIOMapWriteCombineCache, 0x100000));
    assert(!attempt(&client, 2, options | kIOMapReadOnly, 0));
    assert(attempt(&client, 3, options, 0) == kIOReturnNotPermitted);
    for (IOOptionBits flags : {kIOMapAnywhere, kIOMapAnywhere | kIOMapInhibitCache,
        options | 0x1000, options | 0x10000}) assert(attempt(&client, 2, flags, 0));
    assert(attempt(&client, 2, options, 1));
    assert(attempt(&client, 2, kIOMapWriteCombineCache, 0));
    caller = 3; assert(client.cpuMapPolicy(2, options, 0) == kIOReturnNotPermitted); caller = 2;
    allowed = false; assert(client.cpuMapPolicy(2, options, 0) == kIOReturnNotPermitted); allowed = true;
    client.active = false; assert(client.cpuMapPolicy(2, options, 0) == kIOReturnNotPermitted); client.active = true;
    IOUserClient unrelated;
    const unsigned previous = nativeCpuMapCalls;
    assert(!fairlady_gpu_native_cpu_map_policy(&unrelated, 3, 0, 0));
    fairlady_gpu_native_cpu_map_observed(&unrelated, kIOReturnBadArgument);
    assert(nativeCpuMapCalls == previous);
    failMap = true; assert(attempt(&client, 2, options, 0)); failMap = false;
    assert(nativeCpuMapError == kIOReturnNotPermitted && nativeCpuMaps == 3);
    assert(state.destroy(object) == kIOReturnBusy && object.mapping && object.prepared);
    object.leases = 0; object.iova = 0x40000000;
    failUnmap = true; assert(state.destroy(object) && state.poisoned && object.descriptor && object.mapping); failUnmap = false;
    state.poisoned = false; assert(!state.destroy(object) && !state.allocated && !descriptors && !mappings);
    for (unsigned fault = 0; fault < 4; ++fault) {
        failAllocate = fault == 0; failPrepare = fault == 1; failMap = fault == 2; shortPage = fault == 3 ? 0 : UINT32_MAX;
        assert(state.create(object, 8192, 0, 2) && !object.descriptor && !state.allocated && !descriptors && !mappings);
        failAllocate = failPrepare = failMap = false; shortPage = UINT32_MAX;
    }
    assert(!state.create(object, 8192, 0, TASK_NULL));
    assert(!object.shared && !object.mapping && object.host);
    object.token = object.handle; object.leases = 1;
    IOOptionBits actualOptions = 0; IOMemoryDescriptor *view = nullptr;
    assert(client.clientMemoryForType(object.token, &actualOptions, &view) && !view);
    object.leases = 0; assert(!state.destroy(object));
    assert(!state.create(object, 8192, 0x100000, 2));
    assert(object.imported && !object.shared && object.mapping);
    object.token = object.handle; object.leases = 1;
    assert(client.clientMemoryForType(object.token, &actualOptions, &view) && !view);
    object.leases = 0; assert(!state.destroy(object));
    assert(!state.create(object, 4096, 0, 2));
    failComplete = true; assert(state.destroy(object) && state.poisoned && object.descriptor && object.prepared);
    failComplete = false; state.poisoned = false; assert(!state.destroy(object));
    assert(!descriptors && !mappings && !state.allocated && poisons == 2 && userMaps == 3);
    assert(state.create(object, 0, 0, 2));
    assert(state.create(object, 4095, 0, 2));
    assert(state.create(object, 4096, 0, 2, 11));
    puts("PASS: actual Native named WC shared BO allocator, 257 scattered pinned pages, original IOKit mapping, owner/cache gates, exact transport results, private/import isolation, leases and cleanup faults");
}
