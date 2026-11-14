#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>
#include "GmuServices.h"

static uint64_t gpuTables[gmuServiceTablePages * 512];
static constexpr uint64_t arenaPhysical = 0x130000000, tablePhysical = 0x120000000;

static uint64_t walk(const uint64_t *tables, uint64_t physical, uint64_t address)
{
    uint64_t table = physical, descriptor = 0;
    for (unsigned level = 1; level <= 3; level++) {
        assert(table >= physical && table < physical + gmuServiceTablePages * 4096);
        const unsigned width = level == 1 ? 2 : 9;
        descriptor = tables[(table - physical) / 8 + ((address >> (39 - level * 9)) & ((1U << width) - 1))];
        if ((descriptor & 3U) != 3U) return descriptor;
        table = descriptor & UINT64_C(0x0000fffffffff000);
    }
    return descriptor;
}

struct Backing {
    bool fail = false;
    unsigned commits = 0;
    ArmSmmu4KResult result = {};
    bool commit(const FairladyGmuServiceMemory &memory, const FairladyGmuAllocation &entry)
    {
        if (fail) return false;
        commits++;
        if (!(entry.flags & 1U)) return true;
        assert(gmuBuildServiceGpuTables(memory, entry, arenaPhysical, tablePhysical, gpuTables, &result));
        assert(result.leaf_pages);
        const uint64_t pte = walk(gpuTables, tablePhysical, entry.gpuAddress);
        assert((pte & UINT64_C(0x0000fffffffff000)) == arenaPhysical + entry.offset);
        assert(((pte >> 6) & 1) == !(entry.flags & 2U));
        assert(((pte >> 7) & 1) == !(entry.flags & 4U));
        assert((pte >> 53 & 3U) == 3 && !(pte & 4U));
        return true;
    }
};

static FairladyGmuServiceMemory prepare()
{
    FairladyGmuMemoryPlan plan = {};
    plan.count = 1; plan.bytes = 4096;
    plan.regions[0] = {0x4000, 4096, 0};
    FairladyGmuHfiLayout hfi;
    assert(gmuAddHfiMemory(&plan, &hfi));
    FairladyGmuServiceMemory memory;
    assert(gmuAddServiceMemory(&plan, &memory));
    assert(plan.count == 13 && memory.prepared && plan.bytes == 8 * gmuServicePoolBytes + 26 * 4096);
    for (unsigned index = 1; index < plan.count; index++)
        assert(uint64_t(plan.regions[index - 1].address) + plan.regions[index - 1].bytes <= plan.regions[index].address);
    for (unsigned pool = 0; pool < 8; pool++) {
        assert(!(memory.pools[pool].address & (gmuServicePoolBytes - 1)));
        assert(!(gmuServicePermissions(pool) & ArmSmmu4KExecute));
        assert(memory.pools[pool].offset + gmuServicePoolBytes <= plan.bytes);
    }
    return memory;
}

int main()
{
    Backing backing;
    auto memory = prepare();
    for (unsigned pool = 0; pool < 8; pool++) {
        FairladyGmuMemRequest request = {0, 1U | 8U | ((pool & 3U) << 4) | ((pool & 4U) ? 128U : 0U),
            1, 0, pool, 0, 1025, 0};
        assert(!gmuServiceAllocate(backing, memory, &request));
        assert(request.gmuAddress == memory.pools[pool].address && request.gpuAddress);
        assert(request.hostHandle == pool && memory.entries[pool].bytes == 4096);
    }
    for (unsigned index = 0; index < memory.count; index++) {
        const auto &entry = memory.entries[index];
        assert((walk(gpuTables, tablePhysical, entry.gpuAddress) & UINT64_C(0x0000fffffffff000)) == arenaPhysical + entry.offset);
    }
    FairladyGmuMemRequest repeat = {0, 9, 1, 0, 0, 0, 1025, 0};
    assert(!gmuServiceAllocate(backing, memory, &repeat) && memory.count == 8);
    const auto accepted = repeat;
    repeat.size++;
    assert(gmuServiceAllocate(backing, memory, &repeat) == 89 && memory.count == 8);
    repeat = accepted; repeat.gpuAddress++;
    assert(gmuServiceAllocate(backing, memory, &repeat) == 89);
    for (unsigned bits : {0U, 31U, 255U, 0xffffU, 0x10000U}) {
        FairladyGmuMemRequest malformed = {0, 8, 0, 0, 100, 0, 1, bits};
        const int result = gmuServiceAllocate(backing, memory, &malformed);
        assert(result == (bits ? 91 : 0));
    }
    for (unsigned alignment : {0U, 12U | (12U << 8), 16U | (12U << 8)}) {
        auto contextMemory = prepare();
        for (unsigned index = 0; index < 6; index++) {
            FairladyGmuMemRequest seed = {0, 0x33f, 9, 0, 100 + index, 0, 16384, 0};
            assert(!gmuServiceAllocate(backing, contextMemory, &seed));
        }
        FairladyGmuMemRequest context = {0, 0x33f, 4, 0, 12, 0, 0x13f000, alignment};
        assert(!gmuServiceAllocate(backing, contextMemory, &context));
        assert(contextMemory.count == 7 && context.hostHandle == 12 && context.gpuAddress && context.gmuAddress);
        const auto &entry = contextMemory.entries[6];
        assert(entry.size == 1276 * 1024 && !entry.executable);
        for (unsigned offset = 0; offset < entry.bytes; offset += 4096) {
            const uint64_t pte = walk(gpuTables, tablePhysical, entry.gpuAddress + offset);
            assert((pte & UINT64_C(0x0000fffffffff000)) == arenaPhysical + entry.offset + offset);
            assert(!(pte & (3U << 6)) && ((pte >> 53) & 3U) == 3U);
        }
        const auto saved = contextMemory;
        assert(!gmuServiceAllocate(backing, contextMemory, &context));
        assert(!memcmp(&saved, &contextMemory, sizeof(saved)));
        FairladyGmuMemRequest sandbox = {0, 0x33f, 25, 0, 13, 0, 16384, 0};
        assert(!gmuServiceAllocate(backing, contextMemory, &sandbox));
        assert(contextMemory.count == 8 && contextMemory.pools[3].used < gmuServicePoolBytes);
        FairladyGmuMemRequest exhaustedContext = {0, 0x33f, 4, 0, 14, 0, 0x13f000, alignment};
        assert(gmuServiceAllocate(backing, contextMemory, &exhaustedContext) == 91);
        assert(contextMemory.count == 8);
        FairladyGmuMemRequest secureContext = {0, 0x133f, 4, 0, 15, 0, 4096, 0};
        assert(gmuServiceAllocate(backing, contextMemory, &secureContext) == 90);
    }
    puts("PASS: photographed CSW kind4/33f/13f000, all319 real RW/NX-policy PTE pages, six prior allocations, AQE sandbox, repeat and bounded exhaustion");
    for (unsigned kind : {5U, 6U, 11U, 12U, 13U, 19U, 20U, 21U, 23U, 26U, 28U, UINT32_MAX}) {
        FairladyGmuMemRequest unsafe = {0, 9, kind, 0, 100, 0, 4096, 0};
        assert(gmuServiceAllocate(backing, memory, &unsafe) == 90);
    }
    for (unsigned flags : {0U, 0x1009U, 0x409U, 0xffffffffU}) {
        FairladyGmuMemRequest unsafe = {0, flags, 0, 0, 100, 0, 4096, 0};
        assert(gmuServiceAllocate(backing, memory, &unsafe) == 90);
    }
    for (unsigned power = 0; power <= 21; power++) {
        auto alignedMemory = prepare();
        FairladyGmuMemRequest aligned = {0, 0x3f, 1, 0, 1, 0, 17, power | (power << 8)};
        assert(!gmuServiceAllocate(backing, alignedMemory, &aligned));
        const uint32_t alignment = 1U << (power < 12 ? 12 : power);
        assert(!(aligned.gmuAddress & (alignment - 1)));
        assert(!(alignedMemory.entries[0].bytes & (alignment - 1)));
    }
    auto rollback = prepare();
    const auto before = rollback;
    FairladyGmuMemRequest failed = {0, 9, 1, 0, 7, 0, 4096, 0};
    backing.fail = true;
    assert(gmuServiceAllocate(backing, rollback, &failed) == 92);
    assert(!memcmp(&before, &rollback, sizeof(before)) && !failed.gmuAddress && !failed.gpuAddress);
    backing.fail = false;
    FairladyGmuMemRequest full = {0, 0x3f, 1, 0, 1, 0, gmuServicePoolBytes, 0};
    assert(!gmuServiceAllocate(backing, rollback, &full));
    FairladyGmuMemRequest exhausted = {0, 0x3f, 1, 0, 2, 0, 1, 0};
    assert(gmuServiceAllocate(backing, rollback, &exhausted) == 91 && rollback.count == 1);
    auto handles = prepare();
    for (unsigned index = 0; index < 32; index++) {
        FairladyGmuMemRequest allocated = {0, 8, 0, 0, index, 0, 4, 0};
        assert(!gmuServiceAllocate(backing, handles, &allocated));
    }
    FairladyGmuMemRequest overflow = {0, 8, 0, 0, 32, 0, 4, 0};
    assert(gmuServiceAllocate(backing, handles, &overflow) == 89);
    for (unsigned version = 0; version < 3; version++) {
        uint32_t packet[12] = {(11U << 8) | 20, version, 0, 0, 8, 0, 0, 42, 0, 123, 0};
        FairladyGmuMemRequest decoded;
        assert(gmuServiceDecode(packet, 11, &decoded) == (version == 1 ? 0 : 89));
        packet[0] = (10U << 8) | 20;
        assert(gmuServiceDecode(packet, 10, &decoded) == (version ? 89 : 0));
        for (unsigned words = 0; words < 10; words++) assert(gmuServiceDecode(packet, words, &decoded) == 89);
    }
    auto executable = prepare();
    FairladyGmuMemRequest microcode = {0, 0x303, 0, 0, 0xf0000000, 0, 8192, 0};
    assert(!gmuServiceAllocate(backing, executable, &microcode));
    executable.entries[0].executable = true;
    FairladyGmuAllocation unused = {};
    ArmSmmu4KResult result;
    assert(gmuBuildServiceGpuTables(executable, unused, arenaPhysical, tablePhysical, gpuTables, &result, false));
    assert(result.leaf_pages == 2);
    assert(!(walk(gpuTables, tablePhysical, microcode.gpuAddress) & (UINT64_C(3) << 53)));
    assert(walk(gpuTables, tablePhysical, microcode.gpuAddress) & (1U << 7));
    puts("PASS: real stripped SQE/AQE executable read-only GPU PTEs and complete frozen graph");
    puts("PASS: eight immutable GMU heaps, exact GPU inactive 4K tables/permissions, handles, alignment0..21, protocol versions, secure/MMIO refusal and failure retention");
}
