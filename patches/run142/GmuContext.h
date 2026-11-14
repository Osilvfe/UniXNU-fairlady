#pragma once
#include <stddef.h>
#include <stdint.h>

struct FairladyGmuContext {
    uint32_t slices, count, tableVersion, tableOffset, baseKiB, totalKiB, aqeKiB, gmemKiB;
    int result;
};

static inline uint32_t gmuContextWord(const uint8_t *image, size_t index)
{
    const uint8_t *bytes = image + index * 4;
    return uint32_t(bytes[0]) | (uint32_t(bytes[1]) << 8) |
        (uint32_t(bytes[2]) << 16) | (uint32_t(bytes[3]) << 24);
}

static inline int gmuPrepareContext(const uint8_t *image, size_t bytes,
    uint32_t rawSlices, FairladyGmuContext *report)
{
    *report = {};
    report->slices = rawSlices & 15U;
    for (unsigned bit = 0; bit < 4; bit++) report->count += (report->slices >> bit) & 1U;
    if (rawSlices == 0xffffffffU || !report->count || report->count > 3) return report->result = 1;
    report->gmemKiB = report->count * 6144;
    if (!image || bytes < 8 * 4 || (bytes & 3U)) return report->result = 2;
    image += 4;
    const size_t words = bytes / 4 - 1;
    if ((gmuContextWord(image, 5) & 0xffffffU) != 0xaddedU) return report->result = 3;
    const unsigned start = gmuContextWord(image, 6) & 0xffffffU;
    if (start > words || words - start < 4) return report->result = 4;
    report->tableOffset = start;
    report->tableVersion = gmuContextWord(image, start);
    if (report->tableVersion > 2) return report->result = 5;
    const uint32_t layout = gmuContextWord(image, start + 1);
    const unsigned stride = layout & 0xffffU, count = layout >> 16;
    if (stride < 3 || stride > 64 || !count || count > 64 ||
        uint64_t(count) * stride > words - start - 4) return report->result = 6;
    unsigned matches = 0;
    for (unsigned index = 0; index < count; index++) {
        const unsigned at = start + 4 + index * stride;
        const uint32_t hardware = gmuContextWord(image, at);
        if ((hardware >> 28) != 8 || ((hardware >> 16) & 0xfffU) != 2) continue;
        report->baseKiB = gmuContextWord(image, at + 1);
        report->aqeKiB = gmuContextWord(image, at + 2);
        matches++;
    }
    if (matches != 1) return report->result = 7;
    if (!report->baseKiB || report->baseKiB > 65536 || !report->aqeKiB || report->aqeKiB > 4096)
        return report->result = 8;
    const uint64_t total = uint64_t(report->baseKiB) + (report->tableVersion >= 2 ? report->gmemKiB : 0);
    if (total > 65536) return report->result = 8;
    report->totalKiB = uint32_t((total + 3) & ~3ULL);
    report->aqeKiB = (report->aqeKiB + 3) & ~3U;
    return 0;
}

template <class Port>
static bool gmuPublishContext(Port &port, FairladyGmuContext &context)
{
    const uint32_t trace = port.vrbRead(2);
    if (context.result || !context.totalKiB || !context.aqeKiB || !context.gmemKiB ||
        port.vrbRead(0) != 1024 || (trace & 4095U) || trace < 0x60000000U ||
        trace > 0x7fffc000U) { context.result = 9; return false; }
    const unsigned indices[] = {4, 10, 11, 12};
    const uint32_t values[] = {6500, context.totalKiB, context.aqeKiB, context.gmemKiB};
    for (unsigned index = 0; index < 4; index++) port.vrbWrite(indices[index], values[index]);
    port.fence();
    for (unsigned index = 0; index < 4; index++)
        if (port.vrbRead(indices[index]) != values[index]) { context.result = 10; return false; }
    return true;
}
