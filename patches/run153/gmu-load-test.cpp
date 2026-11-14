// Host model for the Run118 GMU ITCM/DTCM loader. Runs against the real
// 21H461 gen80200_gmu.bin (argv[1]) plus synthetic images for the refusal paths.
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>
#include <string>
#include "GmuLoadSeq.h"

struct Port {
    std::vector<uint32_t> words;
    unsigned writes = 0;
    unsigned reads = 0;
    Port() : words(0x20000, 0) {}
    uint32_t read(unsigned offset) { reads++; return words.at(offset); }
    void write(unsigned offset, uint32_t value) { writes++; words.at(offset) = value; }
};

struct Builder {
    std::vector<uint8_t> bytes;
    void header(uint32_t addr, uint32_t size, uint32_t type, uint32_t value)
    {
        for (uint32_t word : { addr, size, type, value })
            for (unsigned byte = 0; byte < 4; byte++)
                bytes.push_back(uint8_t(word >> (8 * byte)));
    }
    void payload(uint32_t words, uint32_t seed)
    {
        for (uint32_t index = 0; index < words; index++) {
            uint32_t value = seed + index;
            for (unsigned byte = 0; byte < 4; byte++)
                bytes.push_back(uint8_t(value >> (8 * byte)));
        }
    }
};

static std::vector<uint8_t> readFile(const char *path)
{
    std::vector<uint8_t> out;
    FILE *file = std::fopen(path, "rb");
    assert(file);
    unsigned char buffer[4096];
    size_t got;
    while ((got = std::fread(buffer, 1, sizeof(buffer), file)) > 0)
        out.insert(out.end(), buffer, buffer + got);
    std::fclose(file);
    return out;
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    std::vector<uint8_t> image = readFile(argv[1]);
    assert(image.size() == 114231);

    // 1. The real image: four payload blocks, 127 ITCM words, 16 DTCM words,
    //    one DDR block skipped, and the version block readable from DTCM.
    {
        Port port;
        FairladyGmuLoadSteps steps;
        assert(gmuLoadImage(port, image.data(), image.size(), &steps) == kGmuLoadOk);
        assert(steps.blocks == 6);   // 4 payload blocks plus two 1/2-byte capability records
        assert(steps.itcmWords == 127);
        assert(steps.dtcmWords == 16);
        assert(steps.ddrBlocks == 1 && steps.ddrBytes == 113288);
        assert(steps.expectedCore == 0x50030030u);
        assert(steps.versionCore == 0x50030030u);
        assert(steps.versionCoreDev == 0xffffffffu);
        assert(steps.versionPwr == 0x50000124u);
        assert(steps.versionPwrDev == 0u);
        assert(steps.versionHfi == 0x20070001u);
        assert(steps.matched == 3);
        assert(steps.itcmFirst == 0x10007f80u && steps.itcmReadback == steps.itcmFirst);
        assert(port.writes == 143);
        assert(steps.tcmCheckedWords == 143);
        assert(port.words.at(0x1b400) == 0x10007f80u);
        // DTCM block at 0x10007fdc starts at word 0xff7, so 0xff8 is core.
        assert(port.words.at(0x1c400 + 0xff7) == 0xffffffffu);
        assert(port.words.at(0x1c400 + 0xff8) == 0x50030030u);
        assert(port.words.at(0x1c400 + 0xffc) == 0x20070001u);
        assert(steps.failed == 0xffffffffu);
    }

    // 2. A payload that runs past the buffer is refused, not clamped.
    {
        Builder builder;
        builder.header(0, 8, 0xefbeaddeu, 0xefbeaddeu);
        builder.payload(1, 1);
        Port port;
        FairladyGmuLoadSteps steps;
        assert(gmuLoadImage(port, builder.bytes.data(), builder.bytes.size(), &steps) ==
               kGmuLoadBadImage);
        assert(steps.failed == 0 && steps.faultAddr == 0 && steps.faultSize == 8);
        assert(port.writes == 0);
    }

    // 3. A size that is not a whole number of 32-bit words is consumed but only
    //    its whole words are written, exactly like the vendor's size >> 2.
    {
        Builder builder;
        builder.header(0, 6, 0xefbeaddeu, 0xefbeaddeu);
        for (uint32_t byte : { 0x04u, 0x03u, 0x02u, 0x01u, 0xffu, 0xffu })
            builder.bytes.push_back(uint8_t(byte));
        Port port;
        FairladyGmuLoadSteps steps;
        assert(gmuLoadImage(port, builder.bytes.data(), builder.bytes.size(), &steps) ==
               kGmuLoadOk);
        assert(steps.blocks == 1 && steps.itcmWords == 1 && port.writes == 1);
        assert(port.words.at(0x1b400) == 0x01020304u);
    }

    // 4. A payload outside every VMA is an error and names the block.
    {
        Builder builder;
        builder.header(0, 64, 0xefbeaddeu, 0xefbeaddeu);
        builder.payload(16, 0x5a5a5a5a);
        builder.header(0x80000000u, 64, 0xefbeaddeu, 0xefbeaddeu);
        builder.payload(16, 0xa5a5a5a5);
        Port port;
        FairladyGmuLoadSteps steps;
        assert(gmuLoadImage(port, builder.bytes.data(), builder.bytes.size(), &steps) ==
               kGmuLoadUnknownBlock);
        assert(steps.blocks == 2 && steps.failed == 2);
        assert(steps.faultAddr == 0x80000000u && steps.faultSize == 64);
        assert(steps.itcmWords == 16 && port.writes == 16);
    }

    // 5. A DTCM payload that crosses the 16 KiB boundary is refused.
    {
        Builder builder;
        builder.header(0x10007fdcu, 0x100, 0xefbeaddeu, 0xefbeaddeu);
        builder.payload(0x40, 1);
        Port port;
        FairladyGmuLoadSteps steps;
        assert(gmuLoadImage(port, builder.bytes.data(), builder.bytes.size(), &steps) ==
               kGmuLoadUnknownBlock);
        assert(port.writes == 0);
    }

    // 6. Version-only images (everything size 0) write nothing and claim no match.
    {
        Builder builder;
        builder.header(0, 0, kGmuBlkTypeCoreVer, 0x50030030u);
        builder.header(0, 0, kGmuBlkTypeHfiVer, 0x20070001u);
        Port port;
        FairladyGmuLoadSteps steps;
        assert(gmuLoadImage(port, builder.bytes.data(), builder.bytes.size(), &steps) ==
               kGmuLoadOk);
        assert(steps.blocks == 0 && steps.itcmWords == 0 && steps.dtcmWords == 0);
        assert(steps.matched == 0 && steps.expectedCore == 0x50030030u);
        assert(port.writes == 0);
    }

    // 7. DDR payloads are counted, never written into TCM.
    {
        Builder builder;
        builder.header(0x4000, 4096, 0xefbeaddeu, 0xefbeaddeu);
        builder.payload(1024, 0x11111111);
        builder.header(0x60000000u, 8192, 0xefbeaddeu, 0xefbeaddeu);
        builder.payload(2048, 0x22222222);
        Port port;
        FairladyGmuLoadSteps steps;
        assert(gmuLoadImage(port, builder.bytes.data(), builder.bytes.size(), &steps) ==
               kGmuLoadOk);
        assert(steps.blocks == 2 && steps.ddrBlocks == 2 && steps.ddrBytes == 12288);
        assert(steps.itcmWords == 0 && steps.dtcmWords == 0 && port.writes == 0);
    }

    // 8. Missing or short images are refused before any MMIO.
    {
        Port port;
        FairladyGmuLoadSteps steps;
        assert(gmuLoadImage(port, nullptr, 0, &steps) == kGmuLoadNoImage);
        const uint8_t shortImage[8] = {};
        assert(gmuLoadImage(port, shortImage, sizeof(shortImage), &steps) == kGmuLoadNoImage);
        assert(port.writes == 0 && port.reads == 0);
    }

    {
        struct DeadPort {
            unsigned writes = 0;
            uint32_t read(unsigned) { return 0xffffffffu; }
            void write(unsigned, uint32_t) { writes++; }
        } port;
        FairladyGmuLoadSteps steps;
        assert(gmuLoadImage(port, image.data(), image.size(), &steps) == kGmuLoadReadbackMismatch);
        assert(steps.matched == 0 && steps.faultAddr == 0 && steps.faultSize == 4);
        assert(port.writes == 143);
    }
    {
        struct CorruptPort : Port {
            uint32_t read(unsigned offset)
            {
                const uint32_t value = Port::read(offset);
                return offset == kGmuItcmStart + 50 ? value ^ 1U : value;
            }
        } port;
        FairladyGmuLoadSteps steps;
        assert(gmuLoadImage(port, image.data(), image.size(), &steps) == kGmuLoadReadbackMismatch);
        assert(steps.tcmCheckedWords == 50 && steps.faultAddr == 200 && steps.faultSize == 4);
        assert(!steps.matched && port.writes == 143);
    }

    // 10. The GMU window byte math: word offsets minus mmio_offset must land
    //     inside the DTB gmu@3d37000 window (0x68000 bytes).
    {
        const uint32_t itcmByte = (kGmuItcmStart - kGmuMmioOffsetWords) * 4;
        const uint32_t versionByte = (kGmuDtcmStart + kGmuVersionCoreWord - kGmuMmioOffsetWords) * 4;
        const uint32_t dtcmEnd = (kGmuDtcmStart + 0x1000 - kGmuMmioOffsetWords) * 4;
        assert(kGmuWindowBase - kGmuGpuBase == 0x37000);
        assert(kGmuMmioOffsetWords == 0xdc00);
        assert(itcmByte == 0x36000);
        assert(versionByte == 0x3dfe0);
        assert(dtcmEnd == 0x3e000 && dtcmEnd <= kGmuWindowBytes);
    }

    std::puts("PASS: real gmu.bin blocks, word offsets, DTCM version readback, DDR skip, refusals");
    return 0;
}
