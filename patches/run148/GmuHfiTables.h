#pragma once
#include <stdint.h>

struct FairladyGmuHfiTables {
    uint32_t perf[17], bandwidth[160];
};

struct FairladyGmuTableResource {
    uint32_t address, auxiliary, bytes;
};

struct FairladyGmuTableArc {
    uint16_t levels[32];
    unsigned count;
};

template <class Port>
static int gmuTableLookup(Port &port, uint32_t firstId, uint32_t secondId,
    unsigned kind, FairladyGmuTableResource *resource)
{
    *resource = {};
    unsigned matches = 0;
    if (port.databaseRead(4) != 0x0c0330dbU) return -1;
    for (unsigned slave = 0; slave < 8; slave++) {
        const unsigned header = 8 + slave * 16;
        const uint32_t first = port.databaseRead(header), second = port.databaseRead(header + 4);
        if (!(first & 0xffffU)) break;
        const unsigned entries = 144 + (first >> 16), count = second >> 16;
        if ((entries & 3U) || entries > 0x20000 || count > (0x20000 - entries) / 24) return -1;
        for (unsigned entry = 0; entry < count; entry++) {
            const unsigned at = entries + entry * 24;
            if (port.databaseRead(at) != firstId || port.databaseRead(at + 4) != secondId) continue;
            const uint32_t address = port.databaseRead(at + 16), extent = port.databaseRead(at + 20);
            const unsigned bytes = extent & 0xffffU, auxiliary = 144 + (second & 0xffffU) + (extent >> 16);
            if ((first & 0xffffU) != kind || ((address >> 16) & 7U) != kind || (address & 3U) ||
                !bytes || auxiliary > 0x20000 || bytes > 0x20000 - auxiliary) return -1;
            *resource = {address, auxiliary, bytes};
            matches++;
        }
    }
    return matches > 1 ? -1 : int(matches);
}

template <class Port>
static int gmuTableArc(Port &port, uint32_t firstId, uint32_t secondId, FairladyGmuTableArc *arc)
{
    *arc = {};
    FairladyGmuTableResource resource;
    const int found = gmuTableLookup(port, firstId, secondId, 3, &resource);
    if (found != 1) return found;
    if ((resource.auxiliary & 1U) || (resource.bytes & 1U) || resource.bytes > 64) return -1;
    bool padding = false;
    unsigned previous = 0;
    for (unsigned index = 0; index < resource.bytes / 2; index++) {
        const unsigned offset = resource.auxiliary + index * 2;
        const unsigned level = uint16_t(port.databaseRead(offset & ~3U) >> ((offset & 2U) * 8));
        if (!index && level) return -1;
        if (index && !level) padding = true;
        if (padding) { if (level) return -1; continue; }
        if (level < previous || level > 512) return -1;
        previous = level;
        arc->levels[arc->count++] = uint16_t(level);
    }
    return arc->count > 1 ? 1 : 0;
}

static inline bool gmuTableVote(const FairladyGmuTableArc &primary, const FairladyGmuTableArc &secondary,
    unsigned requested, uint32_t *vote)
{
    if (!primary.count || !secondary.count) return false;
    unsigned first = 0, second = 0;
    while (first < primary.count && primary.levels[first] < requested) first++;
    if (first == primary.count) return false;
    while (second + 1 < secondary.count && secondary.levels[second] < primary.levels[first]) second++;
    *vote = (uint32_t(primary.levels[first]) << 16) | (second << 8) | first;
    return true;
}

struct FairladyGmuTableBcm {
    uint32_t address, unit, width, vcd;
};

template <class Port>
static bool gmuTableBcm(Port &port, uint32_t id, bool fixed, FairladyGmuTableBcm *bcm)
{
    FairladyGmuTableResource resource;
    if (gmuTableLookup(port, id, 0, 5, &resource) != 1 || resource.bytes != 8 ||
        (resource.auxiliary & 3U)) return false;
    const uint32_t unit = port.databaseRead(resource.auxiliary), data = port.databaseRead(resource.auxiliary + 4);
    if (unit == 0xffffffffU || data == 0xffffffffU || (!fixed && (!unit || !(data & 0xffffU)))) return false;
    *bcm = {resource.address, unit, data & 0xffffU, (data >> 16) & 255U};
    return true;
}

static inline uint32_t gmuTableBcmCommand(const FairladyGmuTableBcm &bcm, unsigned busWidth,
    uint32_t bandwidth, bool commit, bool fixed, bool performance)
{
    if (fixed) return (uint32_t(commit) << 30) | (uint32_t(bandwidth != 0) << 29) |
        (bandwidth && performance ? 4U : 0U);
    uint64_t peak = uint64_t(bandwidth) * bcm.width / busWidth * 1000 / bcm.unit;
    if (bandwidth && !peak) peak = 1;
    if (peak > 0x3fffU) peak = 0x3fffU;
    return (uint32_t(commit) << 30) | (uint32_t(peak != 0) << 29) | uint32_t(peak);
}

template <class Port>
static bool gmuBuildHfiTables(Port &port, FairladyGmuHfiTables *tables)
{
    *tables = {};
    FairladyGmuTableArc gx, cx, mx, gmxc;
    if (gmuTableArc(port, 0x2e786667, 0x006c766c, &gx) != 1 ||
        gmuTableArc(port, 0x6c2e7863, 0x00006c76, &cx) != 1 ||
        gmuTableArc(port, 0x6c2e786d, 0x00006c76, &mx) != 1) return false;
    const int dedicated = gmuTableArc(port, 0x63786d67, 0x6c766c2e, &gmxc);
    if (dedicated < 0) return false;
    const FairladyGmuTableArc &gxSecondary = dedicated ? gmxc : mx;
    uint32_t gxVote, cxVote, zeroVote;
    if (!gmuTableVote(gx, gxSecondary, 0x34, &gxVote) ||
        !gmuTableVote(cx, mx, 0x38, &cxVote) || !gmuTableVote(cx, mx, 0, &zeroVote)) return false;
    unsigned dependent = 0;
    while (dependent + 1 < mx.count && mx.levels[dependent] < 0x34) dependent++;
    const uint32_t perf[] = {0x100000U | (17U << 8) | 15U, 0, 1,
        2, 3, 0, 0xffffffffU, 0, gxVote, 0xffffc0ffU | (dependent << 8), 222000,
        2, 2, zeroVote, 0, cxVote, 475000};
    for (unsigned index = 0; index < 17; index++) tables->perf[index] = perf[index];
    FairladyGmuTableBcm bcms[4];
    const uint32_t ids[] = {0x00304853, 0x0030434d, 0x00564341, 0x00304e43};
    for (unsigned index = 0; index < 4; index++)
        if (!gmuTableBcm(port, ids[index], index == 2, &bcms[index])) return false;
    const uint32_t ddr[] = {0, 0x209a8e, 0x50a524, 0x5caf6a, 0x65ce03, 0x7cb163,
        0xa3140c, 0xbdf5c2, 0xdbb3e5, 0xfbc520, 0x11ce903, 0x13ddf1f};
    const uint32_t cnoc[] = {0, 100};
    uint32_t *bandwidth = tables->bandwidth;
    bandwidth[0] = 0x200000U | (160U << 8) | 3U;
    bandwidth[1] = 12; bandwidth[2] = 1; bandwidth[3] = 3; bandwidth[4] = 1;
    for (unsigned command = 0; command < 3; command++) {
        const bool commit = command == 2 || bcms[command].vcd != bcms[command + 1].vcd;
        if (commit) bandwidth[5] |= 1U << command;
        bandwidth[24 + command] = bcms[command].address;
        for (unsigned level = 0; level < 12; level++)
            bandwidth[32 + level * 8 + command] = gmuTableBcmCommand(bcms[command],
                command ? 4 : 16, ddr[level], commit, command == 2, ddr[level] >= 10687500);
    }
    bandwidth[6] = bcms[3].address;
    for (unsigned level = 0; level < 2; level++)
        bandwidth[12 + level * 6] = gmuTableBcmCommand(bcms[3], 4, cnoc[level], true, false, false);
    return true;
}
