#include <cassert>
#include <cstdio>
#include <cstring>
#include "GmuHfiTables.h"
#include "hfi-database-fixture.h"

int main()
{
    TableDatabase database;
    FairladyGmuHfiTables tables;
    assert(gmuBuildHfiTables(database, &tables));
    TableDatabase fixedBcm;
    fixedBcm.data[1184] = fixedBcm.data[1188] = 0;
    assert(gmuBuildHfiTables(fixedBcm, &tables));
    assert(gmuBuildHfiTables(database, &tables));
    const uint32_t expected[] = {0x10110f, 0, 1, 2, 3, 0, 0xffffffffU, 0,
        0x340303, 0xffffc3ff, 222000, 2, 2, 0, 0, 0x380404, 475000};
    assert(!memcmp(tables.perf, expected, sizeof(expected)));
    assert(tables.bandwidth[0] == 0x20a003 && tables.bandwidth[1] == 12);
    assert(tables.bandwidth[2] == 1 && tables.bandwidth[3] == 3 && tables.bandwidth[4] == 1);
    assert(tables.bandwidth[5] == 5 && tables.bandwidth[6] == 0x5000c);
    assert(tables.bandwidth[12] == 0x40000000 && tables.bandwidth[18] == 0x60000064);
    assert(tables.bandwidth[24] == 0x50000 && tables.bandwidth[25] == 0x50004 && tables.bandwidth[26] == 0x50008);
    assert(tables.bandwidth[32] == 0x40000000 && !tables.bandwidth[33] && tables.bandwidth[34] == 0x40000000);
    for (unsigned level = 1; level < 12; level++) {
        assert(tables.bandwidth[32 + level * 8] == 0x60003fff);
        assert(tables.bandwidth[33 + level * 8] == 0x20003fff);
        assert(tables.bandwidth[34 + level * 8] == (level >= 6 ? 0x60000004U : 0x60000000U));
        for (unsigned index = 3; index < 8; index++) assert(!tables.bandwidth[32 + level * 8 + index]);
    }
    for (unsigned level = 12; level < 16; level++)
        for (unsigned index = 0; index < 8; index++) assert(!tables.bandwidth[32 + level * 8 + index]);
    FairladyGmuTableBcm bcm = {0x50000, 1000000, 1, 0};
    assert(gmuTableBcmCommand(bcm, 16, 1, false, false, false) == 0x20000001);
    bcm = {0x50000, 3000, 9, 0};
    assert(gmuTableBcmCommand(bcm, 16, 100, true, false, false) == 0x60000012);
    bcm = {0x50000, 1, 0xffff, 0};
    assert(gmuTableBcmCommand(bcm, 4, 0xffffffffU, true, false, false) == 0x60003fff);
    TableDatabase absent;
    absent.data[12] = (3U << 16) | 512;
    assert(gmuBuildHfiTables(absent, &tables) && tables.perf[8] == 0x340303);
    TableDatabase dummy;
    for (unsigned offset = 752; offset < 784; offset += 4) dummy.data[offset] = 0;
    assert(gmuBuildHfiTables(dummy, &tables));
    TableDatabase dedicated;
    dedicated.data[752 + 4] = 48 | (56U << 16);
    assert(gmuBuildHfiTables(dedicated, &tables) && tables.perf[8] == 0x340303);
    dedicated.data[752 + 4] = 40 | (48U << 16);
    assert(gmuBuildHfiTables(dedicated, &tables) && tables.perf[8] == 0x340403);
    for (unsigned failure = 0; failure < 13; failure++) {
        TableDatabase bad;
        if (failure == 0) bad.data[4] = 0;
        if (failure == 1) bad.data[8] = 0xffff0003;
        if (failure == 2) bad.data[12] |= 0xffff0000U;
        if (failure == 3) bad.data[144] = 0;
        if (failure == 4) bad.data[144 + 20] = 31;
        if (failure == 5) bad.data[656] = 1;
        if (failure == 6) bad.data[656 + 4] = 0xffff;
        if (failure == 7) bad.data[144 + 16] = 0x50000;
        if (failure == 8) bad.data[1168] = 0;
        if (failure == 9) bad.data[1172] = 0;
        if (failure == 10) bad.data[400 + 20] = 9;
        if (failure == 11) bad.data[400 + 20] = 0xffff0008U;
        if (failure == 12) { bad.data[144 + 3 * 24] = 0x6c2e7863; bad.data[148 + 3 * 24] = 0x6c76; }
        assert(!gmuBuildHfiTables(bad, &tables));
    }
    FairladyGmuTableArc tooLow = {{0, 16}, 2}, dependency = {{0, 32}, 2};
    uint32_t vote = 0;
    assert(!gmuTableVote(tooLow, dependency, 52, &vote));
    assert(gmuTableVote(dependency, tooLow, 32, &vote) && vote == 0x200101);
    puts("PASS: vendor Gen8 PERF/BW layout, real resource lookup contract, gmxc fallback, voltage dependencies, VCD commit, saturation and malformed DB refusal");
}
