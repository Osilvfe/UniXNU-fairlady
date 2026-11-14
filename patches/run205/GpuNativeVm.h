#pragma once
#include "GpuVmSeq.h"

static bool gpuNativeVmAvailable(const FairladyGpuVm &vm)
{
    if (vm.nativeActive || vm.poisoned || vm.live.poisoned || vm.mappedHandle || vm.allocated ||
        vm.live.tables.leaf_pages || !gpuVmAudit(vm)) return false;
    for (const auto &object : vm.objects)
        if (object.handle || object.references || object.mapped) return false;
    for (const auto &page : vm.nativePages) if (page.owner) return false;
    return true;
}

template <class Port>
static bool gpuNativeVmActivate(Port &port, FairladyGpuVm &vm, bool active)
{
    if (vm.poisoned || vm.live.poisoned || vm.nativeActive == active || !port.idle() ||
        !port.observe() || !port.auditUpper() || !gpuVmAudit(vm)) return false;
    for (const auto &object : vm.objects) if (object.handle) return false;
    for (const auto &page : vm.nativePages) if (page.owner) return false;
    vm.nativeActive = active;
    return true;
}

template <class Port>
static int gpuNativeVmChange(Port &port, FairladyGpuVm &vm, uint32_t handle, uint64_t address,
    const uint64_t *physical, unsigned pages, unsigned permissions, unsigned shareability, bool map)
{
    if (!vm.nativeActive || vm.poisoned || vm.live.poisoned) return 280;
    if (!handle || !pages || (address & 4095) || address < gpuVmAddress ||
        address - gpuVmAddress >= gpuVmBytes || uint64_t(pages) * 4096 > gpuVmBytes - (address - gpuVmAddress) ||
        (map && (!physical || (permissions != 1 && permissions != 3) || (shareability != 2 && shareability != 3)))) return 281;
    const unsigned first = unsigned((address - gpuVmAddress) / 4096);
    for (unsigned index = 0; index < pages; index++) {
        const auto &page = vm.nativePages[first + index];
        if (map ? page.owner != 0 : page.owner != handle) return 281;
        if (map && (!physical[index] || (physical[index] & 4095) || physical[index] >= (UINT64_C(1) << 36))) return 281;
    }
    if (!port.idle() || !port.observe() || !gpuVmAudit(vm) || !port.auditUpper()) return 282;
    int failure = 0;
    const bool held = port.hold();
    if (!held) failure = 283;
    if (!failure && (!port.observe() || !gpuVmAudit(vm) || !port.auditUpper())) failure = 284;
    if (!failure) {
        bool dirty[gpuVmTablePages] = {};
        for (unsigned index = 0; index < pages; index++) {
            auto *leaf = gpuVmLeaf(vm, address + uint64_t(index) * 4096);
            if (!leaf) { failure = 285; break; }
            const unsigned table = unsigned((leaf - vm.arena.mapping) / 512);
            if (table >= gpuVmTablePages) { failure = 285; break; }
            *leaf = map ? physical[index] | (UINT64_C(3) << 53) | 0xc43U |
                (uint64_t(shareability) << 8) | ((permissions & 2) ? 0 : 0x80U) : 0;
            vm.nativePages[first + index] = map ? FairladyGpuNativePage{
                physical[index], handle, permissions, shareability} : FairladyGpuNativePage{};
            dirty[table] = true;
        }
        vm.live.tables.leaf_pages = map ? vm.live.tables.leaf_pages + pages : vm.live.tables.leaf_pages - pages;
        for (unsigned table = 0; table < gpuVmTablePages && !failure; table++)
            if (dirty[table] && !port.publish(vm.arena.mapping + table * 512)) failure = 286;
        for (unsigned bank = 0; bank < 2 && !failure; bank++) {
            if (!port.sync(bank)) failure = 287 + int(bank);
            else vm.syncs++;
        }
        if (!failure && (!gpuVmAudit(vm) || !port.auditUpper() || !port.observe())) failure = 289;
    }
    if (failure) { vm.poisoned = vm.live.poisoned = 1; port.blockOwned(); }
    if (!port.resume()) {
        vm.poisoned = vm.live.poisoned = 1; port.blockOwned();
        if (!failure) failure = 290;
    }
    if (!failure) vm.live.generation++;
    return failure;
}

