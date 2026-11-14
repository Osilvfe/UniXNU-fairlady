#pragma once
#include "GpuComposeWire.h"

static inline uint32_t fgpuProbeSourcePixel(unsigned source, uint32_t horizontal, uint32_t vertical)
{
    if (!source) {
        const uint32_t palette[4] = {0xff203040, 0xff405020, 0xff204060, 0xff604020};
        return palette[((horizontal / 32) + (vertical / 32)) & 3];
    }
    const unsigned band = ((horizontal / 32) + (vertical / 32)) % 3;
    const uint32_t alpha = band == 0 ? 0 : band == 1 ? 128 : 255;
    return (alpha << 24) | (alpha << 16) | ((alpha / 2) << 8);
}

static inline FgpuLayer fgpuProbeLayer(unsigned index, uint32_t source)
{
    const FgpuLayer layers[4] = {
        {source, 0, 0, 0, 0, 512, 384, FGPU_LAYER_COPY},
        {source, 16, 24, 64, 48, 256, 192, FGPU_LAYER_OVER},
        {source, 192, 128, 208, 144, 112, 96, FGPU_LAYER_OVER},
        {source, 32, 32, 360, 16, 128, 128, FGPU_LAYER_OVER}
    };
    return layers[index];
}

static inline uint32_t fgpuProbeScenePixel(unsigned count, uint32_t horizontal, uint32_t vertical)
{
    uint32_t value = fgpuProbeSourcePixel(0, horizontal, vertical);
    for (unsigned index = 1; index < count; index++) {
        const FgpuLayer layer = fgpuProbeLayer(index, 1);
        if (horizontal < layer.x || vertical < layer.y || horizontal - layer.x >= layer.width || vertical - layer.y >= layer.height) continue;
        value = fgpuOver(fgpuProbeSourcePixel(1, layer.sourceX + horizontal - layer.x, layer.sourceY + vertical - layer.y), value);
    }
    return value;
}

