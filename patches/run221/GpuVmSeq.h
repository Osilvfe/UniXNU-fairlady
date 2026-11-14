#pragma once
#include "arm-smmu/ArmSmmu4KLive.h"
#include "GpuLayout.h"
#include "GpuComposeWire.h"

static constexpr uint64_t gpuVmAddress = UINT64_C(0x40000000);
static constexpr unsigned gpuVmPoolPages = 16;
static constexpr unsigned gpuVmSlots = 4;
static constexpr uint64_t gpuVmStride = UINT64_C(16) * 1024 * 1024;
static constexpr uint64_t gpuVmBytes = gpuVmStride * gpuVmSlots;
static constexpr unsigned gpuVmTablePages = 34;
static constexpr unsigned gpuVmExternalPages = 4095;
static constexpr unsigned gpuVmLeafBudget = unsigned(gpuVmBytes / 4096);

struct FairladyGpuBo {
    uint32_t handle, first, pages, references, mapped;
    uint64_t external[gpuVmExternalPages];
    FgpuLayout layout;
    uint32_t generic, initialColor, owned, readStamp, source, composed, scanout;
    uint64_t digest, scanoutBytes;
    FgpuCompose composition;
    uint64_t address;
};

struct FairladyGpuNativePage {
    uint64_t physical;
    uint32_t owner, permissions, shareability;
};

struct FairladyGpuVm {
    ArmSmmu4KLiveArena arena;
    ArmSmmu4KLiveState live;
    FairladyGpuBo objects[gpuVmSlots];
    volatile uint32_t *host;
    uint64_t physical;
    uint32_t allocated, nextHandle, mappedHandle, poisoned, syncs;
    bool nativeActive;
    FairladyGpuNativePage nativePages[gpuVmLeafBudget];
    ArmSmmu4KRange auditRanges[gpuVmLeafBudget];
};

static inline FairladyGpuBo *gpuVmFind(FairladyGpuVm &vm, uint32_t handle)
{
    if (!handle) return nullptr;
    for (auto &object : vm.objects) if (object.handle == handle) return &object;
    return nullptr;
}

static inline uint64_t gpuVmSpan(const FairladyGpuBo &object)
{
    (void)object;
    return gpuVmStride;
}

static inline uint32_t gpuVmAllocate(FairladyGpuVm &vm, unsigned pages, uint64_t span = gpuVmStride)
{
    if (vm.poisoned || vm.nativeActive || !vm.live.prepared || !vm.host || !pages || pages > gpuVmPoolPages ||
        vm.nextHandle == UINT32_MAX) return 0;
    FairladyGpuBo *slot = nullptr;
    if (span != gpuVmStride) return 0;
    for (auto &object : vm.objects) {
        if (object.handle) continue;
        const uint64_t address = uint64_t(&object - vm.objects) * gpuVmStride;
        if (span > gpuVmBytes - address) continue;
        bool overlap = false;
        for (const auto &peer : vm.objects) if (peer.handle) {
            const uint64_t start = uint64_t(&peer - vm.objects) * gpuVmStride;
            if (address < start + gpuVmSpan(peer) && start < address + span) overlap = true;
        }
        if (!overlap) { slot = &object; break; }
    }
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
    return {object.generic ? object.address : gpuVmAddress, vm.physical + object.first * UINT64_C(4096), object.pages * UINT64_C(4096),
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

static inline unsigned gpuVmPagePermissions(const FairladyGpuBo &object, unsigned index)
{
    return ArmSmmu4KRead | ((object.scanout == 2 && index + 1 < gpuVmMappedPages(object)) ? 0U : ArmSmmu4KWrite);
}

static inline uint64_t gpuVmObjectAddress(const FairladyGpuBo &object)
{
    return object.generic ? object.address : gpuVmAddress;
}

static inline volatile uint64_t *gpuVmLeaf(FairladyGpuVm &vm, uint64_t address)
{
    if (address < vm.arena.iova || address - vm.arena.iova >= vm.arena.bytes) return nullptr;
    unsigned page = 0;
    for (unsigned level = vm.live.tables.start_level; level < 3; level++) {
        const uint64_t entry = vm.arena.mapping[page * 512 + ((address >> (39 - level * 9)) & 511)];
        const uint64_t physical = entry & UINT64_C(0x0000fffffffff000);
        if (entry != (physical | 3U) || physical < vm.arena.config.table_physical ||
            physical - vm.arena.config.table_physical >= vm.live.tables.table_pages * 4096) return nullptr;
        page = unsigned((physical - vm.arena.config.table_physical) / 4096);
    }
    return vm.arena.mapping + page * 512 + ((address >> 12) & 511);
}

static inline bool gpuVmAudit(const FairladyGpuVm &vm)
{
    const auto *legacy = gpuVmFind(const_cast<FairladyGpuVm &>(vm), vm.mappedHandle);
    if (vm.mappedHandle && (!legacy || !legacy->mapped || legacy->generic)) return false;
    auto *ranges = const_cast<FairladyGpuVm &>(vm).auditRanges;
    unsigned count = 0;
    for (unsigned index = 0; index < gpuVmLeafBudget; index++) {
        const auto &page = vm.nativePages[index];
        if (!page.owner) {
            if (page.physical || page.permissions || page.shareability) return false;
            continue;
        }
        if (!vm.nativeActive || !page.physical || (page.physical & 4095) || page.physical >= (UINT64_C(1) << 36) ||
            (page.permissions != 1 && page.permissions != 3) || (page.shareability != 2 && page.shareability != 3)) return false;
        const uint64_t address = gpuVmAddress + uint64_t(index) * 4096;
        if (count && ranges[count - 1].iova + ranges[count - 1].bytes == address &&
            ranges[count - 1].physical + ranges[count - 1].bytes == page.physical &&
            ranges[count - 1].permissions == page.permissions && ranges[count - 1].shareability == page.shareability)
            ranges[count - 1].bytes += 4096;
        else {
            if (count >= gpuVmLeafBudget) return false;
            ranges[count++] = {address, page.physical, 4096, page.permissions, 0, page.shareability};
        }
    }
    for (const auto &object : vm.objects) {
        if (vm.nativeActive && object.handle) return false;
        if (!object.mapped) continue;
        if (!object.handle || (!object.generic && &object != legacy) ||
            (object.generic && (legacy || object.address != gpuVmAddress + (&object - vm.objects) * gpuVmStride)) ||
            uint64_t(gpuVmMappedPages(object)) * 4096 > gpuVmSpan(object)) return false;
        if (object.external[0]) {
            if (gpuVmMappedPages(object) > gpuVmExternalPages + 1) return false;
            for (unsigned index = 0; index < gpuVmMappedPages(object); index++) {
                const uint64_t address = gpuVmObjectAddress(object) + index * UINT64_C(4096);
                const uint64_t physical = gpuVmPagePhysical(vm, object, index);
                const unsigned permissions = gpuVmPagePermissions(object, index);
                if (count && ranges[count - 1].iova + ranges[count - 1].bytes == address &&
                    ranges[count - 1].physical + ranges[count - 1].bytes == physical &&
                    ranges[count - 1].permissions == permissions) ranges[count - 1].bytes += 4096;
                else {
                    if (count >= gpuVmLeafBudget) return false;
                    ranges[count++] = {address, physical, 4096, permissions, 0, 3};
                }
            }
        } else ranges[count++] = gpuVmRange(vm, object);
    }
    ArmSmmu4KLiveResult result = {};
    return ArmSmmu4KLiveAudit(&vm.arena, &vm.live, count ? ranges : nullptr, count,
        &result) == ArmSmmu4KSuccess;
}

template <class Port>
static int gpuVmChange(Port &port, FairladyGpuVm &vm, uint32_t handle, bool map)
{
    auto *object = gpuVmFind(vm, handle);
    if (vm.poisoned || vm.live.poisoned || vm.nativeActive) return 180;
    if (!object || object->references || (map ? object->mapped : !object->mapped)) return 181;
    if (object->generic) {
        if (vm.mappedHandle || object->address != gpuVmAddress + (object - vm.objects) * gpuVmStride) return 181;
    } else {
        if (map ? vm.mappedHandle != 0 : vm.mappedHandle != handle) return 181;
        for (const auto &peer : vm.objects) if (peer.generic && peer.mapped) return 181;
    }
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
        bool dirty[gpuVmTablePages] = {};
        for (unsigned index = 0; index < pages; index++) {
            auto *leaf = gpuVmLeaf(vm, gpuVmObjectAddress(*object) + index * UINT64_C(4096));
            if (!leaf) { failure = 186; break; }
            const unsigned page = unsigned((leaf - vm.arena.mapping) / 512);
            if (page >= gpuVmTablePages) { failure = 186; break; }
            *leaf = map ? gpuVmPagePhysical(vm, *object, index) | (UINT64_C(3) << 53) | 0xf43U |
                ((gpuVmPagePermissions(*object, index) & ArmSmmu4KWrite) ? 0 : 0x80U) : 0;
            dirty[page] = true;
        }
        vm.live.tables.leaf_pages = map ? vm.live.tables.leaf_pages + pages : vm.live.tables.leaf_pages - pages;
        object->mapped = map;
        if (!object->generic) vm.mappedHandle = map ? handle : 0;
        for (unsigned page = 0; page < gpuVmTablePages && !failure; page++)
            if (dirty[page] && !port.publish(vm.arena.mapping + page * 512)) failure = 186;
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

