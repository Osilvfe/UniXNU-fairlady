#define main console_test_main
#include "console.c"
#undef main

int main(void)
{
    enum { WIDTH = 1216, HEIGHT = 2640 };
    size_t bytes = WIDTH * HEIGHT * sizeof(uint32_t);
    uint32_t *pixels = calloc(1, bytes);
    uint32_t *snapshot = malloc(bytes);
    assert(pixels && snapshot);
    boot_args args = {.memSize = 0x20000000,
        .Video = {(uintptr_t)pixels, 1, WIDTH * 4, WIDTH, HEIGHT, 32}};
    early_boot_progress_init(&args);
    busy = 1;
    assert(!boot_progress_prepare_scanout() && !scanout_owned);
    busy = 0;
    assert(boot_progress_prepare_scanout() && scanout_owned && framebuffer);
    unsigned initial_barriers = test_barriers;
    unsigned initial_poll = (unsigned)poll_count;
    for (unsigned index = 0; index < WIDTH * HEIGHT; index++) pixels[index] = 0xffab1234;
    memcpy(snapshot, pixels, bytes);
    boot_progress_putc('X');
    boot_progress_stage("stage remains available in RAM");
    boot_progress_root("root remains available in RAM", NULL, 1);
    boot_progress_process_stage(77, "backboardd", "exec process signature accepted");
    poll(NULL, NULL);
    assert(!memcmp(snapshot, pixels, bytes));
    assert(test_barriers == initial_barriers && poll_count == initial_poll);
    assert(!strcmp(root_stage, "root remains available in RAM"));
    assert(!strcmp(stages[(stage_count - 1) % HISTORY], "backboardd[77]: exec process signature accepted"));
    boot_progress_cancel_scanout();
    assert(!scanout_owned);
    boot_progress_stage("copy failure returns console ownership");
    assert(memcmp(snapshot, pixels, bytes));
    assert(boot_progress_prepare_scanout());
    panic_for_test("display panic %u", 65U);
    assert(panic_state && !scanout_owned && !panic_clipped);
    assert(!strcmp(boot_progress_panic_text, "display panic 65"));
    assert(pixels[0] == 0xffff4040);
    assert(!boot_progress_prepare_scanout());
    memcpy(snapshot, pixels, bytes);
    boot_progress_putc('X'); poll(NULL, NULL); boot_progress_stage("late");
    assert(!memcmp(snapshot, pixels, bytes));
    early_boot_progress_init(&args);
    assert(!scanout_owned);
    early_boot_progress_suspend();
    assert(!boot_progress_prepare_scanout());
    free(snapshot); free(pixels);
    puts("PASS: first-frame ownership, silent console/heartbeat, retained RAM progress, failure return and panic takeover");
    return 0;
}
