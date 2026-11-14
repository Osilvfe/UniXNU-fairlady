#define XNU_FAIRLADY_LSD_ACTIVITY 1
#define XNU_FAIRLADY_LSD_TRACE 1
#define XNU_FAIRLADY_UI_ROLE_PROBE 1
#define main console_test_main
#include "console.c"
#undef main

volatile unsigned native_ui_passes;

static void observe(int error)
{
    uint64_t arguments[6] = {0x100008000ULL};
    uint64_t original[6];
    memcpy(original, arguments, sizeof(original));
    boot_progress_lsd_syscall(5, arguments, error ? (uint64_t)error : 12, error);
    assert(!memcmp(original, arguments, sizeof(original)));
}

int main(void)
{
    const char *path = "/private/var/mobile/Library/Caches/actual-seeding.csstore";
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
    arm_saved_state_t registers = {.bits = 64, .pc = 0x1c2611538,
                                   .sp = 0x100002000ULL, .fp = 0x100002000ULL};
    arm_saved_state_t original = registers;
    test_saved_state = &registers;
    snprintf(test_process_name, sizeof(test_process_name), "lsd");
    lsd_trace_reset();
    for (unsigned index = 0; index < LSD_TRACE_LIMIT; index++) observe(0);
    assert(lsd_trace.captured == 512 && !lsd_active.valid && !lsd_live_captures);
    native_ui_passes = 20;
    observe(0);
    assert(lsd_live_captures == 1 && lsd_active.valid && lsd_active.generation == 1);
    assert(lsd_active.count == 16 && !lsd_active.frame_error && lsd_active.pass == 20);
    assert(lsd_active.pc == registers.pc && lsd_active.slide == test_task.task_shared_region_slide);
    assert(!memcmp(&original, &registers, sizeof(original)) && strstr(lsd_active.path, ".csstore"));
    unsigned reads = test_copy_calls;
    observe(0);
    assert(lsd_trace.dropped == 1 && test_copy_calls == reads);
    char line[96];
    for (unsigned page = 0; page < 4; page++) {
        native_ui_passes = 20 + page;
        if (page) observe(0);
        assert(lsd_active.generation == 1);
        lsd_activity_line(1, line, sizeof(line));
        char expected[16];
        snprintf(expected, sizeof(expected), "b%u ", page * 4);
        assert(strstr(line, expected));
    }
    native_ui_passes = 24;
    observe(0);
    assert(lsd_active.generation == 2);
    observe(EACCES);
    assert(lsd_hard_captures == 1 && lsd_active.generation == 3 && lsd_active.error == EACCES);
    lsd_trace_line(2, line, sizeof(line));
    assert(strstr(line, "HARD sc=5 e=13"));
    observe(EROFS);
    assert(strstr(lsd_first_hard, "e=13"));
    unsigned generation = lsd_active.generation;
    lsd_active.capturing = 1;
    lsd_activity_capture(5, 0, "must not publish over pending reader", 1);
    assert(lsd_active.generation == generation);
    lsd_active.capturing = 0;
    registers.fp++;
    native_ui_passes += 4; observe(0); assert(lsd_active.frame_error == 1);
    registers.fp = 0x100003000ULL;
    native_ui_passes += 4; observe(0); assert(lsd_active.frame_error == 2);
    registers.fp = 0x100002000ULL;
    frames[0][1] = 0;
    native_ui_passes += 4; observe(0); assert(lsd_active.frame_error == 3);
    frames[0][1] = 0x180010000ULL; frames[0][0] = registers.fp;
    native_ui_passes += 4; observe(0); assert(lsd_active.frame_error == 4);
    frames[0][0] = registers.fp + 16;
    while (lsd_hard_captures < LSD_HARD_LIMIT) observe(ENOSPC);
    reads = test_copy_calls; observe(ENOSPC);
    assert(lsd_hard_captures == 16 && test_copy_calls == reads);
    while (lsd_live_captures < LSD_LIVE_LIMIT) { native_ui_passes++; observe(0); }
    reads = test_copy_calls;
    native_ui_passes++; observe(0);
    assert(lsd_live_captures == 64 && test_copy_calls == reads);
    boot_progress_exit(74, "installd", 6, 2, 6);
    boot_progress_exit(75, "installd", 9, 1, 9);
    assert(lsd_install_exit.count == 2 && lsd_install_exit.failures == 2 && lsd_install_exit.pid == 74);
    lsd_activity_line(2, line, sizeof(line));
    assert(strstr(line, "IN EXIT p=74 X=2 E=2 st=6"));
    generation = lsd_active.generation;
    panic_state = 1; observe(EIO); assert(lsd_active.generation == generation); panic_state = 0;
    lsd_trace_reset();
    assert(!lsd_active.valid && !lsd_live_captures && !lsd_hard_captures && !lsd_install_exit.count);
    assert(!lsd_first_hard[0] && !lsd_recent_path[0]);
    puts("PASS: actual syscall-thread capture, unchanged state/args, bounded warm/live/hard budgets, four-page retention, blocked-reader gate, frame faults and installer exits");
}
