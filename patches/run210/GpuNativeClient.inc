#include "GpuNative.h"
#include "GpuNativeRegisterRead.h"
#include "GpuNativePacket.h"
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <kern/cpu_data.h>
#include <vm/memory_types.h>

extern "C" uintptr_t phystokv(uint64_t);
extern "C" uint64_t gPhysBase, gPhysSize;
extern "C" unsigned int pmap_cache_attributes(uint32_t);

enum { NativeBoCount = 128, NativeQueueCount = 32, NativePrivateHandle = 0xfffffffeU };
static constexpr uint64_t nativeVa = UINT64_C(0x40000000);
static constexpr uint64_t nativeBytes = UINT64_C(64) * 1024 * 1024;
static constexpr uint64_t nativeArenaBytes = UINT64_C(1024) * 1024 + 4096;
static uint32_t nativeNextHandle;
static uint32_t nativeNextFence;
static uint32_t nativeCalls, nativeMethod, nativeError, nativeSubmits, nativeRetired, nativeMarker, nativeBad;
static uint32_t nativeFirstMethod, nativeFirstError;
static uint32_t nativeCpuMapCalls, nativeCpuMaps, nativeCpuMapError, nativeKobjectState;
static uint32_t nativeRejectedCount, nativeRejected[5];
static uint32_t nativeCachePhase, nativeCacheHandle;

struct NativeBo {
    IOMemoryDescriptor *descriptor;
    IOMemoryMap *mapping;
    volatile uint32_t *host;
    uint64_t bytes, iova;
    uint32_t handle, token, leases, permissions, metadataBytes;
    bool prepared, imported, shared;
    char metadata[64];
};

struct NativeSession {
    NativeBo objects[NativeBoCount], arena;
    FairladyGpuNativeProgram program;
    uint64_t physical[nativeBytes / 4096];
    bool queues[NativeQueueCount];
    uint64_t fence, completed, allocated, fenceBase;
    bool poisoned;

    NativeBo *find(uint64_t handle)
    {
        for (auto &object : objects) if (object.handle && object.handle == handle) return &object;
        return nullptr;
    }
    NativeBo *range(uint64_t address, uint64_t bytes, bool write = false)
    {
        if (!bytes || (address & 3)) return nullptr;
        for (auto &object : objects) if (object.handle && object.iova && address >= object.iova &&
            address - object.iova < object.bytes && bytes <= object.bytes - (address - object.iova) &&
            (!write || (object.permissions & 2))) return &object;
        return nullptr;
    }
    const volatile uint32_t *command(uint64_t address, uint64_t bytes)
    {
        auto *object = range(address, bytes);
        return object && object->host ? object->host + (address - object->iova) / 4 : nullptr;
    }
    bool packet(unsigned opcode, const volatile uint32_t *data, unsigned words)
    {
        return gpuNativePacket(*this, opcode, data, words);
    }
    bool describe(NativeBo &object)
    {
        if (!object.descriptor || object.bytes > nativeBytes) return false;
        for (unsigned index = 0; index < object.bytes / 4096; index++) {
            IOByteCount span = 0;
            const uint64_t physicalAddress = object.descriptor->getPhysicalSegment(uint64_t(index) * 4096, &span, kIOMemoryMapperNone);
            if (!physicalAddress || (physicalAddress & 4095) || span < 4096 || physicalAddress < gPhysBase ||
                physicalAddress >= (UINT64_C(1) << 36) || physicalAddress - gPhysBase >= gPhysSize ||
                4096 > gPhysSize - (physicalAddress - gPhysBase)) return false;
            physical[index] = physicalAddress;
        }
        return true;
    }
    bool cache(NativeBo &object)
    {
        if (!describe(object)) return false;
        uint64_t control = 0;
        __asm__ volatile("mrs %0, ctr_el0" : "=r"(control));
        const size_t line = size_t(4) << ((control >> 16) & 15);
        if (!line || line > 4096) return false;
        disable_preemption();
        __asm__ volatile("dsb sy" ::: "memory");
        for (unsigned index = 0; index < object.bytes / 4096; index++) {
            const unsigned attribute = pmap_cache_attributes(uint32_t(physical[index] >> 12)) & VM_WIMG_MASK;
            if (attribute != VM_WIMG_DEFAULT) continue;
            const uintptr_t base = phystokv(physical[index]);
            for (size_t offset = 0; offset < 4096; offset += line)
                __asm__ volatile("dc civac, %0" :: "r"(base + offset) : "memory");
        }
        __asm__ volatile("dsb sy" ::: "memory");
        enable_preemption();
        return true;
    }
    IOReturn destroy(NativeBo &object)
    {
        if (poisoned || object.leases) return kIOReturnBusy;
        if (object.iova) {
            if (FairladyGpuNativeMap(object.handle, object.iova, nullptr, unsigned(object.bytes / 4096), 0, 0, false)) {
                poisoned = true; FairladyGpuNativePoison(); return kIOReturnIOError;
            }
            object.iova = 0;
        }
        if (object.mapping) { object.mapping->release(); object.mapping = nullptr; }
        if (object.descriptor) {
            if (object.prepared && object.descriptor->complete() != kIOReturnSuccess) {
                poisoned = true; FairladyGpuNativePoison(); return kIOReturnIOError;
            }
            object.descriptor->release();
        }
        if (object.handle != NativePrivateHandle) allocated -= object.bytes;
        object = {};
        return kIOReturnSuccess;
    }
    IOReturn create(NativeBo &object, uint64_t bytes, uint64_t userAddress, task_t owner, unsigned alignment = 12)
    {
        if (!bytes || (bytes & 4095) || bytes > nativeBytes - nativeArenaBytes || object.descriptor ||
            bytes > nativeBytes - allocated || alignment < 12 || alignment > 24 || nativeNextHandle >= NativePrivateHandle - 1)
            return kIOReturnBadArgument;
        object.handle = ++nativeNextHandle; object.bytes = bytes;
        allocated += bytes;
        object.imported = userAddress != 0;
        object.shared = !userAddress && owner != TASK_NULL;
        if (userAddress) {
            if ((userAddress & 4095) || userAddress > UINT64_MAX - bytes) { destroy(object); return kIOReturnBadArgument; }
            object.descriptor = IOMemoryDescriptor::withAddressRange(userAddress, bytes,
                IOOptionBits(kIODirectionInOut) | IOOptionBits(kIOMemoryMapperNone) | IOOptionBits(kIOMemoryPersistent), owner);
        } else if (object.shared) {
            object.descriptor = IOBufferMemoryDescriptor::inTaskWithOptions(TASK_NULL,
                IOOptionBits(kIODirectionInOut) | IOOptionBits(kIOMemoryMapperNone) |
                IOOptionBits(kIOMemoryPageable) | IOOptionBits(kIOMapWriteCombineCache), bytes, 4096);
        } else {
            auto *buffer = IOBufferMemoryDescriptor::inTaskWithOptions(kernel_task,
                IOOptionBits(kIODirectionInOut) | IOOptionBits(kIOMemoryMapperNone) | IOOptionBits(kIOMapInhibitCache), bytes, UINT64_C(1) << alignment);
            object.descriptor = buffer;
            object.host = buffer ? static_cast<volatile uint32_t *>(buffer->getBytesNoCopy()) : nullptr;
        }
        IOReturn status = object.descriptor ? object.descriptor->prepare() : kIOReturnNoMemory;
        if (!status) {
            object.prepared = true;
            if (userAddress || object.shared) {
                const IOOptionBits options = kIOMapAnywhere | (object.shared ? kIOMapWriteCombineCache : 0);
                object.mapping = object.descriptor->createMappingInTask(kernel_task, 0, options);
                object.host = object.mapping ? reinterpret_cast<volatile uint32_t *>(object.mapping->getVirtualAddress()) : nullptr;
            }
            if (!object.host || !describe(object) || !cache(object)) status = kIOReturnUnsupported;
        }
        if (!status && !userAddress) for (uint64_t index = 0; index < bytes / 4; index++) object.host[index] = 0;
        if (status) destroy(object);
        return status;
    }
    IOReturn prepareArena()
    {
        if (arena.descriptor) return kIOReturnSuccess;
        IOReturn status = create(arena, nativeArenaBytes, 0, TASK_NULL);
        if (status) return status;
        allocated -= arena.bytes; arena.handle = NativePrivateHandle;
        if (!describe(arena) || FairladyGpuNativeMap(arena.handle, nativeVa + nativeBytes - nativeArenaBytes,
            physical, unsigned(nativeArenaBytes / 4096), 3, 3, true)) {
            poisoned = true; FairladyGpuNativePoison(); return kIOReturnIOError;
        }
        arena.iova = nativeVa + nativeBytes - nativeArenaBytes;
        program.host = arena.host; program.address = arena.iova;
        program.fence = arena.iova + nativeArenaBytes - 4096;
        program.fenceHost = arena.host + (nativeArenaBytes - 4096) / 4;
        return kIOReturnSuccess;
    }
    IOReturn submit(const NativeAdrenoAbiSubmit &request, NativeAdrenoAbiSubmitReply *output)
    {
        if (request.reserved || !request.buffer_count || request.buffer_count > NativeAdrenoAbiMaxBuffers ||
            request.queue >= NativeQueueCount || !queues[request.queue] || request.wait_fence > completed ||
            (request.wait_fence && request.wait_fence <= fenceBase) || nativeNextFence == UINT32_MAX)
            return kIOReturnBadArgument;
        IOReturn status = prepareArena();
        if (status) return status;
        for (auto &object : objects) if (object.handle && !cache(object)) {
            nativeCacheHandle = object.handle;
            __atomic_store_n(&nativeCachePhase, 7U, __ATOMIC_RELEASE);
            return kIOReturnIOError;
        }
        program.used = GPU_NATIVE_ROOT_WORDS; program.words = 0; program.root = program.entries = program.contextPending = 0; program.detail = 0;
        program.rejectedCount = 0;
        for (unsigned index = 0; index < 5; index++) program.rejected[index] = 0;
        bool accepted = true;
        for (unsigned index = 0; index < request.buffer_count; index++) {
            const auto &buffer = request.buffers[index];
            auto *object = find(buffer.handle);
            if (!object || !buffer.bytes || (buffer.bytes & 3) || buffer.bytes / 4 > GPU_NATIVE_SNAPSHOT_WORDS ||
                range(buffer.iova, buffer.bytes) != object) return kIOReturnBadArgument;
            uint64_t copied = 0;
            if (!gpuNativeSnapshot(*this, program, buffer.iova, unsigned(buffer.bytes / 4), 0, &copied)) {
                accepted = false; continue;
            }
            program.host[program.words++] = gpuType7(0x3f, 3);
            program.host[program.words++] = uint32_t(copied);
            program.host[program.words++] = uint32_t(copied >> 32);
            program.host[program.words++] = uint32_t(buffer.bytes / 4);
        }
        if (!accepted) {
            for (unsigned index = 0; index < 5; index++)
                __atomic_store_n(&nativeRejected[index], program.rejected[index], __ATOMIC_RELAXED);
            __atomic_store_n(&nativeRejectedCount, program.rejectedCount, __ATOMIC_RELEASE);
            nativeBad = program.detail; return kIOReturnUnsupported;
        }
        __atomic_store_n(&nativeRejectedCount, 0U, __ATOMIC_RELEASE);
        if (!gpuNativeSeal(program)) return kIOReturnBadArgument;
        fence = ++nativeNextFence;
        program.stamp = uint32_t(fence);
        bool safe = true;
        status = FairladyGpuNativeExecute(program, &safe);
        if (!safe) { poisoned = true; return status ? status : kIOReturnIOError; }
        if (status) return status;
        for (auto &object : objects) if (object.handle && !cache(object)) {
            nativeCacheHandle = object.handle;
            __atomic_store_n(&nativeCachePhase, 8U, __ATOMIC_RELEASE);
            poisoned = true; FairladyGpuNativePoison(); return kIOReturnIOError;
        }
        completed = fence; nativeSubmits++; nativeRetired++;
        output->fence = fence;
        return kIOReturnSuccess;
    }
};

class NativeAdrenoGpuPublished : public IOService {
    OSDeclareDefaultStructors(NativeAdrenoGpuPublished)
public:
    IOReturn newUserClient(task_t, void *, UInt32, OSDictionary *, IOUserClient **) override;
};

class FairladyNativeGpuClient : public IOUserClient {
    OSDeclareDefaultStructors(FairladyNativeGpuClient)
    NativeSession *state = nullptr;
    task_t ownerTask = TASK_NULL;
    IOLock *gate = nullptr;
    bool active = false;
    IOReturn dispatch(unsigned, const void *, size_t, void *, size_t);
    IOReturn closeSession()
    {
        if (!active) return kIOReturnSuccess;
        if (!FairladyGpuNativeLock()) return kIOReturnNotReady;
        IOReturn status = kIOReturnSuccess;
        for (auto &object : state->objects) if (!status && object.handle) {
            object.leases = 0;
            status = state->destroy(object);
        }
        if (!status && state->arena.descriptor) status = state->destroy(state->arena);
        FairladyGpuNativeUnlock();
        if (!status && !FairladyGpuNativeEnd()) status = kIOReturnIOError;
        if (!status) active = false;
        return status;
    }
public:
    bool initWithTask(task_t task, void *security, UInt32 type, OSDictionary *properties) override
    {
        if (!task || task != current_task() || type || !fairlady_gpu_probe_authorized() ||
            clientHasPrivilege(security, kIOClientPrivilegeAdministrator) != kIOReturnSuccess ||
            !IOUserClient::initWithTask(task, security, type, properties)) return false;
        gate = IOLockAlloc();
        state = static_cast<NativeSession *>(IOMalloc(sizeof(NativeSession)));
        if (!state || !gate) return false;
        bzero(state, sizeof(*state)); state->queues[0] = true;
        state->fenceBase = nativeNextFence;
        ownerTask = task; task_reference(task);
        return true;
    }
    bool start(IOService *provider) override
    {
        if (!IOUserClient::start(provider) || !FairladyGpuNativeBegin()) return false;
        active = true;
        return true;
    }
    void stop(IOService *provider) override
    {
        IOLockLock(gate); closeSession(); IOLockUnlock(gate);
        IOUserClient::stop(provider);
    }
    IOReturn clientClose() override
    {
        IOLockLock(gate); const IOReturn status = closeSession(); IOLockUnlock(gate);
        terminate(); return status;
    }
    void free() override
    {
        if (gate) { IOLockLock(gate); closeSession(); IOLockUnlock(gate); }
        if (state && !active) IOFree(state, sizeof(*state));
        if (gate) IOLockFree(gate);
        if (ownerTask) task_deallocate(ownerTask);
        IOUserClient::free();
    }
    IOReturn cpuMapPolicy(task_t target, uint32_t flags, uint64_t address) const
    {
        if (!active || current_task() != ownerTask || target != ownerTask || !fairlady_gpu_probe_authorized())
            return kIOReturnNotPermitted;
        if ((flags & kIOMapCacheMask) != kIOMapWriteCombineCache ||
            (flags & ~(kIOMapAnywhere | kIOMapReadOnly | kIOMapCacheMask)) ||
            (address & 4095) || (!address && !(flags & kIOMapAnywhere))) return kIOReturnBadArgument;
        return kIOReturnSuccess;
    }
    bool cpuMessagePolicy(task_t target, unsigned message, uint32_t token, uint64_t address,
        uint64_t bytes, uint32_t flags)
    {
        if ((message != 2863 && message != 2864) || !active || current_task() != ownerTask ||
            target != ownerTask || !fairlady_gpu_probe_authorized()) return false;
        const uint32_t observed = message == 2863 ? 1U : 4U;
        __atomic_fetch_or(&nativeKobjectState, observed, __ATOMIC_RELAXED);
        if (message == 2863) {
            if (cpuMapPolicy(target, flags, address) || address > UINT64_C(0x0000fffffffff000)) return false;
        } else if (flags || bytes || !address || (address & 4095) ||
            address > UINT64_C(0x0000fffffffff000)) return false;
        IOLockLock(gate);
        bool granted = false;
        if (!state->poisoned) for (auto &object : state->objects) if (object.handle && object.token == token &&
            object.leases && object.shared && !object.imported && object.prepared && object.descriptor &&
            object.descriptor->getLength() == object.bytes && (!bytes || bytes == object.bytes)) {
            granted = true; break;
        }
        IOLockUnlock(gate);
        if (granted) __atomic_fetch_or(&nativeKobjectState, observed << 1, __ATOMIC_RELAXED);
        return granted;
    }
    IOReturn clientMemoryForType(UInt32 token, IOOptionBits *options, IOMemoryDescriptor **output) override
    {
        if (!options || !output || current_task() != ownerTask || !active) return kIOReturnNotPermitted;
        *output = nullptr;
        IOLockLock(gate);
        IOReturn status = kIOReturnBadArgument;
        if (!state->poisoned) for (auto &object : state->objects) if (object.handle && object.token == token && object.leases &&
            object.shared && !object.imported && object.descriptor && object.descriptor->getLength() == object.bytes) {
            object.descriptor->retain(); *output = object.descriptor; *options = kIOMapWriteCombineCache;
            status = kIOReturnSuccess; break;
        }
        IOLockUnlock(gate);
        return status;
    }
    IOReturn externalMethod(uint32_t method, IOExternalMethodArguments *arguments,
        IOExternalMethodDispatch *, OSObject *, void *) override
    {
        if (!arguments || arguments->structureInputDescriptor || arguments->structureOutputDescriptor ||
            current_task() != ownerTask || !active || method > 18 ||
            (arguments->structureInputSize && !arguments->structureInput) ||
            (arguments->structureOutputSize && !arguments->structureOutput)) return kIOReturnBadArgument;
        IOLockLock(gate);
        IOReturn status = kIOReturnNotReady;
        if (!state->poisoned && FairladyGpuNativeLock()) {
            status = dispatch(method, arguments->structureInput, arguments->structureInputSize,
                arguments->structureOutput, arguments->structureOutputSize);
            FairladyGpuNativeUnlock();
        }
        nativeMethod = method; nativeError = status; nativeCalls++;
        if (status && !nativeFirstError) { nativeFirstMethod = method; nativeFirstError = status; }
        IOLockUnlock(gate);
        return status;
    }
};

OSDefineMetaClassAndStructors(NativeAdrenoGpuPublished, IOService)
OSDefineMetaClassAndStructors(FairladyNativeGpuClient, IOUserClient)

extern "C" IOReturn fairlady_gpu_native_cpu_map_policy(IOUserClient *client, task_t target, uint32_t flags, uint64_t address)
{
    auto *native = OSDynamicCast(FairladyNativeGpuClient, client);
    return native ? native->cpuMapPolicy(target, flags, address) : kIOReturnSuccess;
}

extern "C" int fairlady_gpu_native_kobject_grant(io_object_t connection, task_t target, unsigned message,
    uint32_t token, uint64_t address, uint64_t bytes, uint32_t flags)
{
    auto *native = OSDynamicCast(FairladyNativeGpuClient, connection);
    return native && native->cpuMessagePolicy(target, message, token, address, bytes, flags);
}

extern "C" void fairlady_gpu_native_cpu_map_observed(IOUserClient *client, IOReturn status)
{
    if (!OSDynamicCast(FairladyNativeGpuClient, client) || !fairlady_gpu_probe_authorized()) return;
    __atomic_fetch_add(&nativeCpuMapCalls, 1U, __ATOMIC_RELAXED);
    if (!status) __atomic_fetch_add(&nativeCpuMaps, 1U, __ATOMIC_RELAXED);
    else {
        uint32_t empty = 0;
        __atomic_compare_exchange_n(&nativeCpuMapError, &empty, uint32_t(status), false, __ATOMIC_RELAXED, __ATOMIC_RELAXED);
    }
}

IOReturn FairladyNativeGpuClient::dispatch(unsigned method, const void *input, size_t inputBytes,
    void *output, size_t outputBytes)
{
    static const uint16_t inputSizes[] = {0, 0, 16, 32, 8, sizeof(NativeAdrenoAbiSubmit), 16, 0, 0, 80, 80, 0, 8, 8, 16, 0, 16, 8, 128};
    static const uint16_t outputSizes[] = {0, 24, 8, 8, 0, 8, 0, 8, 16, 0, 80, 8, 0, 16, 0, 64, 8, 0, 0};
    if (!method || method >= sizeof(inputSizes) / sizeof(inputSizes[0]) || inputBytes != inputSizes[method] ||
        outputBytes != outputSizes[method]) return kIOReturnBadArgument;
    if (method == NativeAdrenoMethodQuery) {
        const NativeAdrenoAbiParams reply = {2, 39, 36, NativeAdrenoParamsHostImport, nativeBytes - nativeArenaBytes};
        memcpy(output, &reply, sizeof(reply)); return kIOReturnSuccess;
    }
    if (method == NativeAdrenoMethodGetDeviceInfo) {
        const NativeAdrenoAbiDeviceInfo reply = {0x44050a01, 18 * 1024 * 1024, 64 * 1024 * 1024,
            UINT64_C(0x1fffffffff000), nativeVa, nativeBytes - nativeArenaBytes, 16, 0, 0, 6,
            NativeAdrenoDeviceClientIova, 0};
        memcpy(output, &reply, sizeof(reply)); return kIOReturnSuccess;
    }
    if (method == NativeAdrenoMethodGetStatus) {
        const NativeAdrenoAbiStatus reply = {state->poisoned ? 1U : 0U, 0};
        memcpy(output, &reply, sizeof(reply)); return kIOReturnSuccess;
    }
    if (method == NativeAdrenoMethodGetTimestamp) {
        const NativeAdrenoAbiTimestamp reply = {FairladyGpuNativeTimestamp()};
        if (!reply.ticks) return kIOReturnNotReady;
        memcpy(output, &reply, sizeof(reply)); return kIOReturnSuccess;
    }
    if (method == NativeAdrenoMethodCreateQueue) {
        for (unsigned index = 1; index < NativeQueueCount; index++) if (!state->queues[index]) {
            state->queues[index] = true;
            const NativeAdrenoAbiQueueReply reply = {index};
            memcpy(output, &reply, sizeof(reply)); return kIOReturnSuccess;
        }
        return kIOReturnNoResources;
    }
    if (method == NativeAdrenoMethodCloseQueue) {
        NativeAdrenoAbiQueue request; memcpy(&request, input, sizeof(request));
        if (!request.queue || request.queue >= NativeQueueCount || !state->queues[request.queue]) return kIOReturnBadArgument;
        state->queues[request.queue] = false; return kIOReturnSuccess;
    }
    if (method == NativeAdrenoMethodWaitFence) {
        NativeAdrenoAbiWaitFence request; memcpy(&request, input, sizeof(request));
        return request.fence > state->fenceBase && request.fence <= state->completed ? kIOReturnSuccess : kIOReturnBadArgument;
    }
    if (method == NativeAdrenoMethodSetPriority) {
        NativeAdrenoAbiPriority request; memcpy(&request, input, sizeof(request));
        return request.foreground <= 5 && request.foreground != 3 && request.background <= 5 ? kIOReturnSuccess : kIOReturnBadArgument;
    }
    if (method == NativeAdrenoMethodNote) {
        const auto *request = static_cast<const NativeAdrenoAbiNote *>(input);
        if (request->count > NativeAdrenoNoteWords) return kIOReturnBadArgument;
        if (request->kind >= 0x6500 && request->kind <= 0x65ff) {
            nativeMarker = request->kind;
            if (request->count && (!nativeBad || request->words[0])) nativeBad = request->words[0];
        }
        return kIOReturnSuccess;
    }
    if (method == NativeAdrenoMethodSubmit)
        return state->submit(*static_cast<const NativeAdrenoAbiSubmit *>(input), static_cast<NativeAdrenoAbiSubmitReply *>(output));
    if (method == NativeAdrenoMethodBoAlloc || method == NativeAdrenoMethodBoImport) {
        NativeBo *object = nullptr;
        for (auto &candidate : state->objects) if (!candidate.handle) { object = &candidate; break; }
        if (!object) return kIOReturnNoResources;
        IOReturn status = kIOReturnBadArgument;
        if (method == NativeAdrenoMethodBoAlloc) {
            NativeAdrenoAbiBoAlloc request; memcpy(&request, input, sizeof(request));
            if (request.contiguous) return kIOReturnUnsupported;
            status = state->create(*object, request.bytes, 0, ownerTask, request.align_log2);
        } else {
            NativeAdrenoAbiBoImport request; memcpy(&request, input, sizeof(request));
            if (!request.address) return kIOReturnBadArgument;
            status = state->create(*object, request.bytes, request.address, ownerTask);
        }
        if (!status) {
            const NativeAdrenoAbiBoAllocReply reply = {object->handle};
            memcpy(output, &reply, sizeof(reply));
        }
        return status;
    }
    uint64_t handle = 0; memcpy(&handle, input, sizeof(handle));
    auto *object = state->find(handle);
    if (!object) return kIOReturnBadArgument;
    if (method == NativeAdrenoMethodBoFree) return state->destroy(*object);
    if (method == NativeAdrenoMethodBoMap) {
        NativeAdrenoAbiBoMap request; memcpy(&request, input, sizeof(request));
        if (request.reserved || request.writeback || (request.permissions != 1 && request.permissions != 3) ||
            (request.shareability != 2 && request.shareability != 3) || !request.iova || (request.iova & 4095) ||
            request.iova < nativeVa || request.iova - nativeVa >= nativeBytes - nativeArenaBytes ||
            object->bytes > nativeBytes - nativeArenaBytes - (request.iova - nativeVa) || object->iova)
            return kIOReturnBadArgument;
        if (!state->describe(*object)) return kIOReturnUnsupported;
        const int result = FairladyGpuNativeMap(object->handle, request.iova, state->physical,
            unsigned(object->bytes / 4096), request.permissions, request.shareability, true);
        if (result) {
            if (result >= 283) { state->poisoned = true; FairladyGpuNativePoison(); }
            nativeBad = unsigned(result); return kIOReturnIOError;
        }
        object->iova = request.iova; object->permissions = request.permissions;
        const NativeAdrenoAbiBoMapReply reply = {request.iova};
        memcpy(output, &reply, sizeof(reply)); return kIOReturnSuccess;
    }
    if (method == NativeAdrenoMethodBoCpuMap) {
        if (object->imported || object->leases == UINT32_MAX) return kIOReturnBadArgument;
        if (!object->token) object->token = object->handle;
        object->leases++;
        const NativeAdrenoAbiBoCpuMapReply reply = {object->token, 0, object->bytes};
        memcpy(output, &reply, sizeof(reply)); return kIOReturnSuccess;
    }
    if (method == NativeAdrenoMethodBoCpuUnmap) {
        NativeAdrenoAbiBoCpuUnmap request; memcpy(&request, input, sizeof(request));
        if (request.reserved || !object->leases || request.token != object->token) return kIOReturnBadArgument;
        object->leases--; return kIOReturnSuccess;
    }
    if (method == NativeAdrenoMethodSetMetadata || method == NativeAdrenoMethodGetMetadata) {
        NativeAdrenoAbiMetadata request; memcpy(&request, input, sizeof(request));
        if (request.reserved || request.bytes > sizeof(request.text)) return kIOReturnBadArgument;
        if (method == NativeAdrenoMethodSetMetadata) {
            memcpy(object->metadata, request.text, request.bytes); object->metadataBytes = request.bytes;
        } else {
            if (request.bytes < object->metadataBytes) return kIOReturnNoSpace;
            NativeAdrenoAbiMetadata reply = {}; reply.handle = handle; reply.bytes = object->metadataBytes;
            memcpy(reply.text, object->metadata, reply.bytes); memcpy(output, &reply, sizeof(reply));
        }
        return kIOReturnSuccess;
    }
    return kIOReturnUnsupported;
}

IOReturn NativeAdrenoGpuPublished::newUserClient(task_t task, void *security, UInt32 type,
    OSDictionary *properties, IOUserClient **output)
{
    if (!output || type) return kIOReturnBadArgument;
    *output = nullptr;
    auto *client = new FairladyNativeGpuClient;
    if (!client) return kIOReturnNoMemory;
    bool attached = false;
    if (!client->initWithTask(task, security, type, properties) ||
        !(attached = client->attach(this)) || !client->start(this)) {
        if (attached) client->detach(this);
        client->release(); return kIOReturnNotOpen;
    }
    *output = client;
    return kIOReturnSuccess;
}

static bool publishNativeGpu()
{
    auto *service = new NativeAdrenoGpuPublished;
    if (!service) return false;
    auto *provider = IOService::getResourceService();
    if (!provider || !service->init() || !service->attach(provider) || !service->start(provider)) {
        service->release(); return false;
    }
    service->setName("NativeAdrenoGpuPublished");
    service->registerService();
    return true;
}

extern "C" int fairlady_gpu_native_reject_line(char *buffer, size_t capacity)
{
    if (!buffer || !capacity) return 0;
    const uint32_t count = __atomic_load_n(&nativeRejectedCount, __ATOMIC_ACQUIRE);
    if (!count) {
        const unsigned cache = __atomic_load_n(&nativeCachePhase, __ATOMIC_ACQUIRE);
        if (cache) {
            snprintf(buffer, capacity < 81 ? capacity : 81, "GPUE RUN s=%u bo=%x cache-fail", cache, nativeCacheHandle);
            return 1;
        }
        FairladyGpuNativeRunReport report = {};
        if (!FairladyGpuNativeLastExecution(&report)) return 0;
        snprintf(buffer, capacity < 81 ? capacity : 81, "GPUE RUN s%u t%x a%x i%u f%x/%x x%x ao%x c%u",
            report.phase, report.transfer, report.reply, report.idle, report.observed, report.expected, report.fault,
            report.ao, report.contextReady);
        return 1;
    }
    snprintf(buffer, capacity < 81 ? capacity : 81, "GPUE CHK n=%u h=%x/%x/%x/%x/%x", count,
        __atomic_load_n(&nativeRejected[0], __ATOMIC_RELAXED), __atomic_load_n(&nativeRejected[1], __ATOMIC_RELAXED),
        __atomic_load_n(&nativeRejected[2], __ATOMIC_RELAXED), __atomic_load_n(&nativeRejected[3], __ATOMIC_RELAXED),
        __atomic_load_n(&nativeRejected[4], __ATOMIC_RELAXED));
    return 1;
}

extern "C" int fairlady_gpu_native_line(char *buffer, size_t capacity)
{
    uint32_t stage = 0, status = 0, readError = 0, execStage = 0, execStatus = 0;
    fairlady_gpu_probe_report_get(&stage, &status, &readError, &execStage, &execStatus);
    if (!nativeCalls && !nativeMarker && stage < 0x6500) return 0;
    snprintf(buffer, capacity < 81 ? capacity : 81, "GPUR M=%x E=%x b=%x op=%u/%x q=%u/%u r=%x cm=%u/%u/%x kg=%x",
        nativeMarker ? nativeMarker : stage, status, nativeBad,
        nativeFirstError ? nativeFirstMethod : nativeMethod, nativeFirstError ? nativeFirstError : nativeError,
        nativeSubmits, nativeRetired, readError, __atomic_load_n(&nativeCpuMaps, __ATOMIC_RELAXED),
        __atomic_load_n(&nativeCpuMapCalls, __ATOMIC_RELAXED), __atomic_load_n(&nativeCpuMapError, __ATOMIC_RELAXED),
        __atomic_load_n(&nativeKobjectState, __ATOMIC_RELAXED));
    return 1;
}

extern "C" int fairlady_gpu_native_summary(uint32_t *marker, uint32_t *bad, uint32_t *submitted, uint32_t *retired)
{
    if (!nativeMarker || !marker || !bad || !submitted || !retired) return 0;
    *marker = nativeMarker; *bad = nativeBad; *submitted = nativeSubmits; *retired = nativeRetired;
    return 1;
}
