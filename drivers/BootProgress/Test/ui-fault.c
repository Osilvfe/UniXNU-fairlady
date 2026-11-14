#define main console_test_main
#include "console.c"
#undef main

int main(void)
{
    enum { WIDTH = 1216, HEIGHT = 2640 };
    uint32_t *pixels = calloc(WIDTH * HEIGHT, sizeof(*pixels));
    assert(pixels);
    boot_args args = {.memSize = 0x20000000,
        .Video = {(uintptr_t)pixels, 1, WIDTH * 4, WIDTH, HEIGHT, 32}};
    early_boot_progress_init(&args);
    uint32_t instruction = 0xd4200000;
    _Alignas(16) uint64_t frames[12] = {0};
    for (unsigned index = 0; index < 6; index++) {
        frames[index * 2] = index < 5 ? (uintptr_t)(frames + index * 2 + 2) : 0;
        frames[index * 2 + 1] = 0x1d1230000ULL + index * 0x40;
    }
    uint64_t image = 0x100123000ULL;
    struct { uint32_t version, count; uint64_t array; } images = {15, 1, (uintptr_t)&image};
    test_regions[0].address = (uintptr_t)&instruction; test_regions[0].size = sizeof(instruction);
    test_regions[1].address = (uintptr_t)frames; test_regions[1].size = sizeof(frames);
    test_regions[2].address = (uintptr_t)&images; test_regions[2].size = sizeof(images);
    test_regions[3].address = (uintptr_t)&image; test_regions[3].size = sizeof(image);
    test_task.images = (uintptr_t)&images;
    arm_saved_state_t state = {.bits = 64, .pc = (uintptr_t)&instruction,
        .lr = 0x1d1123456ULL, .sp = (uintptr_t)frames, .fp = (uintptr_t)frames};
    arm_saved_state_t before = state;
    strcpy(test_process_name, "SpringBoard");
    boot_progress_user_breakpoint(&state, 0xf2000000);
    assert(!test_copy_calls && user_trap.valid && !user_trap.complete && !ui_fault_ready());
    test_interrupts_enabled = 0;
    boot_progress_exit(106, "SpringBoard", 5, 2, 5);
    assert(!test_copy_calls && !ui_fault_claims[1]);
    test_interrupts_enabled = 1;
    boot_progress_exit(107, "SpringBoard", 5, 2, 5);
    assert(!test_copy_calls && !ui_fault_claims[1]);
    unsigned row_before = row, column_before = column, barriers = test_barriers;
    boot_progress_exit(106, "SpringBoard", 5, 2, 5);
    assert(ui_fault_ready() && ui_faults[1].valid && ui_faults[1].pid == 106);
    assert(ui_faults[1].esr == 0xf2000000 && ui_faults[1].instruction == instruction);
    assert(ui_faults[1].frame_count == 6 && !ui_faults[1].frame_error);
    assert(ui_faults[1].image == image && !ui_faults[1].image_error);
    assert(!memcmp(&before, &state, sizeof(state)) && !fault_lock);
    assert(row == row_before && column == column_before && test_barriers == barriers);
    struct UserTrapState first = ui_faults[1];
    unsigned reads = test_copy_calls;
    state.pc = 1; boot_progress_user_breakpoint(&state, 0xf2000001);
    boot_progress_exit(106, "SpringBoard", 5, 2, 5);
    assert(test_copy_calls == reads && !memcmp(&first, &ui_faults[1], sizeof(first)));
    strcpy(test_process_name, "backboardd"); test_process_pid = 108;
    state = before; test_saved_state = &state;
    boot_progress_exit(108, "backboardd", 6, 2, 6);
    assert(ui_faults[0].valid && ui_faults[0].signal == 6 && !ui_faults[0].esr);
    assert(ui_faults[0].pc == state.pc && ui_faults[0].frame_count == 6);
    char line[96];
    for (unsigned index = 0; index < 8; index++) {
        user_fault_line(index, line, sizeof(line));
        assert(line[0]);
    }
    reads = test_copy_calls; panic_state = 1;
    boot_progress_user_abort(&state, 0x92000006, 0xdeadbeef);
    boot_progress_exit(108, "backboardd", 6, 2, 6);
    assert(test_copy_calls == reads);
    early_boot_progress_init(&args);
    fault_lock = 1;
    boot_progress_user_breakpoint(&state, 0xf2000000);
    assert(fault_lock && fault_dropped == 1 && !fault_count && test_copy_calls == reads);
    fault_lock = 0;
    for (unsigned index = 0; index < USER_FAULT_HISTORY + 1; index++) {
        test_process_pid = 200 + index;
        boot_progress_user_abort(&state, 0x92000006, 0xdeadbeef);
    }
    assert(test_copy_calls == reads && fault_count == USER_FAULT_HISTORY + 1);
    test_process_pid = 200;
    state.pc = 1; state.fp += 8; test_task.images = 0;
    boot_progress_exit(200, "backboardd", 6, 2, 6);
    assert(ui_faults[0].valid && !ui_faults[0].esr && !ui_faults[0].far);
    assert(ui_faults[0].instruction_error == EFAULT && ui_faults[0].frame_error == EINVAL);
    assert(ui_faults[0].image_error == EINVAL);
    early_boot_progress_init(&args);
    assert(!ui_fault_ready() && !fault_count && !ui_fault_claims[0] && !ui_fault_claims[1]);
    free(pixels);
    puts("PASS: zero trap-time user reads, same-PID/IRQ-enabled exit reads, first UI fault retention, abort fallback, bounds, lock contention, ring overwrite and panic freeze");
    return 0;
}
