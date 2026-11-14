#pragma once
#include "GmuMemoryTestSeq.h"
#include "GpuCheckpoint.h"
#include "GpuAperture.h"
#include "GpuFaultProbe.h"
#include "GpuAsyncFault.h"

struct FairladyGpuBuffer {
    uint64_t address;
    uint32_t bytes;
    volatile uint32_t *host;
};

struct FairladyGpuBootMemory {
    FairladyGpuBuffer sqe, aqe, pwrup, fence;
    FairladyGpuBuffer ring, memptrs;
    FairladyGmuTranslationReport translation;
    uint32_t prepared, frozen;
    FairladyGmuTranslationReport lpac;
};

struct FairladyGpuZapReport {
    uint32_t phase, metadataBytes, imageBytes, calls, interrupted, authenticated;
    uint64_t status, reply;
    int result;
};

struct FairladyGpuExecReport {
    FairladyGpuZapReport zap;
    FairladyGpuApertureReport aperture;
    uint32_t phase, commands, cpReady, fence, rbbm, cpStatus, oob, gx, bank, tested, total;
    uint32_t mmuPhase, powerReason, ahbFence, lease, gxDiagnosticValid, rawPending;
    int mmuResult;
    uint64_t rawPar;
    uint32_t address, value, smmuFsr, gmuReset, quarantined;
    uint32_t sqeOnly, sqeReturned, sqePolls, sqeWptr, sqeBefore, sqeAfter;
    uint64_t smmuFar;
    int result;
    FairladyGpuFaultRecord fault;
    FairladyGpuAsyncFault asyncFault;
    uint32_t lpacBank, lpacPhase, lpacTested, lpacTotal;
    int lpacResult;
    uint32_t submitted, completed, submitExpected, submitObserved, submitPending, submitVerified;
    uint32_t blitRound, blitExpected, blitObserved, blitFence, blitPending, blitVerified;
    uint32_t blitPart;
    uint32_t vmStage, vmRound, vmVerified, vmPending;
    uint64_t vmPhysical[2];
    int vmResult;
};

static constexpr unsigned gpuRawMaxWords = 32;

static constexpr unsigned gpuGfxPowerClockStatus = 0x1f7e8;

static inline bool gpuGxPowered(uint32_t status)
{
    return status != UINT32_MAX && !(status & 3U);
}

static inline bool gpuGxCollapsed(uint32_t status)
{
    return status != UINT32_MAX && (status & 1U);
}

static inline uint32_t gpuType7(unsigned opcode, unsigned count)
{
    const uint32_t opcodeParity = (__builtin_popcount(opcode) & 1U) ^ 1U;
    const uint32_t countParity = (__builtin_popcount(count) & 1U) ^ 1U;
    return 0x70000000U | (opcode << 16) | (opcodeParity << 23) | count | (countParity << 15);
}

static inline bool gpuOwnedCommand(const uint32_t *command, unsigned words, unsigned id,
    const FairladyGpuBootMemory &memory)
{
    if (!command || !memory.frozen || !memory.translation.attached) return false;
    if (id == 30) return words == 4 && command[1] == 1 && command[2] == 1 && command[3] == 0xffff0001U;
    if (id != 131) return false;
    if (words == 3) return command[1] == gpuType7(0x66, 1) && !command[2];
    if (words == 5) return command[1] == gpuType7(0x3d, 3) &&
        command[2] == uint32_t(memory.fence.address) && command[3] == uint32_t(memory.fence.address >> 32) &&
        command[4] == 0x47505538U;
    if (words != 11) return false;
    const uint32_t expected[] = {0, gpuType7(0x17, 1), 1U << 27, gpuType7(0x48, 7),
        0x14b, 3, 0x20000000, 2, uint32_t(memory.pwrup.address), uint32_t(memory.pwrup.address >> 32), 1U << 31};
    for (unsigned index = 1; index < 11; index++) if (command[index] != expected[index]) return false;
    return true;
}

template <class Port>
static int gpuExecFail(Port &port, FairladyGpuExecReport &state, int result)
{
    state.result = result;
    port.captureGpu(state);
    state.quarantined = 1;
    return result;
}

template <class Port>
static int gpuExecSequence(Port &port, FairladyGpuBootMemory &memory, FairladyGpuExecReport *report,
    int (*observe)(Port &, FairladyGpuBootMemory &, FairladyGpuExecReport &) = nullptr)
{
    if (!report) return 100;
    *report = {};
    auto &state = *report;
    state.phase = 20;
    gpuCheckpoint(20);
    if (port.frequency() < 1000 || port.frequency() > 2000000000ULL) return gpuExecFail(port, state, 100);
    if (!port.prepareGpu(memory)) return gpuExecFail(port, state, 100);
    state.phase = 21;
    gpuCheckpoint(21);
    if (!port.activateGpu(memory)) return gpuExecFail(port, state, 101);
    state.bank = memory.translation.bank;
    state.tested = memory.translation.tested; state.total = memory.translation.total;
    if (!port.prepareGpuAperture(memory, state.aperture)) return gpuExecFail(port, state, 102);
    state.phase = 22;
    gpuCheckpoint(22);
    const uint32_t vote[] = {0, 1, 1, 0xffff0001U};
    if (!port.gpuCommand(vote, 4, 30)) return gpuExecFail(port, state, 103);
    state.commands++;
    state.phase = 23;
    gpuCheckpoint(23);
    port.write(0x1f994, 1U << 30);
    const uint64_t start = port.ticks(), budget = port.frequency() / 10;
    bool granted = false;
    for (unsigned attempt = 0; attempt < 10000; attempt++) {
        if (!port.gpuHealth()) { state.powerReason = 1; return gpuExecFail(port, state, 104); }
        state.oob = port.read(0x1f992);
        if (state.oob != UINT32_MAX && (state.oob & (1U << 31))) { granted = true; break; }
        if (port.ticks() - start >= budget) break;
        port.delay();
    }
    port.write(0x1f991, 1U << 31);
    if (!granted) { state.powerReason = 2; return gpuExecFail(port, state, 104); }
    const uint64_t powerStart = port.ticks();
    bool powered = false;
    for (unsigned attempt = 0; attempt < 10000; attempt++) {
        if (!port.gpuHealth()) { state.powerReason = 1; return gpuExecFail(port, state, 104); }
        state.gx = port.gxPower();
        if (state.gx == UINT32_MAX) { state.powerReason = 4; return gpuExecFail(port, state, 104); }
        if (gpuGxPowered(state.gx)) { powered = true; break; }
        if (port.ticks() - powerStart >= budget) break;
        port.delay();
    }
    if (!powered) { state.powerReason = 3; return gpuExecFail(port, state, 104); }
    if (!port.allowGpuAccess(state)) { state.powerReason = 5; return gpuExecFail(port, state, 104); }
    state.phase = 24;
    gpuCheckpoint(24);
    if (!port.configureGpu(state)) return gpuExecFail(port, state, 105);
    state.phase = 25;
    gpuCheckpoint(25);
    if (!memory.aqe.address || (memory.aqe.address & 4095U) || memory.aqe.bytes < 4096)
        return gpuExecFail(port, state, 106);
    port.write(0x816, uint32_t(memory.sqe.address));
    port.write(0x817, uint32_t(memory.sqe.address >> 32));
    port.write(0x818, uint32_t(memory.aqe.address));
    port.write(0x819, uint32_t(memory.aqe.address >> 32));
    state.address = 0x3d02058; state.value = port.read(0x816);
    if (state.value != uint32_t(memory.sqe.address) ||
        port.read(0x817) != uint32_t(memory.sqe.address >> 32)) return gpuExecFail(port, state, 106);
    state.address = 0x3d02060; state.value = port.read(0x818);
    if (state.value != uint32_t(memory.aqe.address) ||
        port.read(0x819) != uint32_t(memory.aqe.address >> 32)) return gpuExecFail(port, state, 106);
    if (!port.startGpuQueue(memory, state)) return gpuExecFail(port, state, 106);
    if (observe) return observe(port, memory, state);
    state.phase = 26;
    gpuCheckpoint(26);
    const uint32_t initialize[] = {0, gpuType7(0x17, 1), 1U << 27, gpuType7(0x48, 7),
        0x14b, 3, 0x20000000, 2, uint32_t(memory.pwrup.address), uint32_t(memory.pwrup.address >> 32), 1U << 31};
    if (!port.gpuCommand(initialize, 11, 131) || !port.gpuIdle()) return gpuExecFail(port, state, 107);
    state.commands++; state.cpReady = 1;
    state.phase = 27;
    gpuCheckpoint(27);
    if (!port.authenticateZap(state.zap)) return gpuExecFail(port, state, 108);
    if (!state.zap.authenticated) return gpuExecFail(port, state, 108);
    state.phase = 28;
    gpuCheckpoint(28);
    const uint32_t unsecure[] = {0, gpuType7(0x66, 1), 0};
    if (!port.gpuCommand(unsecure, 3, 131) || !port.gpuIdle()) return gpuExecFail(port, state, 109);
    state.commands++;
    if (!port.finishGpuSecurity()) return gpuExecFail(port, state, 109);
    state.phase = 29;
    gpuCheckpoint(29);
    if (!memory.fence.host || memory.fence.bytes < 4096 || memory.fence.host[0]) return gpuExecFail(port, state, 110);
    const uint32_t fence[] = {0, gpuType7(0x3d, 3), uint32_t(memory.fence.address),
        uint32_t(memory.fence.address >> 32), 0x47505538U};
    if (!port.gpuCommand(fence, 5, 131) || !port.gpuIdle()) return gpuExecFail(port, state, 110);
    state.commands++;
    const uint64_t fenceStart = port.ticks();
    bool completed = false;
    for (unsigned attempt = 0; attempt < 10000; attempt++) {
        port.fence();
        state.fence = memory.fence.host[0];
        if (state.fence == 0x47505538U) { completed = true; break; }
        if (!port.gpuHealth() || port.ticks() - fenceStart >= port.frequency() / 5) break;
        port.delay();
    }
    if (!completed) return gpuExecFail(port, state, 110);
    state.cpStatus = port.read(0x8b5); state.rbbm = port.read(0x12);
    if (!port.gpuHealth() || state.cpStatus == UINT32_MAX || (state.cpStatus & 0x7f007fU))
        return gpuExecFail(port, state, 111);
    state.phase = 30;
    gpuCheckpoint(30);
    return 0;
}
