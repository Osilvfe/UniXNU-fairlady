#pragma once
#include "GpuExecSeq.h"

enum : int {
    gpuSqeObserveHold = 112,
    gpuSqeObserveRefused = 113,
    gpuSqeObserveFault = 114,
    gpuSqeObserveClock = 115,
};

template <class Port>
static int gpuSqeObserve(Port &port, FairladyGpuBootMemory &memory, FairladyGpuExecReport &state)
{
    state.phase = 32;
    state.sqeOnly = 1;
    state.sqeWptr = UINT32_MAX;
    gpuCheckpoint(32);
    if (!port.apReady || port.apPending || port.apStarted || port.rawInFlight ||
        !port.gpuAccessReady() || !memory.frozen || !memory.translation.attached ||
        memory.translation.bank != 0 || !memory.ring.host || !memory.memptrs.host ||
        memory.ring.bytes != 8192 || memory.memptrs.bytes != 4096)
        return gpuExecFail(port, state, gpuSqeObserveRefused);
    const uint32_t rptr = port.read(0x806);
    state.sqeWptr = port.read(0x807);
    if (rptr || state.sqeWptr || port.accessDenied ||
        memory.memptrs.host[0] || memory.memptrs.host[1] || memory.memptrs.host[2])
        return gpuExecFail(port, state, gpuSqeObserveRefused);
    const uint64_t frequency = port.frequency();
    if (frequency < 1000 || frequency > 2000000000ULL)
        return gpuExecFail(port, state, gpuSqeObserveClock);
    gpuCheckpoint(32, 2, 0x3d02054, 1);
    port.apPending = true;
    port.apStarted = true;
    state.rawPending = state.quarantined = 1;
    port.gpu.write(0x815 * 4, 1);
    port.fence();
    state.sqeReturned = 1;
    gpuCheckpoint(32, 10, 0x3d02054, 1);
    const uint64_t start = port.ticks(), budget = frequency / 5;
    for (unsigned attempt = 0; attempt < 10000; attempt++) {
        if (!port.gpuHealth(false)) return gpuExecFail(port, state, gpuSqeObserveFault);
        state.sqePolls++;
        if (port.ticks() - start >= budget) {
            state.result = gpuSqeObserveHold;
            gpuCheckpoint(32, 11, 0x3d0201c, 0);
            return state.result;
        }
        port.delay();
    }
    return gpuExecFail(port, state, gpuSqeObserveClock);
}
