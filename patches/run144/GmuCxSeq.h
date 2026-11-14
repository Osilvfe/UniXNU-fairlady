#ifndef FAIRLADY_GMU_CX_SEQ_H
#define FAIRLADY_GMU_CX_SEQ_H

#include <stddef.h>
#include <stdint.h>

struct FairladyGmuCxReport {
    uint32_t phase, available, calls, interrupted, timerMoving, reset, gmuConfig, hubConfig;
    uint64_t queryStatus, queryReply, status, reply, frequency, firstTick, lastTick;
    uint32_t ahbControl, ahbVerified, ahbOffset, ahbValue;
    int result;
};

template <class Port>
static bool gmuCxScm(Port &port, uint64_t function, uint64_t argument,
    FairladyGmuCxReport &report, uint64_t *status, uint64_t *reply)
{
    uint64_t request = function, resume = 0;
    for (unsigned attempt = 0; attempt < 32; attempt++) {
        uint64_t registers[8] = {request, 1, argument, 0, 0, 0, resume, 0};
        port.smc(registers);
        report.calls++;
        *status = registers[0];
        *reply = registers[1];
        if (*status != 1) return *status == 0;
        report.interrupted++;
        request = 1;
        resume = registers[6];
    }
    return false;
}

template <class Port>
static bool gmuCxReadCounter(Port &port, uint64_t *counter)
{
    for (unsigned attempt = 0; attempt < 4; attempt++) {
        const uint32_t high = port.read32(0x47104);
        const uint32_t low = port.read32(0x47100);
        const uint32_t after = port.read32(0x47104);
        if (high == after) {
            *counter = (uint64_t(high) << 32) | low;
            return *counter != UINT64_MAX;
        }
    }
    return false;
}

static inline uint32_t gmuCxAhbControl(uint64_t hubFrequency, uint32_t nocMicroseconds)
{
    const uint64_t megahertz = hubFrequency / 1000000;
    if (!megahertz || megahertz > 1000 || !nocMicroseconds || nocMicroseconds > 1000000) return 0;
    uint64_t cycles = megahertz * nocMicroseconds;
    if (!(cycles & (cycles - 1))) cycles--;
    unsigned logarithm = 0;
    while (cycles >>= 1) logarithm++;
    if (!logarithm || logarithm > 31 || 1000 * megahertz > (UINT64_C(1) << logarithm)) return 0;
    return 0x1b00U | (logarithm - 1);
}

template <class Port>
static bool gmuCxEnableAhbTimeouts(Port &port, FairladyGmuCxReport &state)
{
    state.ahbControl = gmuCxAhbControl(150000000, 3410);
    if (!state.ahbControl) return false;
    for (unsigned offset = 0x67040; offset <= 0x67050; offset += 4) {
        state.ahbOffset = 0x3d37000 + offset;
        state.ahbValue = port.read32(offset);
        if (state.ahbValue == UINT32_MAX) return false;
        port.write32(offset, state.ahbControl);
        state.ahbValue = port.read32(offset);
        if ((state.ahbValue & 0x1b1fU) != state.ahbControl) return false;
        state.ahbVerified++;
    }
    return true;
}

template <class Port>
static int gmuCxPrerequisites(Port &port, FairladyGmuCxReport *report)
{
    *report = {};
    auto &state = *report;
    state.phase = 1;
    state.reset = port.read32(0x47000);
    if (state.reset != 1) return state.result = 21;
    if (!gmuCxScm(port, UINT64_C(0x42000601), UINT64_C(0x02002801), state,
        &state.queryStatus, &state.queryReply)) return state.result = 22;
    state.available = state.queryReply != 0;
    if (!state.available) return state.result = 23;
    state.phase = 2;
    if (!gmuCxScm(port, UINT64_C(0x42002801), 9, state, &state.status, &state.reply))
        return state.result = 24;
    state.reset = port.read32(0x47000);
    if (state.reset != 1) return state.result = 21;
    state.phase = 3;
    state.frequency = port.frequency();
    if (state.frequency < 1000000 || state.frequency > 1000000000) return state.result = 25;
    if (!gmuCxEnableAhbTimeouts(port, state)) return state.result = 28;
    uint64_t skew = 0;
    bool monotonic = true;
    bool interrupts = port.interrupts(false);
    for (unsigned sample = 0; sample < 16; sample++) {
        const uint64_t first = port.counter();
        const uint64_t second = port.counter();
        port.write32(0x67200, uint32_t(second));
        port.write32(0x67204, uint32_t(second >> 32));
        const uint64_t third = port.counter();
        if (second < first || third < second) { monotonic = false; break; }
        const uint64_t reads = second - first, writes = third - second;
        if (writes > reads) skew += writes - reads;
    }
    port.interrupts(interrupts);
    if (!monotonic) return state.result = 26;
    skew = (skew + 8) / 16;
    interrupts = port.interrupts(false);
    const uint64_t seed = port.counter() + skew;
    port.write32(0x67200, uint32_t(seed));
    port.write32(0x67204, uint32_t(seed >> 32));
    port.interrupts(interrupts);
    if (!gmuCxReadCounter(port, &state.firstTick)) return state.result = 27;
    port.delay(10);
    if (!gmuCxReadCounter(port, &state.lastTick) || state.lastTick <= state.firstTick)
        return state.result = 27;
    state.timerMoving = 1;
    state.reset = port.read32(0x47000);
    if (state.reset != 1) return state.result = 21;
    state.phase = 4;
    return 0;
}

#endif
