#pragma once
#include "GpuLayout.h"

enum { GPU_SCANOUT_BAND_ROWS = 256, GPU_SCANOUT_MAX_HEIGHT = 4096,
    GPU_SCANOUT_MAX_BYTES = 32 * 1024 * 1024, GPU_SCANOUT_TRIAL_FRAMES = 64 };

struct FairladyGpuScanoutPlan {
    uint32_t width, height, sourceStride, destinationStride, bands, sourceBias;
    uint64_t sourceBytes, destinationBytes;
};
struct FairladyGpuScanoutBand {
    uint32_t firstRow, rows, sourcePages, destinationPages;
    uint64_t sourceOffset, destinationOffset;
    FgpuLayout source, destination;
};

static inline bool gpuScanoutPlan(uint32_t width, uint32_t height, uint64_t sourceStride,
    uint64_t sourceBytes, uint64_t destinationStride, uint64_t destinationBytes,
    FairladyGpuScanoutPlan *plan)
{
    if (!plan || !width || width > FGPU_MAX_WIDTH || !height || height > GPU_SCANOUT_MAX_HEIGHT ||
        sourceStride < uint64_t(width) * 4 || sourceStride > FGPU_MAX_ROW_BYTES || (sourceStride & 63) ||
        destinationStride < uint64_t(width) * 4 || destinationStride > FGPU_MAX_ROW_BYTES || (destinationStride & 63) ||
        sourceBytes > GPU_SCANOUT_MAX_BYTES || destinationBytes > GPU_SCANOUT_MAX_BYTES ||
        sourceStride * height > sourceBytes || destinationStride * height > destinationBytes ||
        !sourceBytes || (sourceBytes & 4095) || (destinationBytes & 4095)) return false;
    *plan = {width, height, uint32_t(sourceStride), uint32_t(destinationStride),
        (height + GPU_SCANOUT_BAND_ROWS - 1) / GPU_SCANOUT_BAND_ROWS, 0, sourceBytes, destinationBytes};
    return true;
}

static inline bool gpuScanoutBand(const FairladyGpuScanoutPlan &plan, uint32_t index,
    FairladyGpuScanoutBand *band)
{
    if (!band || index >= plan.bands || !plan.bands) return false;
    const uint32_t first = index * GPU_SCANOUT_BAND_ROWS;
    if (first >= plan.height) return false;
    const uint32_t rows = plan.height - first < GPU_SCANOUT_BAND_ROWS ? plan.height - first : GPU_SCANOUT_BAND_ROWS;
    const uint64_t source = plan.sourceBias + uint64_t(plan.sourceStride) * first, destination = uint64_t(plan.destinationStride) * first;
    const uint32_t sourcePages = uint32_t(((source & 4095) + uint64_t(plan.sourceStride) * rows + 4095) / 4096);
    const uint32_t destinationPages = uint32_t(((destination & 4095) + uint64_t(plan.destinationStride) * rows + 4095) / 4096);
    *band = {first, rows, sourcePages, destinationPages, source & ~UINT64_C(4095), destination & ~UINT64_C(4095),
        {plan.width, rows, plan.sourceStride, FGPU_LAYOUT_BGRA, source & 4095, uint64_t(sourcePages + 1) * 4096},
        {plan.width, rows, plan.destinationStride, FGPU_LAYOUT_BGRA, destination & 4095, uint64_t(destinationPages + 1) * 4096}};
    return band->sourceOffset + uint64_t(sourcePages) * 4096 <= plan.sourceBytes &&
        band->destinationOffset + uint64_t(destinationPages) * 4096 <= plan.destinationBytes &&
        fgpuLayoutValid(&band->source, FGPU_RESOURCE_SURFACE) && fgpuLayoutValid(&band->destination, FGPU_RESOURCE_BO);
}

static inline bool gpuScanoutBudget(unsigned sequence, unsigned stamp, unsigned commands, unsigned bands)
{
    return bands && bands <= GPU_SCANOUT_MAX_HEIGHT / GPU_SCANOUT_BAND_ROWS &&
        sequence <= 4095 && bands + 8 <= 4095 - sequence &&
        stamp <= 65535 && bands <= 65535 - stamp && bands <= UINT32_MAX - commands;
}
