#pragma once
#include "GmuRailsSeq.h"
#include "GmuHfiTables.h"

struct FairladyGmuBusReport {
    uint32_t addresses[4], data[4], waitMask, ddrLevel;
    uint32_t phase, groups, tcs, acknowledgements, reset, sample, tcsStatus, irqStatus;
    int result;
};

template <class Port>
static int gmuBusTransfer(Port &port, const uint32_t *addresses, const uint32_t *data,
    unsigned count, uint32_t waitMask, FairladyGmuBusReport &state)
{
    if (!count || count > 3) return 153;
    const uint32_t id = port.read32(0), config = port.read32(0xc);
    const unsigned major = (id >> 16) & 255U, tcsCount = (config >> 12) & 63U, capacity = config >> 27;
    const uint32_t enabled = (1U << count) - 1;
    if (major < 2 || major > 4 || tcsCount < 3 || tcsCount > 16 || capacity < count || capacity > 16 ||
        !waitMask || (waitMask & ~enabled)) return 153;
    const unsigned wait = major == 2 ? 0x10 : 0x20;
    const unsigned message = major == 2 ? 0x30 : 0x34, stride = major == 2 ? 20 : 24;
    unsigned base = 0, bit = 0;
    const uint32_t irq = port.read32(0xd04);
    if (irq == UINT32_MAX || !port.pollingSafe()) return 154;
    for (unsigned tcs = 0; tcs < 3; tcs++) {
        const unsigned candidate = 0xd00 + tcs * 0x2a0;
        const uint32_t commands = port.read32(candidate + wait + 12);
        if (commands == UINT32_MAX || (commands >> capacity)) return 154;
        for (unsigned command = 0; command < capacity; command++) {
            if (!(commands & (1U << command))) continue;
            const uint32_t address = port.read32(candidate + message + command * stride + 4);
            for (unsigned requested = 0; requested < count; requested++)
                if (address == addresses[requested]) return 154;
        }
        if (bit || port.read32(candidate + wait + 8) != 1 || port.read32(candidate + wait) ||
            port.read32(candidate + wait + 4) || commands || (irq & (1U << tcs))) continue;
        state.tcs = tcs;
        base = candidate;
        bit = 1U << tcs;
    }
    if (!bit) return 154;
    const uint32_t savedIrq = port.read32(0xd00);
    if (savedIrq == UINT32_MAX || !gmuRailsSet(port, 0xd00, savedIrq & ~bit)) return 155;
    port.write32(0xd08, bit);
    if (port.read32(0xd04) & bit) return 156;
    if (!gmuRailsSet(port, 0xd00, savedIrq | bit)) {
        gmuRailsSet(port, 0xd00, savedIrq & ~bit);
        return 155;
    }
    port.write32(0xd08, bit);
    if (port.read32(0xd04) & bit) {
        gmuRailsSet(port, 0xd00, savedIrq & ~bit);
        return 156;
    }
    for (unsigned command = 0; command < count; command++) {
        const unsigned at = base + message + command * stride;
        if (!gmuRailsSet(port, at, 0x10108) || !gmuRailsSet(port, at + 4, addresses[command]) ||
            !gmuRailsSet(port, at + 8, data[command])) {
            gmuRailsSet(port, 0xd00, savedIrq & ~bit);
            return 155;
        }
    }
    if (!gmuRailsSet(port, base + wait, waitMask) || !gmuRailsSet(port, base + wait + 12, enabled) ||
        !gmuRailsSet(port, base + wait + 4, 0) || !gmuRailsSet(port, base + wait + 4, 1U << 16)) {
        gmuRailsSet(port, 0xd00, savedIrq & ~bit);
        return 155;
    }
    state.acknowledgements = 0;
    state.waitMask = waitMask;
    port.write32(base + wait + 4, (1U << 16) | (1U << 24));
    bool completed = false;
    for (unsigned attempt = 0; attempt < 100000; attempt++) {
        state.acknowledgements = 0;
        for (unsigned command = 0; command < count; command++) {
            state.sample = port.read32(base + message + command * stride + 12);
            if (state.sample != UINT32_MAX && (state.sample & 0x10100U) == 0x10100U)
                state.acknowledgements |= 1U << command;
        }
        state.tcsStatus = port.read32(base + wait + 8);
        state.irqStatus = port.read32(0xd04);
        if (state.acknowledgements == enabled && state.tcsStatus == 1 &&
            state.irqStatus != UINT32_MAX && (state.irqStatus & bit)) {
            completed = true;
            break;
        }
        port.delay(1);
    }
    state.reset = port.reset();
    if (!completed) {
        gmuRailsSet(port, 0xd00, savedIrq & ~bit);
        return 157;
    }
    if (!gmuRailsSet(port, base + wait + 4, 1U << 16) || !gmuRailsSet(port, base + wait + 4, 0) ||
        !gmuRailsSet(port, base + wait + 12, 0) || !gmuRailsSet(port, base + wait, 0)) {
        gmuRailsSet(port, 0xd00, savedIrq & ~bit);
        return 158;
    }
    port.write32(0xd08, bit);
    if ((port.read32(0xd04) & bit) || !gmuRailsSet(port, 0xd00, savedIrq)) {
        gmuRailsSet(port, 0xd00, savedIrq & ~bit);
        return 158;
    }
    if (state.reset != 1) return 151;
    state.groups++;
    return 0;
}

template <class Port>
static int gmuBusSequence(Port &port, FairladyGmuBusReport *report)
{
    *report = {};
    auto &state = *report;
    state.tcs = UINT32_MAX;
    state.phase = 1;
    state.reset = port.reset();
    if (state.reset != 1) return state.result = 151;
    FairladyGmuHfiTables tables;
    state.phase = 2;
    if (!gmuBuildHfiTables(port, &tables)) return state.result = 152;
    const uint32_t *bandwidth = tables.bandwidth;
    if (bandwidth[1] != 12 || bandwidth[2] != 1 || bandwidth[3] != 3 || bandwidth[4] != 1)
        return state.result = 152;
    state.ddrLevel = bandwidth[1] - 1;
    state.addresses[0] = bandwidth[6];
    state.data[0] = bandwidth[18];
    for (unsigned command = 0; command < 3; command++) {
        state.addresses[command + 1] = bandwidth[24 + command];
        state.data[command + 1] = bandwidth[32 + state.ddrLevel * 8 + command];
    }
    for (unsigned command = 0; command < 4; command++) {
        if (!state.addresses[command] || (state.addresses[command] & 3U) ||
            ((state.addresses[command] >> 16) & 7U) != 5 || !(state.data[command] & (1U << 29)))
            return state.result = 152;
        for (unsigned prior = 0; prior < command; prior++)
            if (state.addresses[prior] == state.addresses[command]) return state.result = 152;
    }
    state.phase = 3;
    int result = gmuBusTransfer(port, state.addresses, state.data, 1, 1, state);
    if (result) return state.result = result;
    state.phase = 4;
    result = gmuBusTransfer(port, state.addresses + 1, state.data + 1, 3, bandwidth[5], state);
    if (result) return state.result = result;
    state.phase = 5;
    return 0;
}
