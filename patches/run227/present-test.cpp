#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <vector>
#include "GpuPresentCore.h"

int main()
{
    GpuPresentStore store = {};
    std::array<uint32_t, GPU_PRESENT_PIXELS> source;
    const uint32_t colors[8] = {0xffcc77ee, 0xffbada55, 0xff347890, 0xff2468ac,
        0xff13579b, 0xffabcdef, 0xff674521, 0xff112233};
    std::vector<uint32_t> screen(704 * 480, 0xa5a55a5a);
    unsigned panic = 0;
    assert(!gpuPresentDraw(&store, screen.data(), 640, 480, 704, 80, false, &panic));
    source.fill(colors[0]);
    assert(gpuPresentCopy(nullptr, 0, source.data(), colors[0], 1) == GPU_PRESENT_INVALID);
    assert(gpuPresentCopy(&store, 0, nullptr, colors[0], 1) == GPU_PRESENT_INVALID);
    assert(gpuPresentCopy(&store, 4, source.data(), colors[0], 1) == GPU_PRESENT_INVALID);
    assert(gpuPresentCopy(&store, 0, source.data(), colors[0], 0) == GPU_PRESENT_INVALID);
    store.gate = 1;
    assert(gpuPresentCopy(&store, 0, source.data(), colors[0], 1) == GPU_PRESENT_BUSY);
    assert(gpuPresentDraw(&store, screen.data(), 640, 480, 704, 80, false, &panic) == -1);
    store.gate = 0;
    for (unsigned round = 0; round < 8; round++) {
        const unsigned tile = round & 3;
        source.fill(colors[round]);
        const uint32_t oldPixel = store.pixels[tile][0];
        source[1023] ^= 1;
        assert(gpuPresentCopy(&store, tile, source.data(), colors[round], round + 1) == GPU_PRESENT_INVALID);
        assert(store.accepted == round && store.pixels[tile][0] == oldPixel && !store.gate);
        source[1023] ^= 1;
        assert(gpuPresentCopy(&store, tile, source.data(), colors[round], round + 1) == GPU_PRESENT_OK);
        assert(store.accepted == round + 1 && store.fence == round + 1);
        assert(gpuPresentCopy(&store, tile, source.data(), colors[round], round + 1) == GPU_PRESENT_INVALID);
        if (round < 3) assert(!gpuPresentDraw(&store, screen.data(), 640, 480, 704, 80, false, &panic));
    }
    assert(store.mask == 15 && !store.draws);
    assert(gpuPresentCopy(&store, 0, source.data(), colors[7], 9) == GPU_PRESENT_INVALID);
    GpuPresentLayout layout = {};
    assert(gpuPresentLayout(640, 480, 704, 80, &layout));
    assert(gpuPresentDraw(&store, screen.data(), 640, 480, 704, 80, false, &panic) == 1);
    for (unsigned vertical = 0; vertical < 480; vertical++) {
        for (unsigned horizontal = 0; horizontal < 704; horizontal++) {
            uint32_t expected = 0xa5a55a5a;
            for (unsigned tile = 0; tile < 4; tile++) {
                const unsigned left = layout.x + tile * (layout.side + layout.gap);
                if (vertical >= layout.y && vertical < layout.y + layout.side &&
                    horizontal >= left && horizontal < left + layout.side) expected = colors[tile + 4];
            }
            assert(screen[vertical * 704 + horizontal] == expected);
        }
    }
    assert(store.draws == 1 && store.drawnGeneration == 8);
    assert(!gpuPresentDraw(&store, screen.data(), 640, 480, 704, 80, false, &panic));
    std::fill(screen.begin(), screen.end(), 0x11223344);
    assert(gpuPresentDraw(&store, screen.data(), 640, 480, 704, 80, true, &panic) == 1 && store.draws == 2);
    panic = 1;
    const auto saved = screen;
    assert(!gpuPresentDraw(&store, screen.data(), 640, 480, 704, 80, true, &panic));
    assert(saved == screen && !store.gate && store.draws == 2);
    panic = 0;
    for (unsigned invalid : {0U, 128U, UINT32_MAX}) {
        assert(!gpuPresentDraw(&store, screen.data(), invalid, 480, 704, 80, true, &panic));
        assert(!gpuPresentDraw(&store, screen.data(), 640, invalid, 704, 80, true, &panic));
        assert(!gpuPresentDraw(&store, screen.data(), 640, 480, invalid, 80, true, &panic));
    }
    assert(!gpuPresentDraw(&store, screen.data(), 640, 480, 704, UINT32_MAX, true, &panic));
    assert(!gpuPresentDraw(&store, nullptr, 640, 480, 704, 80, true, &panic));
    auto *unaligned = reinterpret_cast<volatile uint32_t *>(reinterpret_cast<uintptr_t>(screen.data()) + 1);
    assert(!gpuPresentDraw(&store, unaligned, 640, 480, 704, 80, true, &panic));
    assert(gpuPresentLayout(1216, 2640, 1216, 320, &layout));
    std::vector<uint32_t> native(1216 * 2640, 0xff101010);
    assert(gpuPresentDraw(&store, native.data(), 1216, 2640, 1216, 320, true, &panic) == 1);
    FILE *preview = fopen("present-preview.ppm", "wb");
    assert(preview);
    fprintf(preview, "P6\n1216 2640\n255\n");
    for (uint32_t pixel : native) {
        const unsigned char bytes[3] = {static_cast<unsigned char>(pixel >> 16),
            static_cast<unsigned char>(pixel >> 8), static_cast<unsigned char>(pixel)};
        assert(fwrite(bytes, 1, sizeof(bytes), preview) == sizeof(bytes));
    }
    assert(!fclose(preview));
    puts("PASS: actual present core: eight transactional GPU-pixel snapshots, no partial publish, bounded scaled CPU copy, padding/outside guards, idle skip, scanout replay, panic priority and native-size preview");
}

