#define main console_test_main
#include "console.c"
#undef main

volatile unsigned native_ui_passes;

static void observe(unsigned code, int error, uint64_t result)
{
    uint64_t arguments[6] = {0x100008000ULL, 0};
    uint64_t before[6];
    memcpy(before, arguments, sizeof(before));
    boot_progress_lsd_syscall(code, arguments, result, error);
    assert(!memcmp(before, arguments, sizeof(before)));
}

int main(void)
{
    const char *path = "/private/var/mobile/Library/Caches/real-seeding.csstore";
    test_regions[0].address = 0x100008000ULL;
    test_regions[0].size = strlen(path) + 1;
    test_regions[0].backing = path;
    uint64_t frames[16][2];
    for (unsigned index = 0; index < 16; index++) {
        frames[index][0] = index == 15 ? 0 : 0x100002000ULL + (index + 1) * 16;
        frames[index][1] = 0x180010000ULL + index * 4;
    }
    test_regions[1].address = 0x100002000ULL;
    test_regions[1].size = sizeof(frames);
    test_regions[1].backing = frames;
    arm_saved_state_t registers = {.bits = 64, .pc = 0x1cb7808c0,
                                   .sp = 0x100002000ULL, .fp = 0x100002000ULL};
    arm_saved_state_t before = registers;
    test_saved_state = &registers;
    snprintf(test_process_name, sizeof(test_process_name), "lsd");
    lsd_trace_reset();
    for (unsigned index = 0; index < 512; index++) observe(5, 0, 4);
    for (unsigned pass = 1; pass <= 64; pass++) {
        native_ui_passes = pass; observe(5, 0, 4);
    }
    assert(lsd_live_captures == 64);
    unsigned reads = test_copy_calls;
    for (unsigned pass = 65; pass <= 67; pass++) {
        native_ui_passes = pass; observe(5, 0, 4);
    }
    assert(test_copy_calls == reads);
    for (unsigned pass = 68; pass <= 1600; pass++) {
        native_ui_passes = pass; observe(5, 0, 4);
    }
    assert(lsd_live_captures == 448 && lsd_recent_pass == 1600);
    unsigned generation = lsd_active.generation;
    for (unsigned page = 0; page < 4; page++) {
        char line[96], expected[16];
        native_ui_passes = 1600 + page;
        lsd_activity_line(1, line, sizeof(line));
        snprintf(expected, sizeof(expected), "b%u ", page * 4);
        assert(strstr(line, expected));
        observe(5, 0, 4);
        assert(lsd_active.generation == generation);
    }
    char line[96];
    lsd_trace_line(0, line, sizeof(line));
    assert(strstr(line, "FSage=3"));
    lsd_activity_line(0, line, sizeof(line));
    assert(strstr(line, "age=3") && strstr(line, "+=362000"));
    native_ui_passes = 1604; observe(5, 0, 4);
    assert(lsd_active.generation == generation + 1 && lsd_live_captures == 449);
    uint64_t arguments[6] = {9, 0, 128};
    reads = test_copy_calls;
    boot_progress_lsd_syscall(397, arguments, 128, 0);
    boot_progress_lsd_syscall(95, arguments, 0, 0);
    assert(lsd_io.writes == 1 && lsd_io.bytes == 128 && lsd_io.syncs == 1);
    assert(!lsd_io.failures && test_copy_calls == reads);
    boot_progress_lsd_syscall(4, arguments, EPIPE, EPIPE);
    assert(lsd_io.retained == 1 && lsd_io.error == EPIPE && !lsd_io.hard);
    boot_progress_lsd_syscall(201, arguments, ENOSPC, ENOSPC);
    assert(lsd_io.retained == 2 && lsd_io.error == ENOSPC && lsd_io.hard);
    lsd_io_progress_line(line, sizeof(line));
    assert(strstr(line, "IOERR sc=201 fd=9 cmd=0 e=28"));
    reads = test_copy_calls;
    for (unsigned index = 0; index < 10000; index++)
        boot_progress_lsd_syscall(95, arguments, EIO, EIO);
    assert(lsd_io.retained == 2 && lsd_io.error == ENOSPC && test_copy_calls == reads);
    unsigned syncs = (unsigned)lsd_io.syncs;
    arguments[1] = 1; boot_progress_lsd_syscall(92, arguments, 0, 0);
    assert(lsd_io.syncs == syncs);
    arguments[1] = 51; boot_progress_lsd_syscall(92, arguments, 0, 0);
    assert(lsd_io.syncs == syncs + 1);
    snprintf(test_process_name, sizeof(test_process_name), "other");
    uint64_t failures = lsd_io.failures;
    boot_progress_lsd_syscall(4, arguments, EIO, EIO);
    assert(lsd_io.failures == failures);
    snprintf(test_process_name, sizeof(test_process_name), "lsd");
    panic_state = 1; boot_progress_lsd_syscall(4, arguments, EIO, EIO);
    assert(lsd_io.failures == failures); panic_state = 0;
    assert(!memcmp(&registers, &before, sizeof(before)));
    lsd_trace_reset();
    assert(!lsd_io.valid && !lsd_io.failures && !lsd_recent_valid);
    lsd_live_started = 1; lsd_live_pass = UINT32_MAX - 1; lsd_live_captures = 64;
    native_ui_passes = 1; assert(!lsd_activity_claim(0));
    native_ui_passes = 2; assert(lsd_activity_claim(0) == 1);
    lsd_live_captures = UINT32_MAX; native_ui_passes += 4;
    assert(lsd_activity_claim(0) == 1 && lsd_live_captures == UINT32_MAX);
    puts("PASS: longrun beyond 64 samples, four-page retention, ages, fd-only I/O observation, two first-error stacks, no result/register mutation, wrap and panic");
}
