#pragma once
#include "GmuHfiPrepare.h"
#include "GmuMemoryAccess.h"

enum : uint32_t {
    gmuServicePoolBytes = 2 * 1024 * 1024,
    gmuServicePoolCount = 8,
    gmuServiceCapacity = 32,
    gmuServicePageBudget = 8192,
    gmuServiceTablePages = 32,
};

struct FairladyGmuServicePool {
    uint32_t address, offset, used;
};

struct FairladyGmuAllocation {
    uint32_t flags, kind, handle, size, align, offset, bytes, gmuAddress;
    uint64_t gpuAddress;
    bool executable = false;
};

struct FairladyGmuServiceMemory {
    FairladyGmuServicePool pools[gmuServicePoolCount];
    FairladyGmuAllocation entries[gmuServiceCapacity];
    uint32_t count, bytes, gpuCount, prepared;
};

struct FairladyGmuMemRequest {
    uint64_t gpuAddress;
    uint32_t flags, kind, hostHandle, gmuHandle, gmuAddress, size, align;
};

struct FairladyGmuServiceReport {
    uint32_t requests, allocations, bytes, counters, scales, kind, flags, size;
};

static inline unsigned gmuServicePoolIndex(uint32_t flags)
{
    const unsigned permissions = !(flags & 1U) ? 3U : ((flags >> 4) & 3U);
    return permissions | ((flags & 128U) ? 4U : 0U);
}

static inline unsigned gmuServicePermissions(unsigned index)
{
    return ArmSmmu4KRead | ((index & 1U) ? unsigned(ArmSmmu4KPrivileged) : 0U) |
        ((index & 2U) ? unsigned(ArmSmmu4KWrite) : 0U);
}

static inline bool gmuAddServiceMemory(FairladyGmuMemoryPlan *plan, FairladyGmuServiceMemory *memory)
{
    if (!plan || !memory || !plan->count || plan->count > 24 - gmuServicePoolCount ||
        plan->bytes > 32 * 1024 * 1024 - gmuServicePoolCount * gmuServicePoolBytes) return false;
    FairladyGmuMemoryPlan expanded = *plan;
    FairladyGmuServiceMemory prepared = {};
    uint64_t starts[2] = {kGmuNoncachedBase, kGmuCacheBase};
    for (unsigned index = 0; index < plan->count; index++) {
        const auto &region = plan->regions[index];
        for (unsigned area = 0; area < 2; area++) {
            const uint32_t base = area ? kGmuCacheBase : kGmuNoncachedBase;
            const uint32_t size = area ? kGmuCacheBytes : kGmuNoncachedBytes;
            if (fairlady_gmu_seq::inside(region.address, region.bytes, base, size) &&
                uint64_t(region.address) + region.bytes > starts[area])
                starts[area] = uint64_t(region.address) + region.bytes;
        }
    }
    for (unsigned area = 0; area < 2; area++) {
        starts[area] = (starts[area] + gmuServicePoolBytes - 1) & ~uint64_t(gmuServicePoolBytes - 1);
        const uint32_t base = area ? kGmuCacheBase : kGmuNoncachedBase;
        const uint32_t size = area ? kGmuCacheBytes : kGmuNoncachedBytes;
        if (starts[area] > UINT32_MAX || !fairlady_gmu_seq::inside(uint32_t(starts[area]),
            4 * gmuServicePoolBytes, base, size)) return false;
        for (unsigned mode = 0; mode < 4; mode++) {
            const uint32_t address = uint32_t(starts[area]) + mode * gmuServicePoolBytes;
            const unsigned pool = area * 4 + mode;
            prepared.pools[pool] = {address, expanded.bytes, 0};
            expanded.regions[expanded.count++] = {address, gmuServicePoolBytes, expanded.bytes};
            expanded.bytes += gmuServicePoolBytes;
        }
    }
    for (unsigned index = 1; index < expanded.count; index++) {
        const auto region = expanded.regions[index];
        unsigned slot = index;
        while (slot && expanded.regions[slot - 1].address > region.address) {
            expanded.regions[slot] = expanded.regions[slot - 1];
            slot--;
        }
        expanded.regions[slot] = region;
    }
    prepared.prepared = 1;
    *plan = expanded;
    *memory = prepared;
    return true;
}

static inline bool gmuServiceKindAllowed(unsigned kind)
{
    return kind <= 4 || kind == 7 || kind == 8 || kind == 9 || kind == 10 ||
        (kind >= 14 && kind <= 18) || kind == 22 || kind == 24 || kind == 25 || kind == 27;
}

static inline int gmuServiceValidate(const FairladyGmuMemRequest &request)
{
    if ((request.flags & ~0x3ffU) || !(request.flags & 9U) ||
        !gmuServiceKindAllowed(request.kind)) return 90;
    if (!request.size || request.size > gmuServicePoolBytes || (request.align & 0xffff0000U) ||
        (request.align & 255U) > 21 || ((request.align >> 8) & 255U) > 21) return 91;
    return 0;
}

static inline int gmuServiceDecode(const uint32_t *packet, unsigned words, FairladyGmuMemRequest *request)
{
    if (!request) return 89;
    *request = {};
    if (!packet || words < 2 || (packet[0] & 0xf00ffU) != 20 ||
        ((packet[0] >> 8) & 255U) != words || packet[1] > 1 ||
        words != (packet[1] ? 11U : 10U)) return 89;
    request->gpuAddress = uint64_t(packet[2]) | (uint64_t(packet[3]) << 32);
    request->flags = packet[4]; request->kind = packet[5]; request->hostHandle = packet[6];
    request->gmuHandle = packet[7]; request->gmuAddress = packet[8]; request->size = packet[9];
    request->align = packet[1] ? packet[10] : 0;
    return gmuServiceValidate(*request);
}

template <class Backing>
static int gmuServiceAllocate(Backing &backing, FairladyGmuServiceMemory &memory, FairladyGmuMemRequest *request,
    bool bootGpu = false)
{
    if (!memory.prepared || !request || memory.count > gmuServiceCapacity) return 94;
    const int validation = gmuServiceValidate(*request);
    if (validation) return validation;
    const auto bootRegion = gmuGpuBootRegion(request->gmuHandle);
    if (bootGpu && (!bootRegion.address || request->kind || !(request->flags & 1U) ||
        (request->flags & 8U))) return 89;
    for (unsigned index = 0; index < memory.count; index++) {
        const auto &entry = memory.entries[index];
        if (entry.kind != request->kind || entry.handle != request->gmuHandle) continue;
        if (entry.flags != request->flags || entry.size != request->size || entry.align != request->align ||
            (bootGpu && entry.gpuAddress != bootRegion.address) ||
            (request->gpuAddress && request->gpuAddress != entry.gpuAddress) ||
            (request->gmuAddress && request->gmuAddress != entry.gmuAddress) ||
            (request->hostHandle && request->hostHandle != entry.handle)) return 89;
        request->gpuAddress = entry.gpuAddress;
        request->gmuAddress = entry.gmuAddress;
        request->hostHandle = entry.handle;
        return 0;
    }
    if (memory.count >= gmuServiceCapacity || request->gpuAddress || request->gmuAddress || request->hostHandle)
        return 89;
    const unsigned poolIndex = gmuServicePoolIndex(request->flags);
    auto &pool = memory.pools[poolIndex];
    if (pool.used > gmuServicePoolBytes || (pool.address & (gmuServicePoolBytes - 1)) ||
        pool.offset > 32 * 1024 * 1024 - gmuServicePoolBytes) return 94;
    unsigned vaPower = request->align & 255U, sizePower = (request->align >> 8) & 255U;
    if (vaPower < 12) vaPower = 12;
    if (sizePower < 12) sizePower = 12;
    const uint32_t alignment = 1U << vaPower, sizeAlignment = 1U << sizePower;
    const uint32_t offset = (pool.used + alignment - 1) & ~(alignment - 1);
    const uint32_t bytes = (request->size + sizeAlignment - 1) & ~(sizeAlignment - 1);
    if (offset > gmuServicePoolBytes || bytes > gmuServicePoolBytes - offset) return 91;
    if (bootGpu && (bytes > bootRegion.capacity || (bootRegion.address & (alignment - 1U)))) return 91;
    FairladyGmuAllocation entry = {request->flags, request->kind, request->gmuHandle,
        request->size, request->align, pool.offset + offset, bytes,
        (request->flags & 8U) ? pool.address + offset : 0U,
        (request->flags & 1U) ? (bootGpu ? bootRegion.address :
            gmuGpuGlobalBase + gmuGpuServiceOffset + poolIndex * gmuServicePoolBytes + offset) : 0};
    if (entry.gpuAddress) {
        for (unsigned index = 0; index < memory.count; index++) {
            const auto &other = memory.entries[index];
            if ((other.flags & 1U) && entry.gpuAddress < other.gpuAddress + other.bytes &&
                other.gpuAddress < entry.gpuAddress + entry.bytes) return 89;
        }
    }
    if (!backing.commit(memory, entry)) return 92;
    memory.entries[memory.count++] = entry;
    pool.used = offset + bytes;
    memory.bytes += bytes;
    memory.gpuCount += (request->flags & 1U) != 0;
    request->gpuAddress = entry.gpuAddress;
    request->gmuAddress = entry.gmuAddress;
    request->hostHandle = entry.handle;
    return 0;
}

static inline void gmuServiceReply(const FairladyGmuMemRequest &request, uint32_t *packet)
{
    packet[2] = uint32_t(request.gpuAddress);
    packet[3] = uint32_t(request.gpuAddress >> 32);
    packet[4] = request.flags; packet[5] = request.kind; packet[6] = request.hostHandle;
    packet[7] = request.gmuHandle; packet[8] = request.gmuAddress; packet[9] = request.size;
    packet[10] = request.align;
}

static inline bool gmuBuildServiceGpuTables(const FairladyGmuServiceMemory &memory,
    const FairladyGmuAllocation &entry, uint64_t arenaPhysical, uint64_t tablePhysical,
    uint64_t *tables, ArmSmmu4KResult *result, bool append = true, unsigned inputBits = 32)
{
    if (memory.count + unsigned(append) > gmuServiceCapacity || !arenaPhysical || !tablePhysical) return false;
    ArmSmmu4KRange ranges[gmuServiceCapacity] = {};
    unsigned count = 0;
    for (unsigned index = 0; index < memory.count + unsigned(append); index++) {
        const auto &allocation = index == memory.count ? entry : memory.entries[index];
        if (!(allocation.flags & 1U)) continue;
        const unsigned permissions = ArmSmmu4KRead |
            (allocation.executable ? unsigned(ArmSmmu4KExecute) : 0U) |
            ((allocation.flags & 2U) ? unsigned(ArmSmmu4KPrivileged) : 0U) |
            ((allocation.flags & 4U) ? unsigned(ArmSmmu4KWrite) : 0U);
        const uint64_t address = gmuGpuTableAddress(allocation.gpuAddress);
        if (!address || allocation.bytes > gmuGpuGlobalBytes - (allocation.gpuAddress - gmuGpuGlobalBase)) return false;
        ranges[count++] = {address, arenaPhysical + allocation.offset,
            allocation.bytes, permissions, 0, 3};
    }
    for (unsigned index = 1; index < count; index++) {
        const auto range = ranges[index];
        unsigned slot = index;
        while (slot && ranges[slot - 1].iova > range.iova) { ranges[slot] = ranges[slot - 1]; slot--; }
        ranges[slot] = range;
    }
    const ArmSmmu4KConfig config = {inputBits, 36, tablePhysical, gmuServicePageBudget};
    return ArmSmmu4KBuildUpper(&config, ranges, count, tables, gmuServiceTablePages, result) == ArmSmmu4KSuccess;
}
