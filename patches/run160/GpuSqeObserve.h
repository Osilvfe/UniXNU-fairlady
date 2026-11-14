#pragma once
#include "GpuExecSeq.h"

enum : int {
    gpuSqeObserveHold = 112,
    gpuSqeObserveRefused = 113,
    gpuSqeObserveFault = 114,
    gpuSqeObserveClock = 115,
    gpuSqeObserveControl = 116,
    gpuSqeObserveUnlatched = 117,
};

template <class Port>
static int gpuSqeObserve(Port &port, FairladyGpuBootMemory &memory, FairladyGpuExecReport &state)
{
    state.phase = 36;
    state.sqeOnly = 1;
    state.sqeWptr = UINT32_MAX;
    state.sqeBefore = state.sqeAfter = UINT32_MAX;
    gpuCheckpoint(36);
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
    gpuCheckpoint(36, 12, 0x3d02054, 0);
    state.sqeBefore = port.read(0x815);
    if (state.sqeBefore == UINT32_MAX || port.accessDenied)
        return gpuExecFail(port, state, gpuSqeObserveControl);
    gpuCheckpoint(36, 2, 0x3d02054, 2);
    port.apPending = true;
    port.apStarted = true;
    state.rawPending = state.quarantined = 1;
    port.gpu.write(0x815 * 4, 2);
    port.fence();
    state.sqeReturned = 1;
    gpuCheckpoint(36, 10, 0x3d02054, 2);
    if (!port.gpuAccessReady()) return gpuExecFail(port, state, gpuSqeObserveControl);
    gpuCheckpoint(36, 13, 0x3d02054, 2);
    state.sqeAfter = port.gpu.read(0x815 * 4);
    if (state.sqeAfter == UINT32_MAX || (state.sqeAfter && (state.sqeAfter & 3U) != 2U))
        return gpuExecFail(port, state, gpuSqeObserveControl);
    const uint64_t start = port.ticks(), budget = frequency;
    for (unsigned attempt = 0; attempt < 10000; attempt++) {
        if (!port.gpuHealth(false)) return gpuExecFail(port, state, gpuSqeObserveFault);
        state.sqePolls++;
        if (port.ticks() - start >= budget) {
            if (!port.snapshotGpu(state)) return gpuExecFail(port, state, gpuSqeObserveFault);
            state.result = state.sqeAfter ? gpuSqeObserveHold : gpuSqeObserveUnlatched;
            gpuCheckpoint(36, 11, 0x3d02054, state.sqeAfter);
            return state.result;
        }
        port.delay();
    }
    return gpuExecFail(port, state, gpuSqeObserveClock);
}
