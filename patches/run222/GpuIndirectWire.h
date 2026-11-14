#pragma once
#include <stdint.h>
#include <stdbool.h>

enum { FGPU_IB_WORDS = 45, FGPU_IB_CAPACITY = 64, FGPU_IB_BODY_WORDS = 36, FGPU_IB_ENVELOPE_WORDS = 15 };
#define FGPU_IB_TARGET UINT64_C(0x10000000)
#define FGPU_IB_FENCE UINT64_C(0x10004000)
#define FGPU_IB_STAMP UINT32_C(0x49424630)

static inline uint32_t fgpuIbType7(unsigned opcode, unsigned count)
{
    return 0x70000000U | (opcode << 16) | (((__builtin_popcount(opcode) & 1U) ^ 1U) << 23) |
        count | (((__builtin_popcount(count) & 1U) ^ 1U) << 15);
}

static inline uint32_t fgpuIbType4(unsigned address, unsigned count)
{
    return 0x40000000U | (address << 8) | (((__builtin_popcount(address) & 1U) ^ 1U) << 27) |
        count | (((__builtin_popcount(count) & 1U) ^ 1U) << 7);
}

static inline void fgpuIbBuild(uint32_t color, uint64_t target, uint64_t fence, uint32_t stamp,
    uint32_t output[FGPU_IB_WORDS])
{
    const uint32_t words[FGPU_IB_WORDS] = {
        fgpuIbType7(0x17, 1), 0x88000001U,
        fgpuIbType7(0x46, 1), 0x21, fgpuIbType7(0x46, 1), 0x19, fgpuIbType7(0x26, 0),
        fgpuIbType4(0x88e5, 1), 0xced00ff0U, fgpuIbType4(0x8c01, 1), 0,
        fgpuIbType4(0x8c00, 1), 0x07f04b80, fgpuIbType4(0x8500, 1), 0x07f04b80,
        fgpuIbType4(0xb2d2, 1), 0x20000000, fgpuIbType4(0xa9bf, 1), 0xf25c,
        fgpuIbType4(0x8c2c, 4), color, 0, 0, 0,
        fgpuIbType4(0x8c17, 4), 0x4b, (uint32_t)target, (uint32_t)(target >> 32), 0,
        fgpuIbType4(0x8505, 2), 0, 1023,
        fgpuIbType7(0x26, 0), fgpuIbType7(0x2c, 1), 3, fgpuIbType7(0x26, 0),
        fgpuIbType7(0x46, 1), 0x21,
        fgpuIbType7(0x46, 4), 0x08000031, (uint32_t)fence, (uint32_t)(fence >> 32), stamp,
        fgpuIbType7(0x17, 1), 0x88000003U
    };
    for (unsigned index = 0; index < FGPU_IB_WORDS; index++) output[index] = words[index];
}

static inline bool fgpuIbBuildRange(uint32_t color, uint64_t target, uint64_t fence, uint32_t stamp,
    unsigned first, unsigned pixels, uint32_t output[FGPU_IB_WORDS])
{
    if (!output || first >= 1024 || !pixels || pixels > 1024 - first) return false;
    fgpuIbBuild(color, target, fence, stamp, output);
    output[30] = first; output[31] = first + pixels - 1;
    return true;
}

