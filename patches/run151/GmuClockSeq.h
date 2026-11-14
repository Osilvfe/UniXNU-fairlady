#pragma once
#include <stdint.h>
#include "GmuRailsSeq.h"

struct FairladyGmuClockReport {
    unsigned phase, lock, calibrated, reused, reset, parentMHz;
    uint32_t pllMode, gmuConfig, hubConfig, offset, sample;
    uint32_t globalMode, globalOp, globalUser, globalVote;
    unsigned voteMode;
    int result;
};

enum : uint32_t {
    gmuClockConfigMask = 0x10371f,
    gmuClockGmuConfig = 0x100201,
    gmuClockHubConfig = 0x100603,
};

static inline uint64_t gmuClockPllHz(uint32_t integer, uint32_t alpha)
{
    return (19200000ULL * (((uint64_t)(integer & 0xffffU) << 16) + (alpha & 0xffffU))) >> 16;
}

template <class Port>
static bool gmuClockRead(Port &port, bool global, unsigned offset, uint32_t *value,
                         FairladyGmuClockReport &state)
{
    state.offset = offset + (global ? 0x100000U : 0x3d90000U);
    state.sample = *value = global ? port.globalRead(offset) : port.read(offset);
    return *value != 0xffffffffU;
}

template <class Port>
static bool gmuClockUpdate(Port &port, bool global, unsigned offset, uint32_t mask,
                           uint32_t value, FairladyGmuClockReport &state)
{
    uint32_t before, after;
    if (!gmuClockRead(port, global, offset, &before, state)) return false;
    if (global) port.globalWrite(offset, (before & ~mask) | value);
    else port.write(offset, (before & ~mask) | value);
    return gmuClockRead(port, global, offset, &after, state) && (after & mask) == value;
}

template <class Port>
static bool gmuClockProgram(Port &port, unsigned offset, uint32_t value, uint32_t verifyMask,
                            FairladyGmuClockReport &state)
{
    port.write(offset, value);
    uint32_t actual;
    return gmuClockRead(port, false, offset, &actual, state) && (actual & verifyMask) == (value & verifyMask);
}

template <class Port>
static bool gmuClockWait(Port &port, unsigned offset, uint32_t mask, uint32_t expected,
                         FairladyGmuClockReport &state, bool global = false)
{
    for (unsigned attempt = 0; attempt < 1000; attempt++) {
        uint32_t value;
        if (!gmuClockRead(port, global, offset, &value, state)) return false;
        if ((value & mask) == expected) return true;
        port.delay(1);
    }
    return false;
}

template <class Port>
static bool gmuClockEnablePll(Port &port, FairladyGmuClockReport &state)
{
    if (!gmuClockUpdate(port, false, 0, 4, 4, state) ||
        !gmuClockUpdate(port, false, 4, 0xffffffffU, 1, state) ||
        !gmuClockWait(port, 0, 0x80000000U, 0x80000000U, state) ||
        !gmuClockUpdate(port, false, 0, 1, 1, state)) return false;
    port.delay(100);
    return true;
}

template <class Port>
static bool gmuClockRcg(Port &port, unsigned command, uint32_t target,
                        FairladyGmuClockReport &state)
{
    uint32_t before;
    if (!gmuClockRead(port, false, command, &before, state) || (before & 1U)) return false;
    const bool forced = before & 2U;
    if (!gmuClockUpdate(port, false, command, 2, 2, state) ||
        !gmuClockWait(port, command, 0x80000000U, 0, state)) return false;
    if (!gmuClockUpdate(port, false, command + 4, gmuClockConfigMask, target, state)) return false;
    uint32_t value;
    if (!gmuClockRead(port, false, command, &value, state)) return false;
    port.write(command, value | 1U);
    if (!gmuClockWait(port, command, 1, 0, state)) return false;
    if (!forced && !gmuClockUpdate(port, false, command, 2, 0, state)) return false;
    if (!gmuClockRead(port, false, command + 4, &value, state) ||
        (value & gmuClockConfigMask) != target) return false;
    return true;
}

template <class Port>
static int gmuClockSequence(Port &port, const FairladyGmuRailsReport &rails,
                             FairladyGmuClockReport *report)
{
    *report = {};
    auto &state = *report;
    state.phase = 1;
    state.reset = port.reset();
    if (state.reset != 1 || rails.phase != 5 || rails.result || rails.reset != 1 ||
        rails.acknowledgements != 3 || rails.cx.level < 0x180 || rails.mx.level < 0x180)
        return state.result = 51;
    state.phase = 2;
    uint32_t globalInteger, globalAlpha;
    if (!gmuClockRead(port, true, 0, &state.globalMode, state) ||
        !gmuClockRead(port, true, 4, &state.globalOp, state) ||
        !gmuClockRead(port, true, 0x10, &globalInteger, state) ||
        !gmuClockRead(port, true, 0x14, &globalAlpha, state) ||
        !gmuClockRead(port, true, 0x18, &state.globalUser, state)) return state.result = 52;
    const uint64_t globalHz = gmuClockPllHz(globalInteger, globalAlpha);
    state.parentMHz = unsigned((globalHz + 500000) / 1000000);
    state.voteMode = (state.globalUser >> 25) & 1U;
    if (((state.globalUser >> 10) & 15U) != 1 || !(state.globalUser & 2U)) {
        state.offset = 0x100018; state.sample = state.globalUser; return state.result = 53;
    }
    if (globalHz < 599999000 || globalHz > 600001000) {
        state.offset = 0x100010; state.sample = globalInteger; return state.result = 53;
    }
    if (state.voteMode) {
        if (!gmuClockUpdate(port, true, 0x52020, 1, 1, state) ||
            !gmuClockRead(port, true, 0x52020, &state.globalVote, state) ||
            !gmuClockWait(port, 0, 0x80000000U, 0x80000000U, state, true)) return state.result = 63;
        if (!gmuClockRead(port, true, 0, &state.globalMode, state)) return state.result = 52;
    } else {
        if (!(state.globalOp & 1U)) {
            state.offset = 0x100004; state.sample = state.globalOp; return state.result = 53;
        }
        if ((state.globalMode & 0x80000005U) != 0x80000005U) {
            state.offset = 0x100000; state.sample = state.globalMode; return state.result = 53;
        }
    }
    uint32_t mode, operation, integer, alpha, user, gmuCommand, hubCommand;
    if (!gmuClockRead(port, false, 0, &mode, state) ||
        !gmuClockRead(port, false, 4, &operation, state) ||
        !gmuClockRead(port, false, 0x10, &integer, state) ||
        !gmuClockRead(port, false, 0x14, &alpha, state) ||
        !gmuClockRead(port, false, 0x18, &user, state) ||
        !gmuClockRead(port, false, 0x9318, &gmuCommand, state) ||
        !gmuClockRead(port, false, 0x93f0, &hubCommand, state) ||
        !gmuClockRead(port, false, 0x931c, &state.gmuConfig, state) ||
        !gmuClockRead(port, false, 0x93f4, &state.hubConfig, state)) return state.result = 52;
    state.pllMode = mode;
    if ((mode & (1U << 20)) || (user & (1U << 25)) || operation > 1 ||
        (gmuCommand & 1U) || (hubCommand & 1U)) return state.result = 54;
    const bool live = operation == 1 && (mode & 1U);
    const uint64_t localHz = gmuClockPllHz(integer, alpha);
    if (live && ((mode & 0x80000105U) != 0x80000005U ||
        localHz < 949999000 || localHz > 950001000 || (user & 7U) != 7 ||
        ((user >> 10) & 15U) != 1)) return state.result = 54;
    if (!live && (operation || (mode & 1U))) return state.result = 54;
    const uint32_t gmuSource = state.gmuConfig & gmuClockConfigMask;
    const uint32_t hubSource = state.hubConfig & gmuClockConfigMask;
    if ((gmuSource != 0x100000 && gmuSource != 0x100001 && !(live && gmuSource == gmuClockGmuConfig)) ||
        (hubSource != 0x100000 && hubSource != 0x100001 && hubSource != gmuClockHubConfig))
        return state.result = 55;
    state.phase = 3;
    if (!gmuClockUpdate(port, true, 0x52000, 1U << 16, 1U << 16, state)) return state.result = 56;
    port.delay(10);
    uint32_t exportVote;
    if (!gmuClockRead(port, true, 0x52000, &exportVote, state) || !(exportVote & (1U << 16)))
        return state.result = 56;
    state.phase = 4;
    if (live) state.reused = 1;
    else {
        if (!gmuClockUpdate(port, false, 0, 4, 0, state)) return state.result = 57;
        if (!(integer & 0xffffU)) {
            const uint32_t offsets[] = {0x10, 0x14, 0x20, 0x24, 0x28, 0x18, 0x1c, 0x2c, 0x30};
            const uint32_t values[] = {0x44440031, 0x7aaa, 0x25c400e7, 0x0a8062e0, 0xf51dea20, 0x40f, 2, 0, 0};
            const uint32_t masks[] = {0x00ffffff, 0xffff, 0, 0, 0, 0x02003c07, 0, 0, 0};
            for (unsigned index = 0; index < sizeof(offsets) / sizeof(offsets[0]); index++)
                if (!gmuClockProgram(port, offsets[index], values[index], masks[index], state))
                    return state.result = 57;
        } else {
            if (!gmuClockUpdate(port, false, 0x10, 0xffffU, 0x31, state) ||
                !gmuClockProgram(port, 0x14, 0x7aaa, 0xffff, state) ||
                !gmuClockUpdate(port, false, 0x18, 0x3c07U, 0x407, state)) return state.result = 57;
        }
        uint32_t preparedMode;
        if (!gmuClockRead(port, false, 0, &preparedMode, state)) return state.result = 52;
        if (preparedMode & 0x100U) {
            uint32_t calibrationValue;
            if (!gmuClockRead(port, false, 0x10, &calibrationValue, state)) return state.result = 52;
            const unsigned calibration = (calibrationValue >> 16) & 255U;
            if (!calibration || calibration > 104) return state.result = 57;
            if (!gmuClockEnablePll(port, state) || !gmuClockWait(port, 0, 0x100, 0, state))
                return state.result = 58;
            if (!gmuClockUpdate(port, false, 0, 1, 0, state) ||
                !gmuClockUpdate(port, false, 4, 0xffffffffU, 0, state) ||
                !gmuClockUpdate(port, false, 0, 4, 0, state)) return state.result = 58;
            state.calibrated = 1;
        }
        if (!gmuClockEnablePll(port, state)) return state.result = 59;
    }
    if (!gmuClockRead(port, false, 0, &state.pllMode, state) ||
        (state.pllMode & 0x80000105U) != 0x80000005U) return state.result = 59;
    state.lock = 1;
    state.phase = 5;
    if (!gmuClockRcg(port, 0x9318, gmuClockGmuConfig, state)) return state.result = 60;
    state.phase = 6;
    if (!gmuClockRcg(port, 0x93f0, gmuClockHubConfig, state)) return state.result = 61;
    state.phase = 7;
    const unsigned branches[] = {0x90d4U, 0x90e8U};
    for (unsigned branch : branches) {
        uint32_t value;
        if (!gmuClockRead(port, false, branch, &value, state) || !(value & 1U) ||
            !gmuClockWait(port, branch, 0x80000000U, 0, state)) return state.result = 62;
    }
    if (!gmuClockRead(port, false, 0x931c, &state.gmuConfig, state) ||
        !gmuClockRead(port, false, 0x93f4, &state.hubConfig, state)) return state.result = 52;
    uint32_t parentUser, parentInteger, parentAlpha;
    if (!gmuClockRead(port, true, 0, &state.globalMode, state) || !(state.globalMode & 0x80000000U) ||
        !gmuClockRead(port, true, 0x18, &parentUser, state) || parentUser != state.globalUser ||
        !gmuClockRead(port, true, 0x10, &parentInteger, state) || parentInteger != globalInteger ||
        !gmuClockRead(port, true, 0x14, &parentAlpha, state) || parentAlpha != globalAlpha)
        return state.result = 64;
    if (state.voteMode && (!gmuClockRead(port, true, 0x52020, &state.globalVote, state) || !(state.globalVote & 1U)))
        return state.result = 64;
    state.reset = port.reset();
    if (state.reset != 1) return state.result = 51;
    state.phase = 8;
    return 0;
}
