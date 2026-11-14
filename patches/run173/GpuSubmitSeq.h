#pragma once
#include "GpuExecSeq.h"

static constexpr uint32_t gpuSubmitCount = 256;

static inline uint32_t gpuSubmitValue(unsigned serial)
{
    return 0x47510000U | serial;
}

static inline bool gpuSubmitMemoryValid(const FairladyGpuBootMemory &memory)
{
    return memory.prepared && memory.frozen && memory.translation.attached &&
        memory.translation.total && memory.translation.tested == memory.translation.total &&
        memory.lpac.attached && memory.lpac.bank == 1 && memory.lpac.total &&
        memory.lpac.tested == memory.lpac.total && memory.lpac.executeTotal &&
        memory.lpac.executeTested == memory.lpac.executeTotal &&
        memory.fence.address && !(memory.fence.address & 4095U) &&
        memory.fence.address <= UINT64_MAX - 4096 && memory.fence.bytes == 4096 &&
        memory.fence.host && !(uintptr_t(memory.fence.host) & 3U);
}

static inline bool gpuSubmitLedgerValid(const FairladyGpuBootMemory &memory, unsigned completed)
{
    if (completed > gpuSubmitCount || memory.fence.host[0] != 0x47505538U) return false;
    for (unsigned index = 1; index < 1024; index++) {
        const uint32_t expected = index <= completed ? gpuSubmitValue(index) : 0;
        if (memory.fence.host[index] != expected) return false;
    }
    return true;
}

static inline bool gpuOwnedSubmitCommand(const uint32_t *command, unsigned words, unsigned id,
    const FairladyGpuBootMemory &memory, const FairladyGpuExecReport &state)
{
    if (!command || words != 5 || id != 131 || !gpuSubmitMemoryValid(memory) ||
        state.result || state.quarantined || state.phase != 31 || !state.cpReady ||
        !state.zap.authenticated || state.fence != 0x47505538U ||
        state.completed >= gpuSubmitCount || state.submitted != state.completed ||
        state.submitPending != 1 || state.submitVerified || state.submitObserved ||
        state.submitExpected != gpuSubmitValue(state.completed + 1)) return false;
    const uint64_t address = memory.fence.address + (state.completed + 1) * 4;
    return !command[0] && command[1] == gpuType7(0x3d, 3) &&
        command[2] == uint32_t(address) && command[3] == uint32_t(address >> 32) &&
        command[4] == state.submitExpected;
}

template <class Port>
static int gpuSubmitStep(Port &port, FairladyGpuBootMemory &memory, FairladyGpuExecReport &state)
{
    if (state.result || state.quarantined) return state.result ? state.result : 140;
    const bool ready = ((state.phase == 30 && !state.completed) ||
        (state.phase == 31 && state.completed && state.completed < gpuSubmitCount) ||
        (state.phase == 32 && state.completed == gpuSubmitCount)) &&
        state.cpReady && state.zap.authenticated && state.fence == 0x47505538U &&
        state.submitted == state.completed && state.completed <= gpuSubmitCount && !state.submitPending &&
        state.submitVerified == unsigned(state.completed == gpuSubmitCount) &&
        (state.completed ? state.submitExpected == gpuSubmitValue(state.completed) &&
            state.submitObserved == state.submitExpected : !state.submitExpected && !state.submitObserved) &&
        gpuSubmitMemoryValid(memory);
    state.phase = state.completed == gpuSubmitCount ? 32 : 31;
    if (!ready) return gpuExecFail(port, state, 140);
    const uint64_t frequency = port.frequency();
    if (frequency < 1000 || frequency > 2000000000ULL) return gpuExecFail(port, state, 140);
    if (!port.gpuHealth()) return gpuExecFail(port, state, 145);
    port.fence();
    if (!gpuSubmitLedgerValid(memory, state.completed))
        return gpuExecFail(port, state, state.completed ? 144 : 146);
    if (state.completed == gpuSubmitCount) return 0;
    const unsigned serial = state.completed + 1;
    const uint64_t address = memory.fence.address + serial * 4;
    state.submitExpected = gpuSubmitValue(serial);
    state.submitObserved = 0;
    state.submitPending = 1;
    gpuCheckpoint(31);
    const uint32_t command[] = {0, gpuType7(0x3d, 3), uint32_t(address),
        uint32_t(address >> 32), state.submitExpected};
    if (!port.gpuCommand(command, 5, 131)) return gpuExecFail(port, state, 141);
    state.submitted++;
    state.commands++;
    if (!port.gpuIdle()) return gpuExecFail(port, state, 142);
    const uint64_t start = port.ticks();
    bool completed = false;
    for (unsigned attempt = 0; attempt < 10000; attempt++) {
        port.fence();
        state.submitObserved = memory.fence.host[serial];
        if (state.submitObserved == state.submitExpected) { completed = true; break; }
        if (state.submitObserved) return gpuExecFail(port, state, 144);
        if (!port.gpuHealth()) return gpuExecFail(port, state, 145);
        if (port.ticks() - start >= frequency / 5) break;
        port.delay();
    }
    if (!completed) return gpuExecFail(port, state, 143);
    if (!port.gpuHealth()) return gpuExecFail(port, state, 145);
    port.fence();
    if (!gpuSubmitLedgerValid(memory, serial)) return gpuExecFail(port, state, 144);
    state.completed = serial;
    state.submitPending = 0;
    if (serial == gpuSubmitCount) {
        state.submitVerified = 1;
        state.phase = 32;
        gpuCheckpoint(32);
    }
    return 0;
}
