#pragma once
#include "arm-smmu/ArmSmmu4KLive.h"
#include "GpuLayout.h"

static constexpr uint64_t gpuVmAddress = UINT64_C(0x40000000);
static constexpr unsigned gpuVmPoolPages = 16;
static constexpr unsigned gpuVmSlots = 4;

struct FairladyGpuBo {
    uint32_t handle, first, pages, references, mapped;
    uint64_t external[FGPU_MAX_RESOURCE_PAGES];
    FgpuLayout layout;
    uint32_t generic, initialColor;
};

struct FairladyGpuVm {
    ArmSmmu4KLiveArena arena;
    ArmSmmu4KLiveState live;
    FairladyGpuBo objects[gpuVmSlots];
    volatile uint32_t *host;
    uint64_t physical;
    uint32_t allocated, nextHandle, mappedHandle, poisoned, syncs;
    ArmSmmu4KRange auditRanges[FGPU_MAX_RESOURCE_PAGES + 1];
};

static inline FairladyGpuBo *gpuVmFind(FairladyGpuVm &vm, uint32_t handle)
{
    if (!handle) return nullptr;
    for (auto &object : vm.objects) if (object.handle == handle) return &object;
    return nullptr;
}

static inline uint32_t gpuVmAllocate(FairladyGpuVm &vm, unsigned pages)
{
    if (vm.poisoned || !vm.live.prepared || !vm.host || !pages || pages > gpuVmPoolPages ||
        vm.nextHandle == UINT32_MAX) return 0;
    FairladyGpuBo *slot = nullptr;
    for (auto &object : vm.objects) if (!object.handle) { slot = &object; break; }
    if (!slot) return 0;
    for (unsigned first = 0; first <= gpuVmPoolPages - pages; first++) {
        const uint32_t mask = ((1U << pages) - 1U) << first;
        if (vm.allocated & mask) continue;
        *slot = {}; slot->handle = ++vm.nextHandle; slot->first = first; slot->pages = pages;
        vm.allocated |= mask;
        for (unsigned index = first * 1024; index < (first + pages) * 1024; index++) vm.host[index] = 0;
        return slot->handle;
    }
    return 0;
}

static inline bool gpuVmFree(FairladyGpuVm &vm, uint32_t handle)
{
    auto *object = gpuVmFind(vm, handle);
    if (!object || vm.poisoned || object->references || object->mapped) return false;
    vm.allocated &= ~(((1U << object->pages) - 1U) << object->first);
    *object = {};
    return true;
}

static inline bool gpuVmReference(FairladyGpuVm &vm, uint32_t handle, bool acquire)
{
    auto *object = gpuVmFind(vm, handle);
    if (!object || vm.poisoned || !object->mapped) return false;
    if (acquire) {
        if (object->references == UINT32_MAX) return false;
        object->references++;
    } else {
        if (!object->references) return false;
        object->references--;
    }
    return true;
}

static inline ArmSmmu4KRange gpuVmRange(const FairladyGpuVm &vm, const FairladyGpuBo &object)
{
    return {gpuVmAddress, vm.physical + object.first * UINT64_C(4096), object.pages * UINT64_C(4096),
        ArmSmmu4KRead | ArmSmmu4KWrite, 0, 3};
}

static inline unsigned gpuVmMappedPages(const FairladyGpuBo &object)
{
    return object.external[0] ? (object.generic ? unsigned(object.layout.bytes / 4096) : 4U) + 1 : object.pages;
}

static inline uint64_t gpuVmPagePhysical(const FairladyGpuVm &vm, const FairladyGpuBo &object, unsigned index)
{
    if (object.external[0]) return index + 1 < gpuVmMappedPages(object) ? object.external[index] :
        vm.physical + (object.first + 2) * UINT64_C(4096);
    return vm.physical + (object.first + index) * UINT64_C(4096);
}

static inline bool gpuVmAudit(const FairladyGpuVm &vm)
{
    const auto *object = gpuVmFind(const_cast<FairladyGpuVm &>(vm), vm.mappedHandle);
    if (vm.mappedHandle && (!object || !object->mapped)) return false;
    auto *ranges = const_cast<FairladyGpuVm &>(vm).auditRanges;
    unsigned count = 0;
    if (object && object->external[0]) {
        for (unsigned index = 0; index < gpuVmMappedPages(*object); index++)
            ranges[count++] = {gpuVmAddress + index * UINT64_C(4096),
                gpuVmPagePhysical(vm, *object, index), 4096, ArmSmmu4KRead | ArmSmmu4KWrite, 0, 3};
    } else if (object) ranges[count++] = gpuVmRange(vm, *object);
    ArmSmmu4KLiveResult result = {};
    return ArmSmmu4KLiveAudit(&vm.arena, &vm.live, count ? ranges : nullptr, count,
        &result) == ArmSmmu4KSuccess;
}

template <class Port>
static int gpuVmChange(Port &port, FairladyGpuVm &vm, uint32_t handle, bool map)
{
    auto *object = gpuVmFind(vm, handle);
    if (vm.poisoned || vm.live.poisoned) return 180;
    if (!object || object->references || (map ? vm.mappedHandle || object->mapped :
        vm.mappedHandle != handle || !object->mapped)) return 181;
    if (!port.idle()) return 182;
    int failure = 0;
    if (!port.observe() || !gpuVmAudit(vm) || !port.auditUpper()) failure = 183;
    bool held = false;
    if (!failure) {
        held = port.hold();
        if (!held) failure = 184;
    }
    if (!failure && (!port.observe() || !gpuVmAudit(vm) || !port.auditUpper())) failure = 185;
    if (!failure) {
        const unsigned pages = gpuVmMappedPages(*object);
        volatile uint64_t *leaves = vm.arena.mapping + 1024;
        for (unsigned index = 0; index < pages; index++)
            leaves[index] = map ? gpuVmPagePhysical(vm, *object, index) |
                (UINT64_C(3) << 53) | 0xf43U : 0;
        vm.live.tables.leaf_pages = map ? pages : 0;
        object->mapped = map;
        vm.mappedHandle = map ? handle : 0;
        if (!port.publish(leaves)) failure = 186;
        for (unsigned bank = 0; bank < 2 && !failure; bank++) {
            if (!port.sync(bank)) failure = 187 + int(bank);
            else vm.syncs++;
        }
        if (!failure && (!gpuVmAudit(vm) || !port.auditUpper() || !port.observe())) failure = 189;
    }
    if (failure) {
        vm.poisoned = vm.live.poisoned = 1;
        port.blockOwned();
    }
    if (!port.resume()) {
        vm.poisoned = vm.live.poisoned = 1;
        port.blockOwned();
        if (!failure) failure = 190;
    }
    if (!failure) vm.live.generation++;
    return failure;
}
