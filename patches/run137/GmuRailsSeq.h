#pragma once
#include <stddef.h>
#include <stdint.h>

struct FairladyGmuRail {
    uint32_t address, index, level, count;
};

struct FairladyGmuRailsReport {
    FairladyGmuRail cx, mx;
    uint32_t phase, tcs, acknowledgements, reset, sample, tcsStatus, irqStatus;
    int result;
};

template <class Port>
static uint16_t gmuRailsHalf(Port &port, unsigned offset)
{
    return uint16_t(port.databaseRead(offset & ~3U) >> ((offset & 2U) * 8));
}

template <class Port>
static bool gmuRailsLookup(Port &port, uint32_t id, FairladyGmuRail *rail)
{
    *rail = {};
    unsigned matches = 0;
    if (port.databaseRead(4) != 0x0c0330dbU) return false;
    for (unsigned slave = 0; slave < 8; slave++) {
        const unsigned header = 8 + slave * 16;
        const uint32_t first = port.databaseRead(header), second = port.databaseRead(header + 4);
        const unsigned kind = first & 0xffffU;
        if (!kind) break;
        const unsigned entries = 144 + (first >> 16), count = second >> 16;
        if ((entries & 3U) || entries > 0x20000 || count > (0x20000 - entries) / 24) return false;
        for (unsigned entry = 0; entry < count; entry++) {
            const unsigned at = entries + entry * 24;
            if (port.databaseRead(at) != id || port.databaseRead(at + 4) != 0x6c76U) continue;
            const uint32_t address = port.databaseRead(at + 16), extent = port.databaseRead(at + 20);
            const unsigned bytes = extent & 0xffffU, auxiliary = 144 + (second & 0xffffU) + (extent >> 16);
            if (kind != 3 || (address >> 16) != 3 || (address & 3U) ||
                !bytes || bytes > 64 || (bytes & 1U) || (auxiliary & 1U) || auxiliary > 0x20000 - bytes) return false;
            unsigned previous = 0;
            bool selected = false, padding = false;
            for (unsigned level = 0; level < bytes / 2; level++) {
                const unsigned voltage = gmuRailsHalf(port, auxiliary + level * 2);
                if (level && !voltage) padding = true;
                if (padding) { if (voltage) return false; continue; }
                if (voltage < previous || voltage > 512) return false;
                previous = voltage;
                rail->count++;
                if (!selected && voltage >= 0x180) {
                    rail->index = level;
                    rail->level = voltage;
                    selected = true;
                }
            }
            if (!selected) return false;
            rail->address = address;
            matches++;
        }
    }
    return matches == 1;
}

template <class Port>
static bool gmuRailsSet(Port &port, unsigned offset, uint32_t value)
{
    port.write32(offset, value);
    for (unsigned attempt = 0; attempt < 1000; attempt++) {
        if (port.read32(offset) == value) return true;
        port.delay(1);
    }
    return false;
}

template <class Port>
static int gmuRailsSequence(Port &port, FairladyGmuRailsReport *report)
{
    *report = {};
    auto &state = *report;
    state.tcs = 0xffffffffU;
    state.phase = 1;
    state.reset = port.reset();
    if (state.reset != 1) return state.result = 31;
    state.phase = 2;
    if (!gmuRailsLookup(port, 0x6c2e7863, &state.cx) || !gmuRailsLookup(port, 0x6c2e786d, &state.mx) ||
        state.cx.address == state.mx.address) return state.result = 32;
    state.phase = 3;
    const uint32_t id = port.read32(0), config = port.read32(0xc);
    const unsigned major = (id >> 16) & 255U, count = (config >> 12) & 63U, commands = config >> 27;
    state.sample = id;
    if (major < 2 || major > 4 || count < 3 || count > 16 || commands < 2 || commands > 16)
        return state.result = 33;
    const unsigned wait = major == 2 ? 0x10 : 0x20;
    const unsigned message = major == 2 ? 0x30 : 0x34, stride = major == 2 ? 20 : 24;
    unsigned base = 0, bit = 0;
    for (unsigned tcs = 0; tcs < 3; tcs++) {
        const unsigned candidate = 0xd00 + tcs * 0x2a0;
        if (port.read32(candidate + wait + 8) != 1 || port.read32(candidate + wait) ||
            port.read32(candidate + wait + 4) || port.read32(candidate + wait + 12) ||
            (port.read32(0xd04) & (1U << tcs))) continue;
        state.tcs = tcs;
        base = candidate;
        bit = 1U << tcs;
        break;
    }
    if (!bit) return state.result = 34;
    if (!port.pollingSafe()) return state.result = 41;
    const uint32_t savedIrq = port.read32(0xd00);
    if (savedIrq == 0xffffffffU || !gmuRailsSet(port, 0xd00, savedIrq & ~bit)) return state.result = 35;
    port.write32(0xd08, bit);
    if (port.read32(0xd04) & bit) return state.result = 36;
    if (!gmuRailsSet(port, 0xd00, savedIrq | bit)) {
        gmuRailsSet(port, 0xd00, savedIrq & ~bit);
        return state.result = 35;
    }
    port.write32(0xd08, bit);
    if (port.read32(0xd04) & bit) {
        gmuRailsSet(port, 0xd00, savedIrq & ~bit);
        return state.result = 36;
    }
    const FairladyGmuRail rails[] = {state.cx, state.mx};
    for (unsigned command = 0; command < 2; command++) {
        const unsigned at = base + message + command * stride;
        if (!gmuRailsSet(port, at, 0x10108) || !gmuRailsSet(port, at + 4, rails[command].address) ||
            !gmuRailsSet(port, at + 8, rails[command].index)) {
            gmuRailsSet(port, 0xd00, savedIrq & ~bit);
            return state.result = 35;
        }
    }
    if (!gmuRailsSet(port, base + wait, 3) || !gmuRailsSet(port, base + wait + 12, 3) ||
        !gmuRailsSet(port, base + wait + 4, 0) || !gmuRailsSet(port, base + wait + 4, 1U << 16))
    {
        gmuRailsSet(port, 0xd00, savedIrq & ~bit);
        return state.result = 35;
    }
    state.phase = 4;
    port.write32(base + wait + 4, (1U << 16) | (1U << 24));
    bool completed = false;
    for (unsigned attempt = 0; attempt < 100000; attempt++) {
        state.acknowledgements = 0;
        for (unsigned command = 0; command < 2; command++) {
            state.sample = port.read32(base + message + command * stride + 12);
            if (state.sample != 0xffffffffU && (state.sample & 0x10100U) == 0x10100U)
                state.acknowledgements |= 1U << command;
        }
        state.tcsStatus = port.read32(base + wait + 8);
        state.irqStatus = port.read32(0xd04);
        if (state.acknowledgements == 3 && state.tcsStatus == 1 && state.irqStatus != 0xffffffffU && (state.irqStatus & bit)) {
            completed = true;
            break;
        }
        port.delay(1);
    }
    state.reset = port.reset();
    if (!completed) {
        if (!gmuRailsSet(port, 0xd00, savedIrq & ~bit)) return state.result = 35;
        return state.result = 37;
    }
    if (!gmuRailsSet(port, base + wait + 4, 1U << 16) || !gmuRailsSet(port, base + wait + 4, 0) ||
        !gmuRailsSet(port, base + wait + 12, 0) || !gmuRailsSet(port, base + wait, 0))
    {
        gmuRailsSet(port, 0xd00, savedIrq & ~bit);
        return state.result = 38;
    }
    port.write32(0xd08, bit);
    if (port.read32(0xd04) & bit || !gmuRailsSet(port, 0xd00, savedIrq)) {
        gmuRailsSet(port, 0xd00, savedIrq & ~bit);
        return state.result = 38;
    }
    if (state.reset != 1) return state.result = 31;
    state.phase = 5;
    return 0;
}
