#pragma once
#include "GpuLayout.h"
enum { FGPU_SOURCE_COMMIT = 25, FGPU_COMPOSE = 26, FGPU_LAYER_COPY = 0, FGPU_LAYER_OVER = 1,
    FGPU_COMPOSE_BODY_WORDS = 53 };
typedef struct { uint32_t source, sourceX, sourceY, x, y, width, height, mode; } FgpuLayer;
typedef struct {
    uint32_t version, handle, count, reserved;
    uint64_t priorFence;
    FgpuLayer layers[4];
} FgpuCompose;

static inline bool fgpuLayerValid(const FgpuLayout *destination, const FgpuLayout *source, const FgpuLayer *layer)
{
    return layer && destination && source && layer->source && layer->mode <= FGPU_LAYER_OVER &&
        layer->width && layer->height && layer->x < destination->width && layer->y < destination->height &&
        layer->width <= destination->width - layer->x && layer->height <= destination->height - layer->y &&
        layer->sourceX < source->width && layer->sourceY < source->height &&
        layer->width <= source->width - layer->sourceX && layer->height <= source->height - layer->sourceY;
}

static inline bool fgpuPixelCoordinates(const FgpuLayout *layout, uint64_t word, uint32_t *horizontal, uint32_t *vertical)
{
    if (word * 4 < layout->offset) return false;
    const uint64_t relative = word * 4 - layout->offset;
    const uint64_t row = relative / layout->rowBytes;
    const uint32_t column = (uint32_t)(relative % layout->rowBytes) / 4;
    if (row >= layout->height || column >= layout->width) return false;
    if (horizontal) *horizontal = column;
    if (vertical) *vertical = (uint32_t)row;
    return true;
}

static inline uint32_t fgpuOver(uint32_t source, uint32_t destination)
{
    const uint32_t inverse = 255 - (source >> 24);
    uint32_t result = 0;
    for (unsigned shift = 0; shift < 32; shift += 8) {
        uint32_t channel = ((source >> shift) & 255) + (((destination >> shift) & 255) * inverse + 127) / 255;
        if (channel > 255) channel = 255;
        result |= channel << shift;
    }
    return result;
}

static inline bool fgpuCompositePixelEqual(uint32_t actual, uint32_t expected, unsigned tolerance)
{
    for (unsigned shift = 0; shift < 32; shift += 8) {
        const unsigned actualChannel = (actual >> shift) & 255, expectedChannel = (expected >> shift) & 255;
        if (actualChannel > expectedChannel ? actualChannel - expectedChannel > tolerance :
            expectedChannel - actualChannel > tolerance) return false;
    }
    return true;
}
#if defined(__cplusplus)
static_assert(sizeof(FgpuLayer) == 32 && sizeof(FgpuCompose) == 152, "composition wire");
#endif

