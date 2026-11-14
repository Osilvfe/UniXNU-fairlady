#pragma once
#include <stdint.h>
#include <stdbool.h>

enum { FGPU_PATTERN_PIXELS = 1024, FGPU_PATTERN_PARTS = 4 };
typedef struct { uint32_t parts, colors[FGPU_PATTERN_PARTS]; } FgpuPattern;

static inline FgpuPattern fgpuUniformPattern(uint32_t color)
{
    const FgpuPattern pattern = {1, {color, 0, 0, 0}};
    return pattern;
}

static inline bool fgpuPatternValid(const FgpuPattern *pattern)
{
    if (!pattern || !pattern->parts || pattern->parts > FGPU_PATTERN_PARTS) return false;
    for (unsigned part = pattern->parts; part < FGPU_PATTERN_PARTS; part++)
        if (pattern->colors[part]) return false;
    return true;
}

static inline unsigned fgpuPatternFirst(unsigned parts, unsigned part)
{
    return FGPU_PATTERN_PIXELS * part / parts;
}

static inline unsigned fgpuPatternCount(unsigned parts, unsigned part)
{
    return fgpuPatternFirst(parts, part + 1) - fgpuPatternFirst(parts, part);
}

static inline uint32_t fgpuPatternPixel(const FgpuPattern *pattern, unsigned pixel)
{
    for (unsigned part = 0; part < pattern->parts; part++)
        if (pixel < fgpuPatternFirst(pattern->parts, part + 1)) return pattern->colors[part];
    return 0;
}

