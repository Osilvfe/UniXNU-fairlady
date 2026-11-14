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
    size_t bytes = WIDTH * HEIGHT * sizeof(*pixels);
    uint32_t *before = malloc(bytes);
    assert(before);
    memcpy(before, pixels, bytes);
    unsigned barriers = test_barriers;
    char line[96];
    ui_progress_line(9, line, sizeof(line));
    assert(strstr(line, "BB X=0 E=0"));
    boot_progress_exit(100, "backboardd", 0, 0, 0);
    ui_progress_line(9, line, sizeof(line));
    assert(strstr(line, "BB X=1 E=0 last=100 st=0 ns=0 c=0"));
    boot_progress_exit(101, "backboardd", 9, 1, 2);
    boot_progress_exit(102, "backboardd", 6, 2, 6);
    for (unsigned index = 0; index < 1000; index++)
        boot_progress_exit(500 + index, "unrelated", 1, 6, 1);
    ui_progress_line(9, line, sizeof(line));
    assert(strstr(line, "BB X=3 E=2 first=101 st=9 ns=1 c=2"));
    assert(ui_exits[0].last.pid == 102 && ui_exits[0].last.code == 6);
    boot_progress_exit(103, "backboardd", 0, 0, 0);
    ui_progress_line(9, line, sizeof(line));
    assert(strstr(line, "BB X=4 E=2 first=101 st=9 ns=1 c=2"));
    boot_progress_exit(210, "SpringBoard", 0x100, 6, 1);
    boot_progress_exit(220, "containermanagerd", 9, 9, 0x8000000000000001ULL);
    ui_progress_line(10, line, sizeof(line));
    assert(strstr(line, "SB X=1 E=1 first=210 st=100 ns=6 c=1"));
    ui_progress_line(11, line, sizeof(line));
    assert(strstr(line, "CM X=1 E=1 first=220 st=9 ns=9 c=8000000000000001"));
    assert(strlen(line) <= WIDTH / CELL);
    boot_progress_exit(221, "SpringBoard-helper", 9, 1, 2);
    boot_progress_exit(222, NULL, 9, 1, 2);
    assert(ui_exits[1].count == 1 && ui_exits[2].count == 1);
    boot_progress_exit(224, "containermanagerd_system", 0x6600, 1, 0);
    boot_progress_exit(225, "xpcproxy", 0, 0, 0);
    boot_progress_exit(226, "containermanagerd-helper", 9, 1, 2);
    ui_progress_line(11, line, sizeof(line));
    assert(strstr(line, "CM X=2 E=2 first=220") && ui_exits[2].last.pid == 224);
    assert(!memcmp(before, pixels, bytes) && barriers == test_barriers && !test_copy_calls);
    panic_state = 1;
    boot_progress_exit(223, "SpringBoard", 9, 1, 2);
    assert(ui_exits[1].count == 1);
    early_boot_progress_init(&args);
    for (unsigned index = 0; index < UI_EXIT_TARGETS; index++)
        assert(!ui_exits[index].count && !ui_exits[index].failures);
    free(before);
    free(pixels);
    puts("PASS: UI named exits, first abnormal reason survives churn/noise, raw status, no drawing/user reads and panic freeze");
    return 0;
}
