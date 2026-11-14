#define main console_test_main
#include "console.c"
#undef main

void native_ui_progress_line(unsigned line, char *buffer, size_t capacity)
{
    (void)line;
    snprintf(buffer, capacity, "obsolete CM panel");
}

void native_legacy_wire_progress_line(unsigned line, char *buffer, size_t capacity)
{
    const char *lines[] = {"ABI5 n=1 map=0 reject=1 rc=e00002c7",
        "ABI5 unknown byte=46b value=ab", "ABI74 n=1 rc=e00002c7; scalar out 1 -> 2"};
    if (line < 3) snprintf(buffer, capacity, "%s", lines[line]);
    else if (capacity) buffer[0] = 0;
}

int main(void)
{
    char buffer[96];
    for (unsigned line = 0; line < UI_PROCESS_ROWS; line++) {
        ui_progress_line(line, buffer, sizeof(buffer));
        if (line < 3) assert(strstr(buffer, "ABI") && !strstr(buffer, "obsolete"));
        else assert(!buffer[0]);
    }
    ui_progress_line(UI_PROCESS_ROWS, buffer, sizeof(buffer));
    assert(strstr(buffer, "BB X=0"));
    ui_progress_line(UI_PROCESS_ROWS + 1, buffer, sizeof(buffer));
    assert(strstr(buffer, "SB X=0"));
    puts("PASS: three fixed ABI rows replace obsolete CM panel; remaining rows empty, exit observations retained");
}
