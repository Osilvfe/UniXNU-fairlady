#pragma once
#include <cassert>
#include <map>
#include <stdint.h>

struct TableDatabase {
    std::map<unsigned, uint32_t> data;
    TableDatabase()
    {
        data[4] = 0x0c0330db;
        data[8] = 3;
        data[12] = (4U << 16) | 512;
        data[24] = 5 | (256U << 16);
        data[28] = (4U << 16) | 1024;
        const uint32_t ids[][2] = {{0x6c2e7863, 0x6c76}, {0x6c2e786d, 0x6c76},
            {0x2e786667, 0x006c766c}, {0x63786d67, 0x6c766c2e}};
        const uint32_t levels[] = {0, 16, 48, 52, 56, 64, 128, 192, 256, 320, 384, 416, 448, 512, 0, 0};
        for (unsigned rail = 0; rail < 4; rail++) {
            const unsigned at = 144 + rail * 24;
            data[at] = ids[rail][0]; data[at + 4] = ids[rail][1];
            data[at + 16] = 0x30000 + rail * 4;
            data[at + 20] = (rail * 32 << 16) | 32;
            for (unsigned index = 0; index < 16; index += 2)
                data[656 + rail * 32 + index * 2] = levels[index] | (levels[index + 1] << 16);
        }
        const uint32_t bcmIds[] = {0x00304853, 0x0030434d, 0x00564341, 0x00304e43};
        const uint32_t widths[] = {16, 4, 1, 4}, vcds[] = {0, 1, 1, 2};
        for (unsigned index = 0; index < 4; index++) {
            const unsigned at = 400 + index * 24;
            data[at] = bcmIds[index];
            data[at + 16] = 0x50000 + index * 4;
            data[at + 20] = (index * 8 << 16) | 8;
            data[1168 + index * 8] = 1000;
            data[1172 + index * 8] = widths[index] | (vcds[index] << 16);
        }
    }
    uint32_t databaseRead(unsigned offset)
    {
        assert(!(offset & 3U) && offset < 0x20000);
        return data[offset];
    }
};
