#ifndef FAIRLADY_QCOM_ECATS_H
#define FAIRLADY_QCOM_ECATS_H

#include <stddef.h>
#include <stdint.h>

struct FairladyEcatsState {
    uint32_t phase, slot, status, routeChanged, tbuChanged, routeRestored, tbuRestored;
    uint32_t originalSmr, originalRoute;
    uint64_t originalControl, originalAddress, originalUser, lastPar;
};

template <class Port>
static int qcomEcatsBegin(Port &port, uint32_t id0, unsigned bank, FairladyEcatsState *state)
{
    *state = {};
    state->slot = 0xffffffffu;
    state->phase = 1;
    state->routeRestored = state->tbuRestored = 1;
    if (!(id0 & (1u << 27)) || (id0 & (1u << 8))) return 12;
    const unsigned slots = id0 & 255u;
    unsigned freeSlot = 0xffffffffu;
    unsigned exactSlot = 0xffffffffu;
    for (unsigned slot = 0; slot < slots; slot++) {
        const uint32_t match = port.read32(0x800 + slot * 4);
        if (!(match & (1u << 31))) {
            if (freeSlot == 0xffffffffu) freeSlot = slot;
            continue;
        }
        const uint32_t mask = (match >> 16) & 0x7fffu;
        if (((match ^ 5u) & 0x7fffu & ~mask) != 0) continue;
        if (mask || (match & 0xffffu) != 5u || exactSlot != 0xffffffffu) return 13;
        exactSlot = slot;
    }
    state->slot = exactSlot != 0xffffffffu ? exactSlot : freeSlot;
    if (state->slot == 0xffffffffu) return 13;
    state->originalSmr = port.read32(0x800 + state->slot * 4);
    state->originalRoute = port.read32(0xc00 + state->slot * 4);
    state->originalControl = port.tbuRead64(0);
    state->originalAddress = port.tbuRead64(8);
    state->originalUser = port.tbuRead64(0x30);
    state->status = port.tbuRead32(0x20);
    if ((state->originalControl & (UINT64_C(1) << 16)) ||
        (state->status & 3u) || port.tbuRead64(0x18) != 0) return 14;
    state->phase = 2;
    state->tbuChanged = 1;
    state->tbuRestored = 0;
    port.tbuWrite32(0, uint32_t(state->originalControl) | (1u << 16));
    bool halted = false;
    for (unsigned poll = 0; poll < 1000; poll++) {
        state->status = port.tbuRead32(0x20);
        if (state->status & 2u) { halted = true; break; }
        port.delay();
    }
    if (!halted) return 15;
    state->phase = 3;
    state->routeChanged = 1;
    state->routeRestored = 0;
    const size_t route = 0xc00 + state->slot * 4;
    const size_t match = 0x800 + state->slot * 4;
    port.write32(route, 2u << 16);
    if (port.read32(route) != (2u << 16)) return 16;
    port.write32(match, 0x80000005u);
    if (port.read32(match) != 0x80000005u) return 16;
    port.write32(route, bank);
    if (port.read32(route) != bank) return 16;
    return 0;
}

template <class Port>
static int qcomEcatsTranslate(Port &port, uint64_t address, FairladyEcatsState *state)
{
    state->phase = 4;
    const uint64_t control = (port.tbuRead64(0) & ~UINT64_C(0x3ff)) | 5u;
    port.tbuWrite64(0, control);
    port.tbuWrite64(8, address);
    port.tbuWrite64(0x30, UINT64_C(0xff) << 36);
    port.tbuWrite64(0x18, 0xfdu);
    bool completed = false;
    for (unsigned poll = 0; poll < 1000; poll++) {
        state->status = port.tbuRead32(0x20);
        state->lastPar = port.tbuRead64(0x28);
        if (!(state->status & 1u) || (state->lastPar & 1u)) { completed = true; break; }
        port.delay();
    }
    state->lastPar = port.tbuRead64(0x28);
    port.tbuWrite64(0x18, 0);
    port.tbuWrite64(8, 0);
    port.tbuWrite32(0, uint32_t(port.tbuRead32(0)) & ~0x3ffu);
    if (!completed) return 8;
    return (state->lastPar & 1u) ? 9 : 0;
}

template <class Port>
static bool qcomEcatsFinish(Port &port, FairladyEcatsState *state)
{
    const uint32_t failedPhase = state->phase;
    state->phase = 5;
    if (state->routeChanged) {
        const size_t route = 0xc00 + state->slot * 4;
        const size_t match = 0x800 + state->slot * 4;
        port.write32(route, 2u << 16);
        if (port.read32(route) == (2u << 16)) {
            port.write32(match, state->originalSmr);
            if (port.read32(match) == state->originalSmr) {
                port.write32(route, state->originalRoute);
                state->routeRestored = port.read32(route) == state->originalRoute;
            }
        }
    }
    if (state->tbuChanged) {
        port.tbuWrite64(0x18, 0);
        port.tbuWrite64(8, state->originalAddress);
        port.tbuWrite64(0x30, state->originalUser);
        port.tbuWrite64(0, state->originalControl);
        bool resumed = false;
        for (unsigned poll = 0; poll < 1000; poll++) {
            const uint32_t status = port.tbuRead32(0x20);
            if (!(status & 3u)) { resumed = true; break; }
            port.delay();
        }
        state->tbuRestored = resumed && port.tbuRead64(0) == state->originalControl &&
            port.tbuRead64(8) == state->originalAddress && port.tbuRead64(0x30) == state->originalUser &&
            port.tbuRead64(0x18) == 0;
    }
    const bool restored = state->routeRestored && state->tbuRestored;
    state->phase = restored ? 6u : failedPhase;
    return restored;
}

#endif
