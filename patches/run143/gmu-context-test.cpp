#include <cassert>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>
#include "GmuContext.h"

static void writeWord(std::vector<uint8_t> &image, size_t index, uint32_t value)
{
    for (unsigned byte = 0; byte < 4; byte++) image.at(index * 4 + byte) = uint8_t(value >> (byte * 8));
}

struct Vrb {
    std::vector<uint32_t> data = std::vector<uint32_t>(1024);
    unsigned refused = ~0U, writes = 0;
    Vrb() { data[0] = 1024; data[2] = 0x60019000; }
    uint32_t vrbRead(unsigned index) { return data.at(index); }
    void vrbWrite(unsigned index, uint32_t value) { writes++; if (index != refused) data.at(index) = value; }
    void fence() {}
};

int main(int argc, char **argv)
{
    assert(argc == 2);
    std::ifstream file(argv[1], std::ios::binary);
    const std::vector<uint8_t> image((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    assert(image.size() > 0x10000);
    FairladyGmuContext context;
    for (unsigned mask = 1; mask < 15; mask++) {
        unsigned count = 0;
        for (unsigned bit = 0; bit < 4; bit++) count += (mask >> bit) & 1U;
        assert(!gmuPrepareContext(image.data(), image.size(), mask, &context));
        assert(context.slices == mask && context.count == count && context.tableVersion == 2);
        assert(context.baseKiB == 1276 && context.aqeKiB == 16);
        assert(context.gmemKiB == count * 6144 && context.totalKiB == 1276 + count * 6144);
        Vrb vrb;
        assert(gmuPublishContext(vrb, context) && vrb.writes == 4);
        assert(vrb.data[4] == 6500 && vrb.data[10] == context.totalKiB && vrb.data[11] == 16);
        assert(vrb.data[12] == context.gmemKiB && vrb.data[0] == 1024 && vrb.data[2] == 0x60019000);
    }
    for (uint32_t mask : {0U, 15U, 0xffffffffU})
        assert(gmuPrepareContext(image.data(), image.size(), mask, &context) == 1);
    assert(!gmuPrepareContext(image.data(), image.size(), 0xa0000007, &context) && context.totalKiB == 19708);
    std::vector<uint8_t> unaligned(1, 0);
    unaligned.insert(unaligned.end(), image.begin(), image.end());
    assert(!gmuPrepareContext(unaligned.data() + 1, image.size(), 7, &context));
    const unsigned start = (gmuContextWord(image.data(), 7) & 0xffffffU) + 1;
    unsigned selected = 0;
    for (unsigned index = 0; index < 12; index++)
        if (gmuContextWord(image.data(), start + 4 + index * 3) == 0x80020000) selected = start + 4 + index * 3;
    assert(selected);
    for (unsigned failure = 0; failure < 11; failure++) {
        auto bad = image;
        if (failure == 0) writeWord(bad, 6, 0);
        if (failure == 1) writeWord(bad, 7, 0xffffff);
        if (failure == 2) writeWord(bad, start, 3);
        if (failure == 3) writeWord(bad, start + 1, 0xffff0003);
        if (failure == 4) writeWord(bad, start + 1, 0x000c0002);
        if (failure == 5) writeWord(bad, selected, 0x90020000);
        if (failure == 6) writeWord(bad, selected + 1, 0xffffffffU);
        if (failure == 7) writeWord(bad, selected + 2, 0);
        if (failure == 8) writeWord(bad, start + 4, 0x80020000);
        if (failure == 9) bad.resize((start + 4 + 12 * 3) * 4 - 4);
        if (failure == 10) bad.pop_back();
        assert(gmuPrepareContext(bad.data(), bad.size(), 7, &context));
    }
    for (size_t bytes = 0; bytes < 8 * 4; bytes++)
        assert(gmuPrepareContext(image.data(), bytes, 7, &context));
    assert(!gmuPrepareContext(image.data(), image.size(), 7, &context));
    for (unsigned failure = 0; failure < 4; failure++) {
        Vrb bad;
        if (failure == 0) bad.data[0] = 0;
        if (failure == 1) bad.data[2] = 0;
        if (failure == 2) bad.data[2] |= 1;
        if (failure == 3) bad.data[2] = 0xfffff000;
        auto current = context;
        assert(!gmuPublishContext(bad, current) && !bad.writes);
    }
    for (unsigned index : {4U, 10U, 11U, 12U}) {
        Vrb bad; bad.refused = index;
        auto current = context;
        assert(!gmuPublishContext(bad, current) && current.result == 10);
    }
    puts("PASS: real stripped SQE v0.2 context metadata, all14 live slice masks, VRB readback, unaligned input and truncated/duplicate/overflow/version refusal");
}
