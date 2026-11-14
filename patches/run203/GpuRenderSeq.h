#pragma once
#include "GpuCommandPool.h"
#include "GpuIndirectSeq.h"

static inline bool fgpuBuildRect(const FgpuLayout &layout, const FgpuRect &rect,
    uint64_t target, uint64_t fence, uint32_t stamp, uint32_t *words)
{
    if (!words || !fgpuLayoutValid(&layout, FGPU_RESOURCE_SURFACE) || !rect.width || !rect.height ||
        rect.x >= layout.width || rect.y >= layout.height || rect.width > layout.width - rect.x ||
        rect.height > layout.height - rect.y || rect.reserved[0] || rect.reserved[1] || rect.reserved[2] ||
        target > UINT64_MAX - layout.offset) return false;
    fgpuIbBuild(rect.color, target + layout.offset, fence, stamp, words);
    words[28] = layout.rowBytes >> 6;
    words[30] = rect.x | rect.y << 16;
    words[31] = (rect.x + rect.width - 1) | (rect.y + rect.height - 1) << 16;
    return true;
}

template <class Port>
static IOReturn gpuCommandPublishRect(Port &port, FairladyGpuCommandPool &pool,
    const FgpuLayout &layout, const FgpuRect &rect, uint64_t target, uint32_t *id)
{
    if (!id || !gpuCommandPoolValid(pool)) return kIOReturnError;
    uint32_t words[FGPU_IB_WORDS];
    if (!fgpuBuildRect(layout, rect, target, FGPU_IB_FENCE, FGPU_IB_STAMP, words)) return kIOReturnBadArgument;
    FairladyGpuCommandStorage *slot = nullptr;
    for (auto &candidate : pool.slots) if (!candidate.id) { slot = &candidate; break; }
    if (!slot || pool.nextId == UINT32_MAX) return kIOReturnNoResources;
    slot->id = ++pool.nextId; slot->words = FGPU_IB_BODY_WORDS;
    for (unsigned word = 0; word < FGPU_IB_BODY_WORDS; word++) {
        slot->body[word] = words[word + 2];
        pool.arena.host[(slot - pool.slots) * FGPU_COMMAND_STRIDE_WORDS + word] = slot->body[word];
    }
    port.fence();
    if (!gpuCommandPoolValid(pool)) { pool.poisoned = 1; return kIOReturnError; }
    pool.published++; *id = slot->id;
    return kIOReturnSuccess;
}

struct FairladyGpuRender {
    FgpuLayout layout;
    FgpuFrame frame;
    FairladyGpuCommandPool *pool;
    uint32_t storages[4], pending, stamp;
    uint64_t fence, target;
};

static inline bool gpuRenderStorage(const FairladyGpuRender &render)
{
    if (!render.pool || !gpuCommandPoolValid(*render.pool) || !fgpuFrameValid(&render.layout, &render.frame)) return false;
    for (unsigned index = 0; index < render.frame.count; index++) {
        const auto *slot = gpuCommandStorage(*render.pool, render.storages[index]);
        uint32_t expected[FGPU_IB_WORDS];
        if (!slot || slot->words != FGPU_IB_BODY_WORDS || !slot->references || !fgpuBuildRect(render.layout, render.frame.rects[index],
            render.target, render.fence, render.stamp, expected)) return false;
        for (unsigned word = 0; word < FGPU_IB_BODY_WORDS; word++)
            if (slot->body[word] != expected[word + 2]) return false;
    }
    return true;
}

static inline unsigned gpuRenderEnvelope(const FairladyGpuRender &render, uint32_t *output)
{
    if (!output || !render.pending || !render.stamp || !render.fence || !gpuRenderStorage(render)) return 0;
    output[0] = 0; output[1] = gpuType7(0x17, 1); output[2] = 0x88000001U;
    unsigned cursor = 3;
    for (unsigned index = 0; index < render.frame.count; index++) {
        const uint64_t address = gpuCommandAddress(*render.pool, render.storages[index]);
        output[cursor++] = gpuType7(0x3f, 3); output[cursor++] = uint32_t(address);
        output[cursor++] = uint32_t(address >> 32); output[cursor++] = FGPU_IB_BODY_WORDS;
    }
    output[cursor++] = gpuType7(0x26, 0);
    output[cursor++] = gpuType7(0x46, 4); output[cursor++] = 0x08000031;
    output[cursor++] = uint32_t(render.fence); output[cursor++] = uint32_t(render.fence >> 32);
    output[cursor++] = render.stamp; output[cursor++] = gpuType7(0x17, 1); output[cursor++] = 0x88000003U;
    return cursor;
}

static inline bool gpuOwnedRenderCommand(const uint32_t *command, unsigned words, unsigned id,
    const FairladyGpuRender &render)
{
    if (!command || id != 131 || words > 27) return false;
    uint32_t expected[27];
    if (gpuRenderEnvelope(render, expected) != words) return false;
    for (unsigned index = 0; index < words; index++) if (command[index] != expected[index]) return false;
    return true;
}

template <class Port, class Surface>
static int gpuRenderStep(Port &port, Surface &surface, FairladyGpuBootMemory &memory,
    FairladyGpuExecReport &state, FairladyGpuRender &render, const FgpuFrame &previous, uint32_t previousStamp)
{
    if (state.result || state.quarantined || !state.vmVerified || !state.cpReady || !state.zap.authenticated ||
        render.pending || !render.stamp || render.fence != memory.memptrs.address || !gpuRenderStorage(render) ||
        !gpuBlitLedgerValid(port.gpuMemory, gpuBlitRounds) || !surface.check(previous, previousStamp))
        return gpuExecFail(port, state, 240);
    const uint64_t frequency = port.frequency();
    if (frequency < 1000 || frequency > 2000000000ULL || !port.gpuHealth()) return gpuExecFail(port, state, 240);
    render.pending = 1; state.phase = 34;
    port.fence();
    uint32_t command[27];
    const unsigned words = gpuRenderEnvelope(render, command);
    if (!words || !port.gpuCommand(command, words, 131)) return gpuExecFail(port, state, 241);
    if (!port.gpuIdle()) return gpuExecFail(port, state, 242);
    const uint64_t started = port.ticks();
    for (unsigned attempt = 0; attempt < 10000; attempt++) {
        port.fence();
        if (memory.memptrs.host[0] == render.stamp) {
            if (!surface.check(render.frame, render.stamp) || !gpuRenderStorage(render) ||
                !gpuBlitLedgerValid(port.gpuMemory, gpuBlitRounds) || !port.gpuHealth())
                return gpuExecFail(port, state, 244);
            render.pool->fetched += render.frame.count;
            render.pending = 0; state.phase = 36;
            return 0;
        }
        if (!port.gpuHealth()) return gpuExecFail(port, state, 245);
        if (port.ticks() - started >= frequency / 5) break;
        port.delay();
    }
    return gpuExecFail(port, state, 243);
}

