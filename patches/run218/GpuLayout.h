#pragma once
#include <stdint.h>
#include <stdbool.h>

enum { FGPU_LAYOUT_BGRA = 0x42475241, FGPU_MAX_WIDTH = 2048, FGPU_MAX_HEIGHT = 2048,
    FGPU_MAX_ROW_BYTES = 8192, FGPU_MAX_RESOURCE_BYTES = 4198400, FGPU_MAX_RESOURCE_PAGES = 1025,
    FGPU_MAX_PRIVATE_BYTES = FGPU_MAX_RESOURCE_BYTES, FGPU_RESOURCE_BO = 1, FGPU_RESOURCE_SURFACE = 2 };
typedef struct {
    uint32_t width, height, rowBytes, pixelFormat;
    uint64_t offset, bytes;
} FgpuLayout;
typedef struct { uint32_t x, y, width, height, color, reserved[3]; } FgpuRect;
typedef struct { uint32_t count, reserved[3]; FgpuRect rects[4]; } FgpuFrame;

static inline bool fgpuLayoutValid(const FgpuLayout *layout, unsigned kind)
{
    if (!layout || (kind != FGPU_RESOURCE_BO && kind != FGPU_RESOURCE_SURFACE) ||
        !layout->width || layout->width > FGPU_MAX_WIDTH || !layout->height || layout->height > FGPU_MAX_HEIGHT ||
        layout->pixelFormat != FGPU_LAYOUT_BGRA || layout->rowBytes < layout->width * 4 ||
        layout->rowBytes > FGPU_MAX_ROW_BYTES || (layout->rowBytes & 63) ||
        layout->offset > 4096 || (layout->offset & 63) || !layout->bytes || (layout->bytes & 4095) ||
        layout->bytes > (kind == FGPU_RESOURCE_BO ? FGPU_MAX_PRIVATE_BYTES : FGPU_MAX_RESOURCE_BYTES)) return false;
    return layout->offset + (uint64_t)layout->rowBytes * layout->height + 4096 <= layout->bytes;
}

static inline bool fgpuFrameValid(const FgpuLayout *layout, const FgpuFrame *frame)
{
    if (!layout || !frame || !frame->count || frame->count > 4 || frame->reserved[0] ||
        frame->reserved[1] || frame->reserved[2]) return false;
    uint64_t area = 0;
    for (unsigned index = 0; index < 4; index++) {
        const FgpuRect *rect = &frame->rects[index];
        if (index >= frame->count) {
            if (rect->x || rect->y || rect->width || rect->height || rect->color ||
                rect->reserved[0] || rect->reserved[1] || rect->reserved[2]) return false;
            continue;
        }
        if (!rect->width || !rect->height || rect->x >= layout->width || rect->y >= layout->height ||
            rect->width > layout->width - rect->x || rect->height > layout->height - rect->y ||
            rect->reserved[0] || rect->reserved[1] || rect->reserved[2]) return false;
        area += (uint64_t)rect->width * rect->height;
        for (unsigned previous = 0; previous < index; previous++) {
            const FgpuRect *other = &frame->rects[previous];
            if (rect->x < other->x + other->width && other->x < rect->x + rect->width &&
                rect->y < other->y + other->height && other->y < rect->y + rect->height) return false;
        }
    }
    return area == (uint64_t)layout->width * layout->height;
}

static inline uint32_t fgpuFrameWord(const FgpuLayout *layout, const FgpuFrame *frame,
    uint32_t initialColor, uint64_t word)
{
    const uint64_t address = word * 4;
    if (!frame->count || address < layout->offset) return initialColor;
    const uint64_t relative = address - layout->offset;
    const uint64_t vertical = relative / layout->rowBytes;
    const uint32_t horizontal = (uint32_t)(relative % layout->rowBytes) / 4;
    if (vertical >= layout->height || horizontal >= layout->width) return initialColor;
    for (unsigned index = 0; index < frame->count; index++) {
        const FgpuRect *rect = &frame->rects[index];
        if (horizontal >= rect->x && horizontal - rect->x < rect->width &&
            vertical >= rect->y && vertical - rect->y < rect->height) return rect->color;
    }
    return initialColor;
}

