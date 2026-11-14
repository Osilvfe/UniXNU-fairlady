#pragma once
#include "GpuComposeSeq.h"
#include "GpuScanoutPlan.h"

enum { GPU_SCANOUT_PROGRAM_WORDS = 1024 };
struct FairladyGpuScanoutProgram {
    FairladyGpuBuffer arena;
    FairladyGpuScanoutPlan plan;
    uint64_t target, source, fence;
    uint32_t body[GPU_SCANOUT_PROGRAM_WORDS];
    uint32_t words, stamp, pending, published, reused, completedTarget, completedStamp;
};

static inline bool gpuScanoutProgramValid(const FairladyGpuScanoutProgram &program)
{
    if (!program.words || program.words > GPU_SCANOUT_PROGRAM_WORDS || !program.arena.host ||
        program.arena.bytes != 4096 || !program.arena.address || (program.arena.address & 4095) ||
        !program.target || !program.source || program.target == program.source ||
        program.words != program.plan.bands * FGPU_COMPOSE_BODY_WORDS) return false;
    for (unsigned index = 0; index < program.plan.bands; index++) {
        FairladyGpuScanoutBand band = {};
        uint32_t expected[FGPU_COMPOSE_BODY_WORDS];
        if (!gpuScanoutBand(program.plan, index, &band)) return false;
        const FgpuLayer layer = {1, 0, 0, 0, 0, band.source.width, band.rows, FGPU_LAYER_COPY};
        if (!fgpuComposeBody(band.destination, band.source, program.target + band.destinationOffset,
            program.source + band.sourceOffset, layer, expected)) return false;
        for (unsigned word = 0; word < FGPU_COMPOSE_BODY_WORDS; word++)
            if (program.body[index * FGPU_COMPOSE_BODY_WORDS + word] != expected[word]) return false;
    }
    for (unsigned word = 0; word < GPU_SCANOUT_PROGRAM_WORDS; word++) {
        if (word >= program.words && program.body[word]) return false;
        if (program.arena.host[word] != program.body[word]) return false;
    }
    return true;
}

template <class Port>
static bool gpuScanoutPublish(Port &port, FairladyGpuScanoutProgram &program,
    const FairladyGpuBuffer &arena, const FairladyGpuScanoutPlan &plan, uint64_t target, uint64_t source)
{
    if (program.pending || !arena.host || arena.bytes != 4096 || !arena.address || (arena.address & 4095) ||
        !target || !source || target == source || !plan.bands ||
        plan.bands * FGPU_COMPOSE_BODY_WORDS > GPU_SCANOUT_PROGRAM_WORDS) return false;
    if (program.words && !gpuScanoutProgramValid(program)) return false;
    const auto &previous = program.plan;
    if (program.words && program.target == target && program.source == source &&
        program.arena.host == arena.host && program.arena.address == arena.address &&
        previous.width == plan.width && previous.height == plan.height &&
        previous.sourceStride == plan.sourceStride && previous.destinationStride == plan.destinationStride &&
        previous.sourceBias == plan.sourceBias && previous.bands == plan.bands &&
        previous.sourceBytes == plan.sourceBytes && previous.destinationBytes == plan.destinationBytes) {
        program.reused++;
        return true;
    }
    program.plan = plan; program.target = target; program.source = source; program.arena = arena;
    program.words = plan.bands * FGPU_COMPOSE_BODY_WORDS;
    for (unsigned word = 0; word < GPU_SCANOUT_PROGRAM_WORDS; word++) program.body[word] = 0;
    for (unsigned index = 0; index < plan.bands; index++) {
        FairladyGpuScanoutBand band = {};
        if (!gpuScanoutBand(plan, index, &band)) return false;
        const FgpuLayer layer = {1, 0, 0, 0, 0, band.source.width, band.rows, FGPU_LAYER_COPY};
        if (!fgpuComposeBody(band.destination, band.source, target + band.destinationOffset,
            source + band.sourceOffset, layer, program.body + index * FGPU_COMPOSE_BODY_WORDS)) return false;
    }
    for (unsigned word = 0; word < GPU_SCANOUT_PROGRAM_WORDS; word++) arena.host[word] = program.body[word];
    port.fence();
    if (!gpuScanoutProgramValid(program)) return false;
    program.published++;
    return true;
}

static inline unsigned gpuScanoutEnvelope(const FairladyGpuScanoutProgram &program, uint32_t *output)
{
    if (!output || !program.pending || !program.stamp || !program.fence || !gpuScanoutProgramValid(program)) return 0;
    const uint32_t words[15] = {0, gpuType7(0x17, 1), 0x88000001,
        gpuType7(0x3f, 3), uint32_t(program.arena.address), uint32_t(program.arena.address >> 32), program.words,
        gpuType7(0x26, 0), gpuType7(0x46, 4), 0x08000031, uint32_t(program.fence),
        uint32_t(program.fence >> 32), program.stamp, gpuType7(0x17, 1), 0x88000003};
    for (unsigned word = 0; word < 15; word++) output[word] = words[word];
    return 15;
}

static inline bool gpuOwnedScanoutCommand(const uint32_t *command, unsigned words, unsigned id,
    const FairladyGpuScanoutProgram &program)
{
    uint32_t expected[15];
    if (!command || words != 15 || id != 131 || gpuScanoutEnvelope(program, expected) != 15) return false;
    for (unsigned word = 0; word < 15; word++) if (command[word] != expected[word]) return false;
    return true;
}

static inline bool gpuScanoutBaseLedger(const FairladyGpuBootMemory &memory,
    const FairladyGpuScanoutProgram &program)
{
    if (!gpuSubmitLedgerValid(memory, gpuSubmitCount) || !gpuScanoutProgramValid(program)) return false;
    for (unsigned word = 0; word < 1024; word++) {
        if (memory.ring.host[word] != gpuBlitColor(gpuBlitRounds) ||
            memory.memptrs.host[word] != (word < gpuBlitRounds ? gpuBlitFence(word + 1) : 0)) return false;
    }
    return program.arena.address == memory.ring.address + 4096 && program.arena.host == memory.ring.host + 1024;
}

template <class Port, class Surface>
static int gpuScanoutStep(Port &port, Surface &surface, FairladyGpuBootMemory &memory,
    FairladyGpuExecReport &state, FairladyGpuScanoutProgram &program)
{
    if (state.result || state.quarantined || !state.vmVerified || !state.cpReady || !state.zap.authenticated ||
        program.pending || !program.stamp || program.fence != memory.memptrs.address ||
        !gpuScanoutProgramValid(program) || !gpuScanoutBaseLedger(port.gpuMemory, program) ||
        !surface.prepare()) return gpuExecFail(port, state, 250);
    const uint64_t frequency = port.frequency();
    if (frequency < 1000 || frequency > 2000000000ULL || !port.gpuHealth()) return gpuExecFail(port, state, 250);
    program.pending = 1; state.phase = 34; port.fence();
    uint32_t command[15];
    if (!gpuScanoutEnvelope(program, command) || !port.gpuCommand(command, 15, 131)) return gpuExecFail(port, state, 251);
    if (!port.gpuIdle()) return gpuExecFail(port, state, 252);
    const uint64_t started = port.ticks();
    for (unsigned attempt = 0; attempt < 10000; attempt++) {
        port.fence();
        if (memory.memptrs.host[0] == program.stamp) {
            if (!surface.complete() || !gpuScanoutProgramValid(program) || !port.gpuHealth() ||
                !gpuScanoutBaseLedger(port.gpuMemory, program)) return gpuExecFail(port, state, 254);
            program.pending = 0; state.phase = 36; return 0;
        }
        if (!port.gpuHealth()) return gpuExecFail(port, state, 255);
        if (port.ticks() - started >= frequency / 5) break;
        port.delay();
    }
    return gpuExecFail(port, state, 253);
}

