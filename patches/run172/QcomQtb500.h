#ifndef FAIRLADY_QCOM_QTB500_H
#define FAIRLADY_QCOM_QTB500_H

#include <stddef.h>
#include <stdint.h>
#include "GpuStreamRoute.h"

struct FairladyQtb500State {
    uint32_t stream, phase, slot, routeChanged, tbuChanged, routeRestored, tbuRestored;
    uint32_t originalSmr, originalRoute, bank;
    uint64_t originalFence, originalInput[3], fenceRequest, fenceAck, trigger, status, lastPar;
};

static inline uint64_t qcomQtb500Physical(uint64_t output)
{
    return (output & UINT64_C(0xfffffffffffff000)) >> 12;
}

template <class Port>
static int qcomQtb500Begin(Port &port, uint32_t id0, unsigned bank, FairladyQtb500State *state, unsigned stream = 5)
{
    *state = {};
    state->slot = 0xffffffffu;
    state->phase = 1;
    state->bank = bank;
    state->stream = stream;
    if (stream > 0x7fffU) return 12;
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
        if (((match ^ stream) & 0x7fffu & ~mask) != 0) continue;
        if (mask || (match & 0xffffu) != stream || exactSlot != 0xffffffffu) return 13;
        exactSlot = slot;
    }
    state->slot = exactSlot != 0xffffffffu ? exactSlot : freeSlot;
    if (state->slot == 0xffffffffu) return 13;
    state->originalSmr = port.read32(0x800 + state->slot * 4);
    state->originalRoute = port.read32(0xc00 + state->slot * 4);
    state->originalFence = state->fenceRequest = port.tbuRead64(0x410);
    state->fenceAck = port.tbuRead64(0x418);
    state->trigger = port.tbuRead64(0x448);
    state->status = port.tbuRead64(0x450);
    if ((state->fenceRequest & 1u) || (state->fenceAck & 1u) || state->trigger) return 14;
    for (unsigned index = 0; index < 3; index++)
        state->originalInput[index] = port.tbuRead64(0x430 + index * 8);
    state->phase = 2;
    state->tbuChanged = 1;
    state->tbuRestored = 0;
    state->fenceRequest = state->originalFence | 1u;
    port.tbuWrite64(0x410, state->fenceRequest);
    bool halted = false;
    for (unsigned poll = 0; poll < 1000; poll++) {
        state->fenceAck = port.tbuRead64(0x418);
        if (state->fenceAck & 1u) { halted = true; break; }
        port.delay();
    }
    if (!halted) return 15;
    state->phase = 3;
    state->routeChanged = 1;
    state->routeRestored = 0;
    const size_t route = 0xc00 + state->slot * 4;
    const size_t match = 0x800 + state->slot * 4;
    port.write32(route, gpuSmmuBlockedRoute);
    if (port.read32(route) != gpuSmmuBlockedRoute) return 16;
    port.write32(match, (0x80000000U | state->stream));
    if (port.read32(match) != (0x80000000U | state->stream)) return 16;
    port.write32(route, gpuSmmuRoute(bank));
    if (port.read32(route) != gpuSmmuRoute(bank)) return 16;
    return 0;
}

template <class Port>
static int qcomQtb500Translate(Port &port, uint64_t address, FairladyQtb500State *state, bool instruction = false, bool privileged = true)
{
    state->phase = 4;
    port.tbuWrite64(0x430, state->stream);
    port.tbuWrite64(0x438, 0x408u | (privileged ? 0x2000u : 0u) | (instruction ? 0x1000u : 0u));
    port.tbuWrite64(0x440, address);
    state->trigger = 1;
    port.tbuWrite64(0x448, state->trigger);
    bool completed = false;
    for (unsigned poll = 0; poll < 1000; poll++) {
        state->status = port.tbuRead64(0x450);
        state->lastPar = port.tbuRead64(0x458);
        if ((state->status & 1u) || (state->lastPar & 1u)) { completed = true; break; }
        port.delay();
    }
    state->lastPar = port.tbuRead64(0x458);
    port.tbuWrite64(0x448, 0);
    if (!completed) return 8;
    return (state->lastPar & 1u) ? 9 : 0;
}

template <class Port>
static bool qcomQtb500Finish(Port &port, FairladyQtb500State *state, bool retainRoute = false)
{
    const uint32_t failedPhase = state->phase;
    state->phase = 5;
    if (state->tbuChanged) port.tbuWrite64(0x448, 0);
    if (state->routeChanged && !retainRoute) {
        const size_t route = 0xc00 + state->slot * 4;
        const size_t match = 0x800 + state->slot * 4;
        port.write32(route, gpuSmmuBlockedRoute);
        if (port.read32(route) == gpuSmmuBlockedRoute) {
            port.write32(match, state->originalSmr);
            if (port.read32(match) == state->originalSmr) {
                port.write32(route, state->originalRoute);
                state->routeRestored = port.read32(route) == state->originalRoute;
            }
        }
    }
    if (state->tbuChanged) {
        for (unsigned index = 0; index < 3; index++)
            port.tbuWrite64(0x430 + index * 8, state->originalInput[index]);
        port.tbuWrite64(0x410, state->originalFence);
        bool resumed = false;
        for (unsigned poll = 0; poll < 1000; poll++) {
            if (!(port.tbuRead64(0x418) & 1u)) { resumed = true; break; }
            port.delay();
        }
        state->tbuRestored = resumed && port.tbuRead64(0x410) == state->originalFence &&
            port.tbuRead64(0x448) == 0;
        for (unsigned index = 0; index < 3; index++)
            if (port.tbuRead64(0x430 + index * 8) != state->originalInput[index]) state->tbuRestored = 0;
    }
    const bool routed = retainRoute ? state->routeChanged &&
        port.read32(0x800 + state->slot * 4) == (0x80000000U | state->stream) &&
        port.read32(0xc00 + state->slot * 4) == gpuSmmuRoute(state->bank) :
        state->routeRestored != 0;
    const bool restored = routed && state->tbuRestored;
    state->phase = restored ? 6u : failedPhase;
    return restored;
}

#endif
