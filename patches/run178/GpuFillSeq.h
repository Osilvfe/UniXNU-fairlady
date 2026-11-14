#pragma once
#include "GpuBlitSeq.h"

struct FairladyGpuFill {
    uint32_t color, stamp, part, pending;
};

static inline unsigned gpuFillChunk(const FairladyGpuBootMemory &memory, const FairladyGpuFill &fill,
    uint32_t *command, unsigned capacity)
{
    if (!command || !fill.pending || !fill.stamp || (fill.part != 1 && fill.part != 2)) return 0;
    uint32_t stream[64] = {};
    if (gpuBuildBlitCommand(memory, 1, stream, 64) != 46) return 0;
    stream[21] = fill.color;
    stream[43] = fill.stamp;
    const unsigned words = fill.part == 1 ? 30 : 17;
    const unsigned start = fill.part == 1 ? 1 : 30;
    if (capacity < words) return 0;
    command[0] = 0;
    for (unsigned index = 1; index < words; index++) command[index] = stream[start + index - 1];
    return words;
}

static inline bool gpuOwnedFillCommand(const uint32_t *command, unsigned words, unsigned id,
    const FairladyGpuBootMemory &memory, const FairladyGpuFill &fill)
{
    if (!command || id != 131 || words > gpuRawMaxWords || !fill.pending) return false;
    uint32_t expected[gpuRawMaxWords] = {};
    if (gpuFillChunk(memory, fill, expected, gpuRawMaxWords) != words) return false;
    for (unsigned index = 0; index < words; index++) if (command[index] != expected[index]) return false;
    return true;
}

static inline bool gpuFillLedger(const FairladyGpuBootMemory &memory, uint32_t color, uint32_t stamp)
{
    if (!gpuBlitMemoryValid(memory)) return false;
    for (unsigned index = 0; index < 2048; index++)
        if (memory.ring.host[index] != (index < 1024 ? color : 0)) return false;
    for (unsigned index = 0; index < 1024; index++)
        if (memory.memptrs.host[index] != (index ? 0 : stamp) || memory.ring.host[3072 + index]) return false;
    return true;
}

template <class Port>
static int gpuFillStep(Port &port, FairladyGpuBootMemory &memory, FairladyGpuExecReport &state,
    FairladyGpuFill &fill, uint32_t oldColor, uint32_t oldStamp)
{
    if (state.result || state.quarantined || !state.vmVerified || !state.cpReady ||
        !state.zap.authenticated || fill.pending || !fill.stamp ||
        !gpuFillLedger(memory, oldColor, oldStamp)) return gpuExecFail(port, state, 160);
    state.phase = 34;
    fill.pending = 1;
    for (unsigned part = 1; part <= 2; part++) {
        if (!port.gpuHealth()) return gpuExecFail(port, state, 165);
        fill.part = part;
        uint32_t command[gpuRawMaxWords] = {};
        const unsigned words = gpuFillChunk(memory, fill, command, gpuRawMaxWords);
        if (!words || !port.gpuCommand(command, words, 131)) return gpuExecFail(port, state, 161);
        if (!port.gpuIdle()) return gpuExecFail(port, state, 162);
    }
    const uint64_t frequency = port.frequency(), start = port.ticks();
    if (frequency < 1000 || frequency > 2000000000ULL) return gpuExecFail(port, state, 160);
    bool completed = false;
    for (unsigned attempt = 0; attempt < 10000; attempt++) {
        port.fence();
        if (memory.memptrs.host[0] == fill.stamp && gpuFillLedger(memory, fill.color, fill.stamp)) {
            completed = true; break;
        }
        if (!port.gpuHealth()) return gpuExecFail(port, state, 165);
        if (port.ticks() - start >= frequency / 5) break;
        port.delay();
    }
    if (!completed) return gpuExecFail(port, state, 163);
    if (!gpuBlitLedgerValid(port.gpuMemory, gpuBlitRounds)) return gpuExecFail(port, state, 164);
    if (!port.gpuHealth()) return gpuExecFail(port, state, 165);
    fill.pending = 0;
    state.phase = 36;
    return 0;
}
