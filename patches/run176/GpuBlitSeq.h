#pragma once
#include "GpuSubmitSeq.h"

static constexpr unsigned gpuBlitRounds = 4;
static constexpr uint32_t gpuBlitCcu = 0xced00ff0U;

static inline uint32_t gpuType4(unsigned address, unsigned words)
{
    return 0x40000000U | (address << 8) | (((__builtin_popcount(address) & 1U) ^ 1U) << 27) |
        words | (((__builtin_popcount(words) & 1U) ^ 1U) << 7);
}

static inline uint32_t gpuBlitColor(unsigned round)
{
    const uint32_t colors[] = {0, 0xff2040e0U, 0xff40c020U, 0xffd04020U, 0xff20c0e0U};
    return round <= gpuBlitRounds ? colors[round] : 0;
}

static inline uint32_t gpuBlitFence(unsigned round)
{
    return 0x47320000U | round;
}

static inline bool gpuBlitMemoryValid(const FairladyGpuBootMemory &memory)
{
    const auto &surface = memory.ring;
    const auto &fences = memory.memptrs;
    return gpuSubmitMemoryValid(memory) && surface.host && fences.host &&
        surface.bytes == 8192 && fences.bytes == 4096 && surface.address && fences.address &&
        !(surface.address & 4095U) && !(fences.address & 4095U) &&
        !(uintptr_t(surface.host) & 3U) && !(uintptr_t(fences.host) & 3U) &&
        surface.address <= UINT64_MAX - 8192 && fences.address <= UINT64_MAX - 4096 &&
        (surface.address + 8192 <= fences.address || fences.address + 4096 <= surface.address) &&
        (surface.address + 8192 <= memory.fence.address || memory.fence.address + 4096 <= surface.address) &&
        (fences.address + 4096 <= memory.fence.address || memory.fence.address + 4096 <= fences.address);
}

static inline bool gpuBlitLedgerValid(const FairladyGpuBootMemory &memory, unsigned completed)
{
    if (completed > gpuBlitRounds || !gpuSubmitLedgerValid(memory, gpuSubmitCount)) return false;
    for (unsigned index = 0; index < 2048; index++)
        if (memory.ring.host[index] != (index < 1024 ? gpuBlitColor(completed) : 0)) return false;
    for (unsigned index = 0; index < 1024; index++)
        if (memory.memptrs.host[index] != (index < completed ? gpuBlitFence(index + 1) : 0)) return false;
    return true;
}

static inline unsigned gpuBuildBlitCommand(const FairladyGpuBootMemory &memory, unsigned round,
    uint32_t *command, unsigned capacity)
{
    if (!command || !round || round > gpuBlitRounds || capacity < 46 || !gpuBlitMemoryValid(memory)) return 0;
    const uint64_t fence = memory.memptrs.address + (round - 1) * 4;
    const uint32_t words[] = {
        0, gpuType7(0x17, 1), 0x88000001U,
        gpuType7(0x46, 1), 0x21, gpuType7(0x46, 1), 0x19, gpuType7(0x26, 0),
        gpuType4(0x88e5, 1), gpuBlitCcu, gpuType4(0x8c01, 1), 0,
        gpuType4(0x8c00, 1), 0x07f04b80, gpuType4(0x8500, 1), 0x07f04b80,
        gpuType4(0xb2d2, 1), 0x20000000, gpuType4(0xa9bf, 1), 0xf25c,
        gpuType4(0x8c2c, 4), gpuBlitColor(round), 0, 0, 0,
        gpuType4(0x8c17, 4), 0x4b, uint32_t(memory.ring.address), uint32_t(memory.ring.address >> 32), 0,
        gpuType4(0x8505, 2), 0, 1023,
        gpuType7(0x26, 0), gpuType7(0x2c, 1), 3, gpuType7(0x26, 0),
        gpuType7(0x46, 1), 0x21,
        gpuType7(0x46, 4), 0x08000031, uint32_t(fence), uint32_t(fence >> 32), gpuBlitFence(round),
        gpuType7(0x17, 1), 0x88000003U,
    };
    static_assert(sizeof(words) / sizeof(words[0]) == 46, "bounded A840v2 2D stream");
    for (unsigned index = 0; index < 46; index++) command[index] = words[index];
    return 46;
}

static inline unsigned gpuBuildBlitChunk(const FairladyGpuBootMemory &memory, unsigned round,
    unsigned part, uint32_t *command, unsigned capacity)
{
    if (!command || (part != 1 && part != 2)) return 0;
    const unsigned words = part == 1 ? 30 : 17;
    if (capacity < words || words > gpuRawMaxWords) return 0;
    uint32_t complete[64] = {};
    if (gpuBuildBlitCommand(memory, round, complete, 64) != 46) return 0;
    command[0] = 0;
    const unsigned start = part == 1 ? 1 : 30;
    for (unsigned index = 1; index < words; index++) command[index] = complete[start + index - 1];
    return words;
}

static inline bool gpuOwnedBlitCommand(const uint32_t *command, unsigned words, unsigned id,
    const FairladyGpuBootMemory &memory, const FairladyGpuExecReport &state)
{
    if (!command || words > gpuRawMaxWords || id != 131 || state.phase != 34 || state.result || state.quarantined ||
        !state.cpReady || !state.zap.authenticated || state.fence != 0x47505538U ||
        state.completed != gpuSubmitCount || state.submitted != gpuSubmitCount || !state.submitVerified ||
        state.submitPending || state.blitRound >= gpuBlitRounds || state.blitPending != 1 || state.blitVerified ||
        state.blitExpected != gpuBlitColor(state.blitRound + 1)) return false;
    uint32_t expected[gpuRawMaxWords] = {};
    if (gpuBuildBlitChunk(memory, state.blitRound + 1, state.blitPart, expected, gpuRawMaxWords) != words) return false;
    for (unsigned index = 0; index < words; index++) if (command[index] != expected[index]) return false;
    return true;
}

template <class Port>
static int gpuBlitStep(Port &port, FairladyGpuBootMemory &memory, FairladyGpuExecReport &state)
{
    if (state.result || state.quarantined) return state.result ? state.result : 150;
    const bool ready = ((state.phase == 32 && !state.blitRound) ||
        (state.phase == 35 && state.blitRound && state.blitRound < gpuBlitRounds) ||
        (state.phase == 36 && state.blitRound == gpuBlitRounds)) &&
        state.cpReady && state.zap.authenticated && state.fence == 0x47505538U &&
        state.completed == gpuSubmitCount && state.submitted == gpuSubmitCount && state.submitVerified &&
        !state.submitPending && !state.blitPending && gpuBlitMemoryValid(memory) &&
        state.blitVerified == unsigned(state.blitRound == gpuBlitRounds);
    if (!ready) { state.phase = 34; return gpuExecFail(port, state, 150); }
    if (state.blitRound < gpuBlitRounds) state.phase = 34;
    if (!port.gpuHealth()) return gpuExecFail(port, state, 155);
    port.fence();
    if (!gpuBlitLedgerValid(memory, state.blitRound))
        return gpuExecFail(port, state, state.blitRound ? 154 : 156);
    if (state.blitRound == gpuBlitRounds) return 0;
    const uint64_t frequency = port.frequency();
    if (frequency < 1000 || frequency > 2000000000ULL) return gpuExecFail(port, state, 150);
    state.phase = 34;
    state.blitExpected = gpuBlitColor(state.blitRound + 1);
    state.blitObserved = state.blitFence = 0;
    state.blitPending = 1;
    for (unsigned part = 1; part <= 2; part++) {
        state.blitPart = part;
        uint32_t command[gpuRawMaxWords] = {};
        const unsigned words = gpuBuildBlitChunk(memory, state.blitRound + 1, part, command, gpuRawMaxWords);
        if (!words || !port.gpuCommand(command, words, 131)) return gpuExecFail(port, state, 151);
        state.commands++;
        if (!port.gpuIdle()) return gpuExecFail(port, state, 152);
    }
    state.phase = 35;
    const uint64_t start = port.ticks();
    bool completed = false;
    for (unsigned attempt = 0; attempt < 10000; attempt++) {
        port.fence();
        state.blitFence = memory.memptrs.host[state.blitRound];
        state.blitObserved = memory.ring.host[0];
        const uint32_t expectedFence = gpuBlitFence(state.blitRound + 1);
        if (state.blitFence && state.blitFence != expectedFence) return gpuExecFail(port, state, 154);
        if (state.blitFence == expectedFence && gpuBlitLedgerValid(memory, state.blitRound + 1)) {
            completed = true;
            break;
        }
        if (state.blitFence == expectedFence) {
            if (!gpuSubmitLedgerValid(memory, gpuSubmitCount)) return gpuExecFail(port, state, 154);
            for (unsigned index = 0; index < 1024; index++) {
                if (index == state.blitRound) continue;
                const uint32_t expected = index < state.blitRound ? gpuBlitFence(index + 1) : 0;
                if (memory.memptrs.host[index] != expected) return gpuExecFail(port, state, 154);
            }
            for (unsigned index = 0; index < 1024; index++) {
                const uint32_t pixel = memory.ring.host[index];
                if (pixel != state.blitExpected && pixel != gpuBlitColor(state.blitRound))
                    return gpuExecFail(port, state, 154);
            }
            for (unsigned index = 1024; index < 2048; index++)
                if (memory.ring.host[index]) return gpuExecFail(port, state, 154);
        }
        if (!port.gpuHealth()) return gpuExecFail(port, state, 155);
        if (port.ticks() - start >= frequency / 5) break;
        port.delay();
    }
    if (!completed) return gpuExecFail(port, state, 153);
    if (!port.gpuHealth()) return gpuExecFail(port, state, 155);
    state.blitRound++;
    state.blitPending = 0;
    if (state.blitRound == gpuBlitRounds) {
        state.phase = 36;
        state.blitVerified = 1;
        gpuCheckpoint(36);
    }
    return 0;
}
