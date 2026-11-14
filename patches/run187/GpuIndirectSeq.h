#pragma once
#include "GpuSurfaceFill.h"
#include "GpuIndirectWire.h"

struct FairladyGpuIndirect {
    uint32_t words[FGPU_IB_WORDS];
    uint32_t pending;
};

static inline bool gpuIndirectStorage(const FairladyGpuBootMemory &memory, const FairladyGpuIndirect &indirect)
{
    if (!gpuBlitMemoryValid(memory) || !indirect.pending ||
        !gpuSubmitLedgerValid(memory, gpuSubmitCount)) return false;
    for (unsigned index = 0; index < 1024; index++) {
        if (memory.ring.host[index] != gpuBlitColor(gpuBlitRounds) ||
            memory.ring.host[1024 + index] != (index < FGPU_IB_WORDS ? indirect.words[index] : 0) ||
            memory.memptrs.host[index] != (index < gpuBlitRounds ? gpuBlitFence(index + 1) : 0)) return false;
    }
    return true;
}

static inline bool gpuOwnedIndirectCommand(const uint32_t *command, unsigned words, unsigned id,
    const FairladyGpuBootMemory &memory, const FairladyGpuIndirect &indirect)
{
    if (!command || words != 5 || id != 131 || !gpuIndirectStorage(memory, indirect)) return false;
    const uint64_t address = memory.ring.address + 4096;
    return !command[0] && command[1] == gpuType7(0x3f, 3) && command[2] == uint32_t(address) &&
        command[3] == uint32_t(address >> 32) && command[4] == FGPU_IB_WORDS;
}

template <class Port, class Surface>
static int gpuIndirectStep(Port &port, Surface &surface, FairladyGpuBootMemory &memory,
    FairladyGpuExecReport &state, FairladyGpuFill &fill, FairladyGpuIndirect &indirect,
    uint32_t oldColor, uint32_t oldStamp)
{
    if (state.result || state.quarantined || !state.vmVerified || !state.cpReady ||
        !state.zap.authenticated || fill.pending || indirect.pending || !fill.stamp ||
        !gpuBlitMemoryValid(memory) || !gpuBlitLedgerValid(port.gpuMemory, gpuBlitRounds) ||
        !surface.prepare(oldColor, oldStamp)) return gpuExecFail(port, state, 210);
    const uint64_t frequency = port.frequency();
    if (frequency < 1000 || frequency > 2000000000ULL || !port.gpuHealth())
        return gpuExecFail(port, state, 210);
    fgpuIbBuild(fill.color, memory.ring.address, memory.memptrs.address, fill.stamp, indirect.words);
    indirect.pending = fill.pending = 1;
    for (unsigned index = 0; index < FGPU_IB_WORDS; index++)
        port.gpuMemory.ring.host[1024 + index] = indirect.words[index];
    port.fence();
    state.phase = 34;
    const uint64_t address = port.gpuMemory.ring.address + 4096;
    const uint32_t command[] = {0, gpuType7(0x3f, 3), uint32_t(address), uint32_t(address >> 32), FGPU_IB_WORDS};
    if (!port.gpuCommand(command, 5, 131)) return gpuExecFail(port, state, 211);
    if (!port.gpuIdle()) return gpuExecFail(port, state, 212);
    const uint64_t started = port.ticks();
    for (unsigned attempt = 0; attempt < 10000; attempt++) {
        port.fence();
        if (memory.memptrs.host[0] == fill.stamp) {
            if (!surface.complete(fill.color, fill.stamp) || !gpuIndirectStorage(port.gpuMemory, indirect) ||
                !port.gpuHealth()) return gpuExecFail(port, state, 214);
            for (unsigned index = 0; index < FGPU_IB_WORDS; index++) port.gpuMemory.ring.host[1024 + index] = 0;
            port.fence();
            if (!gpuBlitLedgerValid(port.gpuMemory, gpuBlitRounds)) return gpuExecFail(port, state, 214);
            indirect.pending = fill.pending = 0;
            state.phase = 36;
            return 0;
        }
        if (!port.gpuHealth()) return gpuExecFail(port, state, 215);
        if (port.ticks() - started >= frequency / 5) break;
        port.delay();
    }
    return gpuExecFail(port, state, 213);
}
