#pragma once
#include "GpuIndirectSeq.h"
#include "GpuUserWire.h"

enum { FGPU_BATCH_STRIDE_WORDS = 64, FGPU_BATCH_RAW_MAX = 27 };
struct FairladyGpuBatch {
    uint32_t words[FGPU_BATCH_MAX][FGPU_IB_WORDS];
    FgpuPattern pattern;
    uint32_t pending;
};

static inline unsigned gpuBatchEnvelope(const FairladyGpuBootMemory &memory, const FairladyGpuBatch &batch,
    uint32_t *output, unsigned capacity)
{
    if (!output || !fgpuPatternValid(&batch.pattern)) return 0;
    const unsigned count = 11 + batch.pattern.parts * 4;
    if (capacity < count || count > gpuRawMaxWords) return 0;
    output[0] = 0; output[1] = batch.words[0][0]; output[2] = batch.words[0][1];
    unsigned cursor = 3;
    for (unsigned part = 0; part < batch.pattern.parts; part++) {
        const uint64_t address = memory.ring.address + 4096 + part * FGPU_BATCH_STRIDE_WORDS * 4;
        output[cursor++] = gpuType7(0x3f, 3);
        output[cursor++] = uint32_t(address); output[cursor++] = uint32_t(address >> 32);
        output[cursor++] = FGPU_IB_BODY_WORDS;
    }
    output[cursor++] = gpuType7(0x26, 0);
    for (unsigned index = 38; index < FGPU_IB_WORDS; index++) output[cursor++] = batch.words[0][index];
    return cursor == count ? count : 0;
}

static inline bool gpuBatchStorage(const FairladyGpuBootMemory &memory, const FairladyGpuBatch &batch)
{
    if (!gpuBlitMemoryValid(memory) || !batch.pending || !fgpuPatternValid(&batch.pattern) ||
        !gpuSubmitLedgerValid(memory, gpuSubmitCount)) return false;
    for (unsigned index = 0; index < 1024; index++) {
        const unsigned part = index / FGPU_BATCH_STRIDE_WORDS, offset = index % FGPU_BATCH_STRIDE_WORDS;
        const uint32_t expected = part < batch.pattern.parts && offset < FGPU_IB_BODY_WORDS ? batch.words[part][2 + offset] : 0;
        if (memory.ring.host[index] != gpuBlitColor(gpuBlitRounds) || memory.ring.host[1024 + index] != expected ||
            memory.memptrs.host[index] != (index < gpuBlitRounds ? gpuBlitFence(index + 1) : 0)) return false;
    }
    return true;
}

static inline bool gpuOwnedBatchCommand(const uint32_t *command, unsigned words, unsigned id,
    const FairladyGpuBootMemory &memory, const FairladyGpuBatch &batch)
{
    if (!command || id != 131 || words > FGPU_BATCH_RAW_MAX || !gpuBatchStorage(memory, batch)) return false;
    uint32_t expected[FGPU_BATCH_RAW_MAX];
    if (gpuBatchEnvelope(memory, batch, expected, FGPU_BATCH_RAW_MAX) != words) return false;
    for (unsigned index = 0; index < words; index++) if (command[index] != expected[index]) return false;
    return true;
}

template <class Port, class Surface>
static int gpuBatchStep(Port &port, Surface &surface, FairladyGpuBootMemory &memory,
    FairladyGpuExecReport &state, FairladyGpuFill &fill, FairladyGpuBatch &batch,
    const FgpuPattern &oldPattern, uint32_t oldStamp)
{
    if (state.result || state.quarantined || !state.vmVerified || !state.cpReady || !state.zap.authenticated ||
        fill.pending || batch.pending || !fill.stamp || !fgpuPatternValid(&batch.pattern) ||
        !fgpuPatternValid(&oldPattern) || !gpuBlitMemoryValid(memory) ||
        !gpuBlitLedgerValid(port.gpuMemory, gpuBlitRounds) || !surface.prepare(oldPattern, oldStamp))
        return gpuExecFail(port, state, 220);
    const uint64_t frequency = port.frequency();
    if (frequency < 1000 || frequency > 2000000000ULL || !port.gpuHealth()) return gpuExecFail(port, state, 220);
    for (unsigned part = 0; part < batch.pattern.parts; part++) {
        uint32_t expected[FGPU_IB_WORDS];
        if (!fgpuIbBuildRange(batch.pattern.colors[part], memory.ring.address, memory.memptrs.address, fill.stamp,
                fgpuPatternFirst(batch.pattern.parts, part), fgpuPatternCount(batch.pattern.parts, part), expected))
            return gpuExecFail(port, state, 220);
        for (unsigned index = 0; index < FGPU_IB_WORDS; index++)
            if (batch.words[part][index] != expected[index]) return gpuExecFail(port, state, 220);
    }
    batch.pending = fill.pending = 1;
    for (unsigned part = 0; part < batch.pattern.parts; part++)
        for (unsigned index = 0; index < FGPU_IB_BODY_WORDS; index++)
            port.gpuMemory.ring.host[1024 + part * FGPU_BATCH_STRIDE_WORDS + index] = batch.words[part][2 + index];
    port.fence();
    state.phase = 34;
    uint32_t command[FGPU_BATCH_RAW_MAX];
    const unsigned count = gpuBatchEnvelope(port.gpuMemory, batch, command, FGPU_BATCH_RAW_MAX);
    if (!count || !port.gpuCommand(command, count, 131)) return gpuExecFail(port, state, 221);
    if (!port.gpuIdle()) return gpuExecFail(port, state, 222);
    const uint64_t started = port.ticks();
    for (unsigned attempt = 0; attempt < 10000; attempt++) {
        port.fence();
        if (memory.memptrs.host[0] == fill.stamp) {
            if (!surface.complete(batch.pattern, fill.stamp) || !gpuBatchStorage(port.gpuMemory, batch) || !port.gpuHealth())
                return gpuExecFail(port, state, 224);
            for (unsigned part = 0; part < batch.pattern.parts; part++)
                for (unsigned index = 0; index < FGPU_IB_BODY_WORDS; index++)
                    port.gpuMemory.ring.host[1024 + part * FGPU_BATCH_STRIDE_WORDS + index] = 0;
            port.fence();
            if (!gpuBlitLedgerValid(port.gpuMemory, gpuBlitRounds)) return gpuExecFail(port, state, 224);
            batch.pending = fill.pending = 0; state.phase = 36;
            return 0;
        }
        if (!port.gpuHealth()) return gpuExecFail(port, state, 225);
        if (port.ticks() - started >= frequency / 5) break;
        port.delay();
    }
    return gpuExecFail(port, state, 223);
}
