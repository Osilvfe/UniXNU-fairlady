#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "GpuPattern.h"

enum { GPU_PRESENT_SIDE = 32, GPU_PRESENT_PIXELS = 1024, GPU_PRESENT_TILES = 4,
    GPU_PRESENT_SCALE = 4, GPU_PRESENT_GAP = 8,
    GPU_PRESENT_OK = 0, GPU_PRESENT_BUSY = 1, GPU_PRESENT_INVALID = 2 };

typedef struct {
    uint32_t gate, mask, accepted, draws, drawnGeneration;
    uint64_t fence;
    uint32_t pixels[GPU_PRESENT_TILES][GPU_PRESENT_PIXELS];
    uint32_t pending[GPU_PRESENT_PIXELS];
} GpuPresentStore;

typedef struct { unsigned x, y, side, gap; } GpuPresentLayout;

static inline bool gpuPresentEnter(GpuPresentStore *state)
{
    unsigned expected = 0;
    return __atomic_compare_exchange_n(&state->gate, &expected, 1, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
}

static inline void gpuPresentLeave(GpuPresentStore *state)
{
    __atomic_store_n(&state->gate, 0, __ATOMIC_RELEASE);
}

static inline unsigned gpuPresentPatternCopy(GpuPresentStore *state, unsigned tile,
    const volatile uint32_t *pixels, const FgpuPattern *pattern, uint64_t fence)
{
    if (!state || !pixels || tile >= GPU_PRESENT_TILES || !fence || !fgpuPatternValid(pattern)) return GPU_PRESENT_INVALID;
    if (!gpuPresentEnter(state)) return GPU_PRESENT_BUSY;
    const unsigned accepted = __atomic_load_n(&state->accepted, __ATOMIC_RELAXED);
    unsigned result = GPU_PRESENT_INVALID;
    if (accepted < 8 && tile == (accepted & 3) && fence > state->fence) {
        bool valid = true;
        for (unsigned index = 0; index < GPU_PRESENT_PIXELS; index++) {
            const uint32_t value = pixels[index];
            if (value != fgpuPatternPixel(pattern, index)) { valid = false; break; }
            state->pending[index] = value;
        }
        if (valid) {
            for (unsigned index = 0; index < GPU_PRESENT_PIXELS; index++)
                state->pixels[tile][index] = state->pending[index];
            state->fence = fence;
            state->mask |= 1U << tile;
            __atomic_store_n(&state->accepted, accepted + 1, __ATOMIC_RELEASE);
            result = GPU_PRESENT_OK;
        }
    }
    gpuPresentLeave(state);
    return result;
}

static inline unsigned gpuPresentResourceCopy(GpuPresentStore *state, unsigned tile,
    const uint32_t *pixels, uint64_t fence)
{
    if (!state || !pixels || tile >= GPU_PRESENT_TILES || !fence) return GPU_PRESENT_INVALID;
    if (!gpuPresentEnter(state)) return GPU_PRESENT_BUSY;
    const unsigned accepted = __atomic_load_n(&state->accepted, __ATOMIC_RELAXED);
    unsigned result = GPU_PRESENT_INVALID;
    if (accepted >= 8 && accepted < 24 && tile == (accepted < 20 ? (accepted - 8) % 4 : accepted - 20) && fence > state->fence) {
        for (unsigned index = 0; index < GPU_PRESENT_PIXELS; index++) state->pixels[tile][index] = pixels[index];
        state->fence = fence; state->mask |= 1U << tile;
        __atomic_store_n(&state->accepted, accepted + 1, __ATOMIC_RELEASE);
        result = GPU_PRESENT_OK;
    }
    gpuPresentLeave(state);
    return result;
}

static inline unsigned gpuPresentCopy(GpuPresentStore *state, unsigned tile,
    const volatile uint32_t *pixels, uint32_t color, uint64_t fence)
{
    const FgpuPattern pattern = fgpuUniformPattern(color);
    return gpuPresentPatternCopy(state, tile, pixels, &pattern, fence);
}

static inline bool gpuPresentLayout(unsigned width, unsigned height, unsigned stride,
    unsigned top, GpuPresentLayout *layout)
{
    const unsigned side = GPU_PRESENT_SIDE * GPU_PRESENT_SCALE;
    const unsigned group = GPU_PRESENT_TILES * side + (GPU_PRESENT_TILES - 1) * GPU_PRESENT_GAP;
    if (!layout || width < group + 16 || width > 16384 || height < side + 16 || height > 16384 ||
        stride < width || stride > 16384 || (uint64_t)stride * height * 4 > UINT64_C(64) * 1024 * 1024 ||
        top > height - side - 8) return false;
    layout->x = (width - group) / 2;
    layout->y = height * 3 / 5;
    if (layout->y < top + 8) layout->y = top + 8;
    if (layout->y > height - side - 8) layout->y = height - side - 8;
    layout->side = side;
    layout->gap = GPU_PRESENT_GAP;
    return true;
}

static inline int gpuPresentDraw(GpuPresentStore *state, volatile uint32_t *framebuffer,
    unsigned width, unsigned height, unsigned stride, unsigned top, bool force,
    const volatile unsigned *panic)
{
    GpuPresentLayout layout;
    if (!state || !framebuffer || ((uintptr_t)framebuffer & 3) ||
        (panic && __atomic_load_n(panic, __ATOMIC_ACQUIRE)) ||
        !gpuPresentLayout(width, height, stride, top, &layout)) return 0;
    if (!gpuPresentEnter(state)) return -1;
    const unsigned generation = __atomic_load_n(&state->accepted, __ATOMIC_ACQUIRE);
    int result = 0;
    if (state->mask == 15 && (force || state->drawnGeneration != generation)) {
        result = 1;
        for (unsigned tile = 0; tile < GPU_PRESENT_TILES && result > 0; tile++) {
            const unsigned left = layout.x + tile * (layout.side + layout.gap);
            for (unsigned vertical = 0; vertical < layout.side; vertical++) {
                if (panic && __atomic_load_n(panic, __ATOMIC_ACQUIRE)) { result = -1; break; }
                volatile uint32_t *row = framebuffer + (size_t)(layout.y + vertical) * stride + left;
                const uint32_t *source = state->pixels[tile] + vertical / GPU_PRESENT_SCALE * GPU_PRESENT_SIDE;
                for (unsigned horizontal = 0; horizontal < layout.side; horizontal++)
                    row[horizontal] = source[horizontal / GPU_PRESENT_SCALE];
            }
        }
        if (result > 0) {
            state->drawnGeneration = generation;
            const unsigned draws = __atomic_load_n(&state->draws, __ATOMIC_RELAXED);
            if (draws != UINT32_MAX) __atomic_store_n(&state->draws, draws + 1, __ATOMIC_RELEASE);
        }
    }
    gpuPresentLeave(state);
    return result;
}

