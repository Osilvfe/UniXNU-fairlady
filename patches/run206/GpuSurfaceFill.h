#pragma once
#include "GpuFillSeq.h"

template <class Port, class Surface>
static int gpuSurfaceFillStep(Port &port, Surface &surface, FairladyGpuBootMemory &memory,
    FairladyGpuExecReport &state, FairladyGpuFill &fill, uint32_t oldColor, uint32_t oldStamp)
{
    if (state.result || state.quarantined || !state.vmVerified || !state.cpReady ||
        !state.zap.authenticated || fill.pending || !fill.stamp ||
        !gpuBlitMemoryValid(memory) || !surface.prepare(oldColor, oldStamp))
        return gpuExecFail(port, state, 191);
    state.phase = 34;
    fill.pending = 1;
    for (unsigned part = 1; part <= 2; part++) {
        if (!port.gpuHealth()) return gpuExecFail(port, state, 192);
        fill.part = part;
        uint32_t command[gpuRawMaxWords] = {};
        const unsigned words = gpuFillChunk(memory, fill, command, gpuRawMaxWords);
        if (!words || !port.gpuCommand(command, words, 131)) return gpuExecFail(port, state, 193);
        if (!port.gpuIdle()) return gpuExecFail(port, state, 194);
    }
    const uint64_t frequency = port.frequency(), started = port.ticks();
    if (frequency < 1000 || frequency > 2000000000ULL) return gpuExecFail(port, state, 191);
    for (unsigned attempt = 0; attempt < 10000; attempt++) {
        port.fence();
        if (memory.memptrs.host[0] == fill.stamp) {
            if (!surface.complete(fill.color, fill.stamp) ||
                !gpuBlitLedgerValid(port.gpuMemory, gpuBlitRounds) || !port.gpuHealth())
                return gpuExecFail(port, state, 195);
            fill.pending = 0;
            state.phase = 36;
            return 0;
        }
        if (!port.gpuHealth()) return gpuExecFail(port, state, 192);
        if (port.ticks() - started >= frequency / 5) break;
        port.delay();
    }
    return gpuExecFail(port, state, 196);
}

