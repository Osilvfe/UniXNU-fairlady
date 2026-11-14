#include <cassert>
#include <cstdio>
#include <initializer_list>
#include "GmuMemoryAccess.h"

static uint64_t tables[16 * 512];
static constexpr uint64_t tablePhysical = 0x120000000;
static constexpr uint64_t addressMask = 0x0000fffffffff000;

static uint64_t leaf(uint64_t address, const ArmSmmu4KResult &result)
{
    uint64_t table = result.root_physical;
    for (unsigned level = result.start_level; level < 4; level++) {
        assert(table >= tablePhysical && table < tablePhysical + sizeof(tables));
        const unsigned shift = 39 - 9 * level;
        const unsigned mask = level == result.start_level ? (1U << (32 - shift)) - 1U : 511U;
        const uint64_t descriptor = tables[(table - tablePhysical) / 8 + ((address >> shift) & mask)];
        assert((descriptor & 3U) == 3U);
        if (level == 3) return descriptor;
        table = descriptor & addressMask;
    }
    assert(false);
    return 0;
}

int main()
{
    const ArmSmmu4KConfig config = {32, 36, tablePhysical, 1024};
    ArmSmmu4KResult result;
    ArmSmmu4KRange old[] = {{0x4000, 0x130000000, 4096, 7, 1, 3},
                          {0x60014000, 0x130001000, 4096, 3, 1, 3}};
    assert(ArmSmmu4KBuild(&config, old, 2, tables, 16, &result) == ArmSmmu4KSuccess);
    const uint64_t oldCode = leaf(0x4000, result), oldData = leaf(0x60014000, result);
    assert((oldCode & 0xc0U) == 0x40U && (oldData & 0xc0U) == 0x40U);
    ArmSmmu4KRange current[] = {
        {0x4000, 0x130000000, 4096, gmuMemoryPermissions(0x4000), 1, 3},
        {0x60014000, 0x130001000, 4096, gmuMemoryPermissions(0x60014000), 1, 3}};
    assert(ArmSmmu4KBuild(&config, current, 2, tables, 16, &result) == ArmSmmu4KSuccess);
    const uint64_t code = leaf(0x4000, result), data = leaf(0x60014000, result);
    assert((code & 0xc0U) == 0 && (data & 0xc0U) == 0);
    assert((oldCode ^ code) == 0x40U && (oldData ^ data) == 0x40U);
    assert(!(code & (UINT64_C(3) << 53)) && (data & (UINT64_C(3) << 53)) == (UINT64_C(3) << 53));
    assert((code & addressMask) == 0x130000000 && (data & addressMask) == 0x130001000);
    for (uint32_t address : {0x4000U, 0x100000U, 0x200000U, 0x300000U})
        assert(gmuMemoryPermissions(address) == 15);
    for (uint32_t address : {0x60000000U, 0x60014000U, 0x60018000U, 0x60019000U, 0xc0000000U})
        assert(gmuMemoryPermissions(address) == 11);
    const uint32_t photographedFsr = 0x408, photographedSyndrome = 0x70063;
    assert(photographedFsr & (1U << 3));
    assert(photographedSyndrome & (1U << 6));
    assert(photographedSyndrome & (1U << 5));
    assert(!(photographedSyndrome & (1U << 4)) && (photographedSyndrome & 3U) == 3);
    puts("PASS: old AP01 versus vendor GMU privileged AP00; physical/cache/shareability/AF preserved, only firmware regions executable");
}
