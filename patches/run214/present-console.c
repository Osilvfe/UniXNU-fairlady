#include "present-fixture.c"

extern int FairladyGpuPresentCopy(unsigned, const volatile uint32_t *, uint32_t, uint64_t);
extern void fairlady_gpu_present_status(uint32_t *, uint32_t *);

int main(void)
{
    enum { WIDTH = 1216, HEIGHT = 2640, STRIDE = 1224, GUARD = 16 };
    const size_t words = (size_t)STRIDE * HEIGHT;
    uint32_t *allocation = malloc((words + 2 * GUARD) * sizeof(uint32_t));
    assert(allocation);
    for (size_t index = 0; index < words + 2 * GUARD; index++) allocation[index] = 0xa5a55a5a;
    uint32_t *pixels = allocation + GUARD;
    boot_args arguments = {.memSize = UINT64_C(4) * 1024 * 1024 * 1024,
        .Video = {(uintptr_t)pixels, 1, STRIDE * 4, WIDTH, HEIGHT, 32}};
    early_boot_progress_init(&arguments);
    const uint32_t colors[8] = {0xffcc77ee, 0xffbada55, 0xff347890, 0xff2468ac,
        0xff13579b, 0xffabcdef, 0xff674521, 0xff112233};
    uint32_t source[1024];
    for (unsigned round = 0; round < 8; round++) {
        for (unsigned index = 0; index < 1024; index++) source[index] = colors[round];
        assert(!FairladyGpuPresentCopy(round & 3, source, colors[round], round + 1));
    }
    for (size_t index = 0; index < words; index++) pixels[index] = 0xff101010;
    scanout_overlay();
    uint32_t accepted = 0, draws = 0;
    fairlady_gpu_present_status(&accepted, &draws);
    assert(accepted == 8 && draws == 1 && !scanout_gate && !busy);
    for (unsigned tile = 0; tile < 4; tile++)
        assert(pixels[(HEIGHT * 3 / 5) * STRIDE + 340 + tile * 136] == colors[tile + 4]);
    for (size_t index = 0; index < words; index++) pixels[index] = 0xff202020;
    scanout_gate = 2;
    scanout_overlay();
    fairlady_gpu_present_status(&accepted, &draws);
    assert(draws == 1 && pixels[(HEIGHT * 3 / 5) * STRIDE + 340] == 0xff202020);
    scanout_gate = 0;
    assert(boot_progress_prepare_scanout());
    boot_progress_scanout_complete();
    fairlady_gpu_present_status(&accepted, &draws);
    assert(draws == 2 && !scanout_gate && !busy);
    assert(pixels[(HEIGHT * 3 / 5) * STRIDE + 340] == colors[4]);
    panic_state = 1;
    pixels[(HEIGHT * 3 / 5) * STRIDE + 340] = 0xff303030;
    boot_progress_scanout_complete();
    scanout_overlay();
    fairlady_gpu_present_status(&accepted, &draws);
    assert(draws == 2 && pixels[(HEIGHT * 3 / 5) * STRIDE + 340] == 0xff303030);
    for (unsigned index = 0; index < GUARD; index++)
        assert(allocation[index] == 0xa5a55a5a && allocation[GUARD + words + index] == 0xa5a55a5a);
    for (unsigned vertical = 0; vertical < HEIGHT; vertical++)
        for (unsigned horizontal = WIDTH; horizontal < STRIDE; horizontal++)
            assert(pixels[(size_t)vertical * STRIDE + horizontal] == 0xff202020);
    free(allocation);
    puts("PASS: actual BootProgress and actual presentation backend: early visible copy, scanout exclusion, post-compositor replay, panic exclusion and native framebuffer guards/padding");
}

