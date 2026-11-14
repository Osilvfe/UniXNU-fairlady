#define main console_test_main
#include "console.c"
#undef main

int main(void)
{
    enum { WIDTH = 1216, HEIGHT = 2640 };
    uint32_t *pixels = calloc(WIDTH * HEIGHT, sizeof(*pixels));
    assert(pixels);
    boot_args args = { .memSize = 0x20000000, .Video = { (uintptr_t)pixels, 1, WIDTH * 4, WIDTH, HEIGHT, 32 } };
    early_boot_progress_init(&args);
    unsigned initial = test_barriers;
    unsigned initial_row = row;
    assert(!column);
    for (unsigned character = 32; character <= 126; character++) {
        glyph((unsigned char)character, 0, 0, 0xffacbdca);
        for (unsigned vertical = 0; vertical < 12 * SCALE; vertical++) {
            unsigned glyph_row = vertical / SCALE;
            uint64_t bits = font[character - 32];
            unsigned scan = (unsigned)((glyph_row < 6 ? bits >> 32 : bits & 0xffffffff) >> ((glyph_row % 6) * 5));
            for (unsigned horizontal = 0; horizontal < CELL; horizontal++) {
                unsigned glyph_column = horizontal / SCALE;
                uint32_t expected = glyph_column < 5 && ((scan >> glyph_column) & 1) ? 0xffacbdca : 0xff000000;
                assert(pixels[vertical * WIDTH + horizontal] == expected);
            }
        }
    }
    for (unsigned index = 0; index < 128; index++) boot_progress_putc('A');
    assert(test_barriers - initial == 2 && column == 128 % (WIDTH / CELL) && row == initial_row + 1);
    boot_progress_putc('\n');
    assert(test_barriers - initial == 3 && !column);
    unsigned saved_row = row, saved_column = column;
    uint32_t instruction = 0xd4200020;
    _Alignas(16) uint64_t frames[16] = {0};
    for (unsigned index = 0; index < 8; index++) {
        frames[index * 2] = index < 7 ? (uintptr_t)(frames + index * 2 + 2) : 0;
        frames[index * 2 + 1] = 0x10001000 + index * 0x40;
    }
    char message[] = "synthetic assertion\ncontext";
    char long_text[160]; memset(long_text, 'X', sizeof(long_text));
    test_regions[0].address = (uintptr_t)&instruction; test_regions[0].size = sizeof(instruction);
    test_regions[1].address = (uintptr_t)frames; test_regions[1].size = sizeof(frames);
    test_regions[2].address = (uintptr_t)message; test_regions[2].size = sizeof(message);
    test_regions[3].address = (uintptr_t)long_text; test_regions[3].size = sizeof(long_text);
    arm_saved_state_t state = { .bits = 64, .pc = (uintptr_t)&instruction, .lr = 0x10002000,
        .sp = (uintptr_t)frames, .fp = (uintptr_t)frames, .registers = {[0]=(uintptr_t)message, [8]=(uintptr_t)long_text} };
    arm_saved_state_t original = state;
    boot_progress_user_breakpoint(NULL, 0);
    assert(!user_trap.valid && !test_copy_calls);
    strcpy(test_process_name, "other");
    boot_progress_user_breakpoint(&state, 0xf2000001);
    assert(user_trap.valid && !user_trap.target && !strcmp(user_trap.name, "other"));
    unsigned other_copies = test_copy_calls;
    strcpy(test_process_name, "watchdogd");
    state.bits = 32;
    boot_progress_user_breakpoint(&state, 0xf2000001);
    assert(test_copy_calls == other_copies && !user_trap.target);
    state = original;
    boot_progress_user_breakpoint(&state, 0xf2000001);
    assert(test_copy_calls == other_copies && !user_trap.complete);
    boot_progress_exit(106, "watchdogd", 5, 2, 5);
    assert(user_trap.complete);
    assert(user_trap.valid && user_trap.target && user_trap.pid == 106 && user_trap.esr == 0xf2000001);
    assert(!strcmp(user_trap.name, "watchdogd"));
    assert(!memcmp(&state, &original, sizeof(state)) && row == saved_row && column == saved_column);
    assert(user_trap.instruction == instruction && !user_trap.instruction_error && user_trap.frame_count == 6);
    assert(user_trap.frames[5] == 0x10001140 && !user_trap.frame_error);
    assert(!strcmp(user_trap.text[0], "synthetic assertion context") && !user_trap.text_error[0]);
    assert(strlen(user_trap.text[1]) == 127 && user_trap.text_error[1] == ENAMETOOLONG);
    unsigned copies = test_copy_calls;
    state.pc = 1;
    boot_progress_user_breakpoint(&state, 0);
    assert(test_copy_calls == copies && user_trap.pc == original.pc);
    boot_progress_exit(41, "earlier", 0, 0, 0);
    assert(process_exit.valid && process_exit.pid == 41 && !strcmp(process_exit.name, "earlier"));
    boot_progress_exit(106, "watchdogd", 5, 2, 5);
    assert(watchdog_exit_pid == 106 && watchdog_exit_status == 5);
    boot_progress_critical_exit(106, "watchdogd[106] exited", 128);
    boot_progress_ux_exception(106, "watchdogd", 6, 4, 1, original.pc);
    assert(!user_exception.valid);
    boot_progress_ux_exception(106, "watchdogd", 6, 5, 1, original.pc);
    assert(user_exception.valid && user_exception.pid == 106 && user_exception.exception == 6);
    assert(user_exception.signal == 5 && user_exception.subcode == original.pc);
    native_owner_data_stage = 4; native_owner_data_status = 0; native_owner_data_readonly = 0;
    native_owner_data_directories = 32; native_ram_block_ready = 1; native_ram_block_bytes = 0x2000000;
    native_watchdog_compat_started = 1; native_watchdog_compat_opens = 1;
    native_watchdog_compat_checks = 1;
    const char *keybag = "****** DEVICE HAS EPHEMERAL DATA VOLUME, SKIP INIT ****\n";
    boot_progress_keybag_write(keybag, strlen(keybag),
                               "write sc=397 fd=1 C=0 ret=56 captured=56 copy=0", 0);
    panic_for_test("watchdogd[106] exited -- exit reason namespace 2 subcode 0x5 description: none");
    assert(!panic_clipped && user_trap.valid && process_exit.pid == 106 && critical_exit_pid == 106);
    assert(!strcmp(process_exit.name, "watchdogd") && process_exit.name_space == 2 && process_exit.code == 5);
    boot_progress_exit(999, "watchdogd", 0, 0, 0);
    boot_progress_critical_exit(999, "must remain frozen", 128);
    boot_progress_ux_exception(999, "must remain frozen", 6, 5, 1, 2);
    boot_progress_user_breakpoint(&state, 0);
    assert(process_exit.pid == 106 && critical_exit_pid == 106 && user_exception.pid == 106);
    assert(watchdog_exit_pid == 106 && watchdog_exit_status == 5);
    assert(test_copy_calls == copies);
    early_boot_progress_init(&args);
    boot_progress_exit(50, "watchdogd", 0, 0, 0);
    boot_progress_exit(51, "other", 1, 0, 0);
    assert(process_exit.pid == 51 && watchdog_exit_pid == 50 && watchdog_exit_status == 0);
    early_boot_progress_init(&args);
    assert(!watchdog_exit_pid);
    state = original; state.fp = UINT64_MAX - 15; state.pc = 1; state.registers[0] = 1; state.registers[8] = 1;
    boot_progress_user_breakpoint(&state, 1);
    boot_progress_exit(106, "watchdogd", 5, 2, 5);
    assert(user_trap.valid && !user_trap.frame_count && user_trap.frame_error == EINVAL);
    assert(user_trap.instruction_error == EFAULT && !user_trap.text[0][0] && !user_trap.text[1][0]);
    early_boot_progress_init(&args);
    state = original; frames[0] = (uintptr_t)frames;
    boot_progress_user_breakpoint(&state, 1);
    boot_progress_exit(106, "watchdogd", 5, 2, 5);
    assert(user_trap.frame_count == 1 && user_trap.frame_error == EINVAL);
    early_boot_progress_init(&args);
    state = original; state.fp += 8;
    boot_progress_user_breakpoint(&state, 1);
    boot_progress_exit(106, "watchdogd", 5, 2, 5);
    assert(!user_trap.frame_count && user_trap.frame_error == EINVAL);
    early_boot_progress_init(&args);
    state = original; test_regions[1].size = 0;
    boot_progress_user_breakpoint(&state, 1);
    boot_progress_exit(106, "watchdogd", 5, 2, 5);
    assert(!user_trap.frame_count && user_trap.frame_error == EFAULT);
    early_boot_progress_init(&args);
    assert(!user_trap.valid && !user_trap.capturing && !user_trap.target);
    assert(!process_exit.valid && !user_exception.valid && !critical_exit_pid && !critical_exit[0]);
    free(pixels);
    puts("PASS: prioritized watchdogd breakpoint, exit/UX/critical hooks, unchanged state, copy bounds, panic fit/freeze and barrier batching");
    return 0;
}
