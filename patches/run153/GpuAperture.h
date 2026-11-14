#pragma once
#include <stdint.h>

struct FairladyGpuApertureReport {
    unsigned phase, bank, calls, interrupted, busyRetries, available, configured;
    uint64_t status, reply, queryStatus, queryReply;
    int result;
};

template <class Port>
static bool gpuApertureCall(Port &port, uint64_t function, bool query,
    FairladyGpuApertureReport &state)
{
    uint64_t request = function, resume = 0;
    for (unsigned attempt = 0; attempt < 32; attempt++) {
        uint64_t registers[8] = {request, query ? 1U : 4U,
            query ? UINT64_C(0x02000c1b) : (UINT64_C(0xffff0000) | state.bank),
            query ? 0U : UINT64_C(0xffffffff), query ? 0U : UINT64_C(0xffffffff),
            query ? 0U : UINT64_C(0xffffffff), resume, 0};
        port.smc(registers);
        state.calls++;
        state.status = registers[0]; state.reply = registers[1];
        if (state.status == 1) {
            state.interrupted++; request = 1; resume = registers[6];
            continue;
        }
        if (int32_t(uint32_t(state.status)) == -12 && !state.busyRetries) {
            state.busyRetries++; request = function; resume = 0;
            port.apertureDelay();
            continue;
        }
        return state.status == 0;
    }
    return false;
}

template <class Port>
static bool gpuApertureConfigure(Port &port, unsigned bank, FairladyGpuApertureReport *report)
{
    if (!report) return false;
    *report = {};
    auto &state = *report;
    state.phase = 1; state.bank = bank;
    if (bank > 255) { state.result = 130; return false; }
    const bool queried = gpuApertureCall(port, UINT64_C(0x42000601), true, state);
    state.queryStatus = state.status; state.queryReply = state.reply;
    if (!queried) { state.result = 131; return false; }
    if (state.queryReply != 1) { state.result = 132; return false; }
    state.available = 1; state.phase = 2;
    if (!gpuApertureCall(port, UINT64_C(0x42000c1b), false, state)) {
        state.result = 133; return false;
    }
    state.configured = 1; state.phase = 3;
    return true;
}

bool FairladyGpuConfigureAperture(unsigned bank, FairladyGpuApertureReport *report);
