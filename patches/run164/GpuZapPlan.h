#pragma once
#include "GpuExecSeq.h"
#include "GmuLoadSeq.h"
#include "GmuHostMemory.h"
#include "GpuSecureAssign.h"

struct FairladyGpuZapPlan {
    uint32_t headerBytes, hashOffset, hashBytes, payloadOffset, payloadBytes, memoryBytes, imageBytes;
};

static inline uint16_t gpuZapLe16(const uint8_t *bytes)
{
    return uint16_t(bytes[0]) | (uint16_t(bytes[1]) << 8);
}

static inline bool gpuZapPlan(const uint8_t *image, size_t bytes, FairladyGpuZapPlan *plan)
{
    if (!plan) return false;
    *plan = {};
    if (!image || bytes < 148 || bytes > 5 * 1024 * 1024 ||
        fairlady_gmu_seq::loadLe32(image) != 0x464c457fU || image[4] != 1 || image[5] != 1 ||
        image[6] != 1 || gpuZapLe16(image + 16) != 2 || gpuZapLe16(image + 18) != 164 ||
        fairlady_gmu_seq::loadLe32(image + 28) != 52 || gpuZapLe16(image + 40) != 52 ||
        gpuZapLe16(image + 42) != 32 || gpuZapLe16(image + 44) != 3) return false;
    const auto load = fairlady_gmu_seq::loadLe32;
    const uint8_t *first = image + 52, *code = first + 32, *hash = code + 32;
    const uint32_t headerBytes = load(first + 16), hashOffset = load(hash + 4), hashBytes = load(hash + 16);
    const uint32_t codeOffset = load(code + 4), codeBytes = load(code + 16), memoryBytes = load(code + 20);
    if (load(first) || load(first + 4) || headerBytes < 148 || headerBytes > bytes || headerBytes > 4096 ||
        load(code) != 1 || load(code + 12) != 0x1000 || !(load(code + 24) & (1U << 27)) ||
        load(code + 28) != 0x100000 || load(hash) || (load(hash + 24) & 0x7000000U) != 0x2000000 ||
        !hashBytes || hashOffset > bytes || hashBytes > bytes - hashOffset ||
        hashBytes > 4096 - headerBytes || codeOffset < headerBytes || !codeBytes || codeBytes > memoryBytes ||
        memoryBytes > 4096 || codeOffset > bytes || codeBytes > bytes - codeOffset ||
        ((headerBytes | hashOffset | hashBytes | codeOffset | codeBytes | memoryBytes) & 3U) ||
        uint64_t(codeOffset) + codeBytes > hashOffset) return false;
    *plan = {headerBytes, hashOffset, hashBytes, codeOffset, codeBytes, memoryBytes, 4096};
    return true;
}

template <class Port>
static bool gpuZapCall(Port &port, uint64_t function, uint32_t info,
    uint64_t firstArgument, uint64_t secondArgument, uint64_t thirdArgument, FairladyGpuZapReport &state, uint64_t expected = 0)
{
    const uint64_t registers[8] = {function, info, firstArgument, secondArgument, thirdArgument, 0, 0, 0};
    const auto call = fairlady_gpu_secure::invoke(port, registers);
    state.calls += call.calls;
    state.interrupted += call.interrupted;
    state.status = call.status;
    state.reply = call.reply;
    return call.completed && !call.status && call.reply == expected;
}

template <class Port>
static bool gpuZapAvailable(Port &port, FairladyGpuZapReport &state)
{
    const unsigned commands[] = {1, 2, 5, 7};
    for (unsigned command : commands)
        if (!gpuZapCall(port, 0x42000601, 1, 0x02000200U | command, 0, 0, state, 1)) return false;
    return gpuZapCall(port, 0x42000207, 1, 13, 0, 0, state, 1);
}

template <class Port>
static int gpuZapAuthenticate(Port &port, const uint8_t *image, size_t bytes,
    uint8_t *metadata, uint64_t metadataPhysical, uint8_t *reserved, FairladyGpuZapReport *report)
{
    if (!report) return 120;
    *report = {};
    auto &state = *report;
    state.phase = 1;
    FairladyGpuZapPlan plan;
    if (!gpuZapPlan(image, bytes, &plan) || !metadata || !reserved ||
        (reinterpret_cast<uintptr_t>(metadata) & 4095U) || (reinterpret_cast<uintptr_t>(reserved) & 4095U) ||
        !metadataPhysical || (metadataPhysical & 4095U) || metadataPhysical >= (UINT64_C(1) << 36) ||
        (metadataPhysical >= 0x9959a000U && metadataPhysical < 0x9959c000U)) return state.result = 120;
    state.metadataBytes = plan.headerBytes + plan.hashBytes; state.imageBytes = plan.imageBytes;
    state.phase = 8;
    if (!port.prepareMetadata(metadata, metadataPhysical, 4096, state)) return state.result = 126;
    if (!gmuZeroHostMemory(metadata, 4096) || !gmuCopyHostMemory(metadata, image, plan.headerBytes) ||
        !gmuCopyHostMemory(metadata + plan.headerBytes, image + plan.hashOffset, plan.hashBytes))
        return state.result = 120;
    if (!port.publishMetadata(metadata, metadataPhysical, 4096)) return state.result = 127;
    port.fence();
    state.phase = 2;
    if (!port.pasAvailable(state)) return state.result = 121;
    state.phase = 3;
    if (!gpuZapCall(port, 0x42000201, 0x82, 13, metadataPhysical, 0, state)) return state.result = 122;
    state.phase = 4;
    if (!gpuZapCall(port, 0x42000202, 3, 13, 0x9959a000U, plan.imageBytes, state)) return state.result = 123;
    state.phase = 5;
    if (!gmuZeroHostMemory(reserved, plan.imageBytes) ||
        !gmuCopyHostMemory(reserved, image + plan.payloadOffset, plan.payloadBytes))
        return state.result = 124;
    port.fence();
    state.phase = 6;
    if (!gpuZapCall(port, 0x42000205, 1, 13, 0, 0, state)) return state.result = 125;
    state.authenticated = 1; state.phase = 7;
    return 0;
}
