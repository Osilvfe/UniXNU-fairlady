#define main console_test_main
#include "console.c"
#undef main

int main(void)
{
    uint32_t *pixels = calloc(1216 * 2640, sizeof(*pixels));
    assert(pixels);
    boot_args args = {.memSize = 0x20000000,
        .Video = {(uintptr_t)pixels, 1, 1216 * 4, 1216, 2640, 32}};
    early_boot_progress_init(&args);
    unsigned char uuid[16];
    memcpy(uuid, user_crash_cache_uuid, sizeof(uuid));
    uint64_t annotation[USER_CRASH_SOURCES][5] = {{0}};
    char generic[] = "terminating with uncaught exception of type NSException";
    char reason[] = "*** Terminating app due to uncaught exception 'Example', reason: 'Missing display dependency with useful details'\n";
    uint64_t slide = 0xea68000;
    test_regions[0].address = user_crash_cache_base + slide + 88;
    test_regions[0].size = sizeof(uuid); test_regions[0].backing = uuid;
    for (unsigned index = 0; index < USER_CRASH_SOURCES; index++) {
        annotation[index][0] = 5;
        test_regions[index + 1].address = user_crash_sections[index] + slide;
        test_regions[index + 1].size = sizeof(annotation[index]);
        test_regions[index + 1].backing = annotation[index];
    }
    test_regions[4].address = (uintptr_t)generic; test_regions[4].size = sizeof(generic);
    test_regions[5].address = (uintptr_t)reason; test_regions[5].size = sizeof(reason);
    annotation[0][1] = (uintptr_t)reason; annotation[2][1] = (uintptr_t)generic;
    struct UserTrapState record = {.slide = slide};
    user_fault_crashinfo(&record);
    assert(!record.reason_error && record.reason_source == 0);
    assert(strstr(record.reason, "Missing display dependency") && !strchr(record.reason, '\n'));
    char line[96];
    for (unsigned detail = 2; detail < 4; detail++) {
        user_fault_reason_line(&record, detail, line, sizeof(line));
        assert(line[0] && strlen(line) <= width / CELL);
    }
    unsigned reads = test_copy_calls;
    uuid[0] ^= 1; record = (struct UserTrapState){.slide = slide};
    user_fault_crashinfo(&record);
    assert(record.reason_error == EINVAL && !record.reason[0] && test_copy_calls == reads + 1);
    uuid[0] ^= 1;
    for (unsigned index = 0; index < USER_CRASH_SOURCES; index++) annotation[index][0] = 4;
    record = (struct UserTrapState){.slide = slide}; user_fault_crashinfo(&record);
    assert(record.reason_error == ENOENT && !record.reason[0]);
    annotation[0][0] = 5; annotation[0][1] = UINT64_MAX;
    record = (struct UserTrapState){.slide = slide}; user_fault_crashinfo(&record);
    assert(record.reason_error == ENOENT && !record.reason[0]);
    char long_reason[512]; memset(long_reason, 'A', sizeof(long_reason));
    test_regions[6].address = (uintptr_t)long_reason; test_regions[6].size = sizeof(long_reason);
    annotation[0][1] = (uintptr_t)long_reason;
    record = (struct UserTrapState){.slide = slide}; user_fault_crashinfo(&record);
    assert(record.reason_error == ENAMETOOLONG && record.reason[255] == 0);
    user_fault_reason_line(&record, 3, line, sizeof(line));
    assert(strchr(line, '~') && strlen(line) <= width / CELL);
    record = (struct UserTrapState){.slide = UINT64_MAX}; reads = test_copy_calls;
    user_fault_crashinfo(&record);
    assert(record.reason_error == EINVAL && test_copy_calls == reads);
    early_boot_progress_init(&args);
    annotation[0][1] = (uintptr_t)reason;
    uint32_t instruction = 0x540000e3;
    test_regions[7].address = (uintptr_t)&instruction; test_regions[7].size = sizeof(instruction);
    arm_saved_state_t saved = {.bits = 64, .pc = (uintptr_t)&instruction};
    strcpy(test_process_name, "backboardd"); test_process_pid = 108;
    test_task.task_shared_region_slide = slide; test_saved_state = &saved;
    reads = test_copy_calls;
    boot_progress_user_abort(&saved, 0x92000006, 0);
    assert(test_copy_calls == reads);
    test_interrupts_enabled = 0;
    boot_progress_exit(108, "backboardd", 6, 2, 6);
    assert(test_copy_calls == reads && !ui_fault_ready());
    test_interrupts_enabled = 1;
    unsigned saved_row = row, saved_column = column, barriers = test_barriers;
    boot_progress_exit(108, "backboardd", 6, 2, 6);
    assert(ui_faults[0].valid && strstr(ui_faults[0].reason, "Missing display dependency"));
    assert(row == saved_row && column == saved_column && barriers == test_barriers);
    reads = test_copy_calls;
    boot_progress_exit(108, "backboardd", 6, 2, 6);
    assert(test_copy_calls == reads);
    free(pixels);
    puts("PASS: UUID/version gating, fixed crash annotations, reason ranking, sanitization, bounded text, pointer/slide overflow and single-screen lines");
    return 0;
}
