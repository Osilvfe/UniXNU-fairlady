#pragma once
#include "GpuComposeWire.h"
#include "GpuRenderSeq.h"

static inline bool fgpuComposeBody(const FgpuLayout &destination, const FgpuLayout &source,
    uint64_t destinationAddress, uint64_t sourceAddress, const FgpuLayer &layer, uint32_t *output)
{
    if (!output || !destinationAddress || !sourceAddress ||
        !fgpuLayoutValid(&destination, FGPU_RESOURCE_BO) || !fgpuLayoutValid(&source, FGPU_RESOURCE_SURFACE) || !fgpuLayerValid(&destination, &source, &layer) ||
        destinationAddress > UINT64_MAX - destination.bytes || sourceAddress > UINT64_MAX - source.bytes ||
        (destinationAddress & 4095) || (sourceAddress & 4095)) return false;
    const uint64_t target = destinationAddress + destination.offset, texture = sourceAddress + source.offset;
    const uint32_t blending = layer.mode == FGPU_LAYER_OVER ? 1U | (1U << 6) | (7U << 14) | (1U << 19) | (7U << 27) : 0;
    const uint32_t words[FGPU_COMPOSE_BODY_WORDS] = {
        fgpuIbType7(0x46, 1), 0x21, fgpuIbType7(0x46, 1), 0x19, fgpuIbType7(0x46, 1), 0x33,
        fgpuIbType7(0x26, 0), fgpuIbType4(0x88e5, 1), 0xced00ff0,
        fgpuIbType4(0x8c01, 1), blending, fgpuIbType4(0x8c00, 1), 0x00f03000,
        fgpuIbType4(0x8500, 1), 0x00f03000, fgpuIbType4(0xb2d2, 1), 0x20000000,
        fgpuIbType4(0xa9bf, 1), 0x0000f180,
        fgpuIbType4(0xb2c0, 5), 0x00500030, source.width | (source.height << 15),
        uint32_t(texture), uint32_t(texture >> 32), source.rowBytes << 3,
        fgpuIbType4(0xb2ca, 3), 0, 0, 0,
        fgpuIbType4(0x8c17, 4), 0x30, uint32_t(target), uint32_t(target >> 32), destination.rowBytes >> 6,
        fgpuIbType4(0x8c20, 3), 0, 0, 0,
        fgpuIbType4(0x8501, 6), layer.sourceX << 8, (layer.sourceX + layer.width - 1) << 8,
        layer.sourceY << 8, (layer.sourceY + layer.height - 1) << 8,
        layer.x | (layer.y << 16), (layer.x + layer.width - 1) | ((layer.y + layer.height - 1) << 16),
        fgpuIbType4(0xb2d1, 1), 0,
        fgpuIbType7(0x26, 0), fgpuIbType7(0x2c, 1), 3, fgpuIbType7(0x26, 0),
        fgpuIbType7(0x46, 1), 0x21
    };
    for (unsigned word = 0; word < FGPU_COMPOSE_BODY_WORDS; word++) output[word] = words[word];
    return true;
}

template <class Port>
static IOReturn gpuCommandPublishCompose(Port &port, FairladyGpuCommandPool &pool,
    const FgpuLayout &destination, const FgpuLayout &source, uint64_t target, uint64_t texture,
    const FgpuLayer &layer, uint32_t *id)
{
    if (!id || !gpuCommandPoolValid(pool)) return kIOReturnError;
    uint32_t words[FGPU_COMPOSE_BODY_WORDS];
    if (!fgpuComposeBody(destination, source, target, texture, layer, words)) return kIOReturnBadArgument;
    FairladyGpuCommandStorage *slot = nullptr;
    for (auto &candidate : pool.slots) if (!candidate.id) { slot = &candidate; break; }
    if (!slot || pool.nextId == UINT32_MAX) return kIOReturnNoResources;
    slot->id = ++pool.nextId; slot->words = FGPU_COMPOSE_BODY_WORDS;
    for (unsigned word = 0; word < FGPU_COMPOSE_BODY_WORDS; word++) {
        slot->body[word] = words[word];
        pool.arena.host[(slot - pool.slots) * FGPU_COMMAND_STRIDE_WORDS + word] = words[word];
    }
    port.fence();
    if (!gpuCommandPoolValid(pool)) { pool.poisoned = 1; return kIOReturnError; }
    pool.published++; *id = slot->id; return kIOReturnSuccess;
}

struct FairladyGpuCompose {
    FgpuCompose scene;
    FgpuLayout destination, sources[4];
    uint64_t target, sourceAddresses[4], fence;
    FairladyGpuCommandPool *pool;
    uint32_t storages[4], stamp, pending;
};

static inline bool gpuComposeStorage(const FairladyGpuCompose &compose)
{
    if (!compose.pool || !gpuCommandPoolValid(*compose.pool) || !compose.scene.count || compose.scene.count > 4) return false;
    for (unsigned index = 0; index < compose.scene.count; index++) {
        const auto *slot = gpuCommandStorage(*compose.pool, compose.storages[index]);
        uint32_t expected[FGPU_COMPOSE_BODY_WORDS];
        if (!slot || !slot->references || slot->words != FGPU_COMPOSE_BODY_WORDS ||
            !fgpuComposeBody(compose.destination, compose.sources[index], compose.target,
                compose.sourceAddresses[index], compose.scene.layers[index], expected)) return false;
        for (unsigned word = 0; word < FGPU_COMPOSE_BODY_WORDS; word++) if (slot->body[word] != expected[word]) return false;
    }
    return true;
}

static inline unsigned gpuComposeEnvelope(const FairladyGpuCompose &compose, uint32_t *output)
{
    if (!output || !compose.pending || !compose.stamp || !compose.fence || !gpuComposeStorage(compose)) return 0;
    output[0] = 0; output[1] = gpuType7(0x17, 1); output[2] = 0x88000001U;
    unsigned cursor = 3;
    for (unsigned index = 0; index < compose.scene.count; index++) {
        const uint64_t address = gpuCommandAddress(*compose.pool, compose.storages[index]);
        output[cursor++] = gpuType7(0x3f, 3); output[cursor++] = uint32_t(address);
        output[cursor++] = uint32_t(address >> 32); output[cursor++] = FGPU_COMPOSE_BODY_WORDS;
    }
    output[cursor++] = gpuType7(0x26, 0);
    output[cursor++] = gpuType7(0x46, 4); output[cursor++] = 0x08000031;
    output[cursor++] = uint32_t(compose.fence); output[cursor++] = uint32_t(compose.fence >> 32);
    output[cursor++] = compose.stamp; output[cursor++] = gpuType7(0x17, 1); output[cursor++] = 0x88000003U;
    return cursor;
}

static inline bool gpuOwnedComposeCommand(const uint32_t *command, unsigned words, unsigned id,
    const FairladyGpuCompose &compose)
{
    if (!command || id != 131 || words > 27) return false;
    uint32_t expected[27];
    if (gpuComposeEnvelope(compose, expected) != words) return false;
    for (unsigned index = 0; index < words; index++) if (command[index] != expected[index]) return false;
    return true;
}

template <class Port, class Surface>
static int gpuComposeStep(Port &port, Surface &surface, FairladyGpuBootMemory &memory,
    FairladyGpuExecReport &state, FairladyGpuCompose &compose)
{
    if (state.result || state.quarantined || !state.vmVerified || !state.cpReady || !state.zap.authenticated ||
        compose.pending || !compose.stamp || compose.fence != memory.memptrs.address || !gpuComposeStorage(compose) ||
        !gpuBlitLedgerValid(port.gpuMemory, gpuBlitRounds) || !surface.prepare()) return gpuExecFail(port, state, 250);
    const uint64_t frequency = port.frequency();
    if (frequency < 1000 || frequency > 2000000000ULL || !port.gpuHealth()) return gpuExecFail(port, state, 250);
    compose.pending = 1; state.phase = 34; port.fence();
    uint32_t command[27]; const unsigned words = gpuComposeEnvelope(compose, command);
    if (!words || !port.gpuCommand(command, words, 131)) return gpuExecFail(port, state, 251);
    if (!port.gpuIdle()) return gpuExecFail(port, state, 252);
    const uint64_t started = port.ticks();
    for (unsigned attempt = 0; attempt < 10000; attempt++) {
        port.fence();
        if (memory.memptrs.host[0] == compose.stamp) {
            if (!surface.complete() || !gpuComposeStorage(compose) || !port.gpuHealth() ||
                !gpuBlitLedgerValid(port.gpuMemory, gpuBlitRounds)) return gpuExecFail(port, state, 254);
            compose.pool->fetched += compose.scene.count; compose.pending = 0; state.phase = 36; return 0;
        }
        if (!port.gpuHealth()) return gpuExecFail(port, state, 255);
        if (port.ticks() - started >= frequency / 5) break;
        port.delay();
    }
    return gpuExecFail(port, state, 253);
}

