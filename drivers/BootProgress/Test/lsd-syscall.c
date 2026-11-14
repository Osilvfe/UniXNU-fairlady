#define XNU_FAIRLADY_LSD_TRACE 1
#define main console_test_main
#include "console.c"
#undef main

static void observe(unsigned code, const char *path, int error)
{
    test_regions[0].address = (uintptr_t)path;
    test_regions[0].size = strlen(path) + 1;
    uint64_t arguments[6] = {(uintptr_t)path};
    uint64_t before[6];
    memcpy(before, arguments, sizeof(before));
    boot_progress_lsd_syscall(code, arguments, error ? (uint64_t)error : 12, error);
    assert(!memcmp(before, arguments, sizeof(before)));
}

int main(void)
{
    const char *database = "/private/var/mobile/Library/Caches/com.apple.LaunchServices-123.csstore";
    char line[96];
    lsd_trace_reset();
    observe(5, database, 0);
    assert(!lsd_trace.events);
    snprintf(test_process_name, sizeof(test_process_name), "lsd");
    observe(5, database, 0);
    assert(lsd_trace.events == 1 && lsd_trace.captured == 1 && !lsd_trace.reads_failed);
    assert(strstr(lsd_trace.database, "sc=5 e=0 r=c cp=0") && strstr(lsd_trace.database, ".csstore"));
    observe(338, "/private/var/optional-missing-file", ENOENT);
    assert(lsd_trace.first_error[0] && !lsd_trace.db_error[0]);
    observe(5, database, EACCES);
    assert(strstr(lsd_trace.db_error, "e=13"));
    observe(5, database, ENOSPC);
    assert(strstr(lsd_trace.db_error, "e=13"));
    lsd_trace_line(1, line, sizeof(line));
    assert(strstr(line, "DB sc=5 e=") && strstr(line, ".csstore"));
    lsd_trace_line(2, line, sizeof(line));
    assert(strstr(line, "DBERR sc=5 e=13"));
    uint64_t arguments[6] = {UINT64_MAX, (uintptr_t)database};
    boot_progress_lsd_syscall(463, arguments, 7, 0);
    assert(strstr(lsd_trace.database, "sc=463 e=0 r=7"));
    unsigned captured = lsd_trace.captured;
    boot_progress_lsd_syscall(4, arguments, 7, 0);
    boot_progress_lsd_syscall(463, NULL, 7, 0);
    boot_progress_lsd_syscall(463, arguments, 7, -1);
    test_interrupts_enabled = 0;
    boot_progress_lsd_syscall(463, arguments, 7, 0);
    test_interrupts_enabled = 1;
    assert(lsd_trace.captured == captured);
    arguments[0] = 0;
    boot_progress_lsd_syscall(5, arguments, EFAULT, EFAULT);
    assert(lsd_trace.reads_failed == 1);
    char long_path[256];
    memset(long_path, 'a', sizeof(long_path));
    memcpy(long_path, "/com.apple.lsd/", 15);
    long_path[sizeof(long_path) - 1] = 0;
    observe(5, long_path, ENOENT);
    assert(lsd_trace.reads_failed == 2 && strstr(lsd_trace.database, "cp="));
    const char *odd_path = "/com.apple.lsd/a\nfile";
    observe(5, odd_path, 0);
    assert(!strchr(lsd_trace.database, '\n') && strchr(odd_path, '\n'));
    while (lsd_trace.captured < LSD_TRACE_LIMIT) observe(5, database, 0);
    unsigned copies = test_copy_calls;
    observe(5, database, 0);
    assert(lsd_trace.captured == LSD_TRACE_LIMIT && lsd_trace.dropped == 1 && test_copy_calls == copies);
    lsd_trace_exit(73, "other", 6, 2, 6);
    assert(!lsd_trace.exits);
    lsd_trace_exit(73, "lsd", 0, 0, 0);
    lsd_trace_exit(74, "lsd", 6, 2, 6);
    lsd_trace_exit(75, "lsd", 9, 1, 9);
    assert(lsd_trace.exits == 3 && lsd_trace.failures == 2 && lsd_trace.exit_pid == 74 && lsd_trace.status == 6);
    lsd_trace_line(0, line, sizeof(line));
    assert(strstr(line, "LS EXIT p=74 X=3 E=2 st=6 ns=2 c=6"));
    panic_state = 1;
    observe(5, database, EROFS);
    assert(lsd_trace.dropped == 1);
    panic_state = 0;
    lsd_trace_reset();
    assert(!lsd_trace.events && !lsd_trace.exits && !lsd_trace.database[0] && !lsd_trace.db_error[0]);
    puts("PASS: actual LSD observer, unchanged arguments, returned errors, path slots, read faults, truncation, budget and first exit retention");
}
