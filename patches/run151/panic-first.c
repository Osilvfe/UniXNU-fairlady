#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
int checked_vsnprintf(char *, size_t, const char *, va_list);
#define vsnprintf checked_vsnprintf
#define main original_console_main
#include "console.c"
#undef main
#undef vsnprintf

static const char *expected_format;
static unsigned format_checks;
unsigned native_owner_initial_var_entries = 208;
void fairlady_input_start(void) {}
void fairlady_touch_start(void) {}
void fairlady_touch_progress_line(char *buffer, size_t capacity) {snprintf(buffer, capacity, "TOUCH T1/05 corrupt r=ffffffb6");}
void native_legacy_scanout_line(char *buffer, size_t capacity) {snprintf(buffer, capacity, "HUD copy=5/0");}
void native_aks_progress_line(char *buffer, size_t capacity) {snprintf(buffer, capacity, "AKS RAM");}

@DECODE@

int checked_vsnprintf(char *buffer, size_t capacity, const char *format, va_list arguments)
{
    if (format == expected_format) {
        assert(panic_state && !scanout_owned);
        panic_content_rows = row;
        char screen[16384]; read_screen(screen, sizeof(screen));
        assert(strstr(screen, "XNU PANIC / RUN151"));
        assert(strstr(screen, "FORMAT (before printf)") && strstr(screen, "TOUCH ERROR %x"));
        assert(strstr(screen, "caller"));
        assert(((uint32_t *)framebuffer)[(height - 10) * stride + 50] == 0xff123456);
        panic_content_rows = 0;
        format_checks++;
    }
    return vsnprintf(buffer, capacity, format, arguments);
}

int main(void)
{
    unsigned screen_width = 1216, screen_height = 2300;
    size_t bytes = (size_t)screen_width * screen_height * 4;
    uint32_t *pixels = malloc(bytes); assert(pixels);
    boot_args args = {.memSize = 0x100000000ULL,
        .Video = {(uintptr_t)pixels, 1, screen_width * 4, screen_width, screen_height, 32}};
    early_boot_progress_init(&args);
    for (size_t index = 0; index < bytes / 4; index++) pixels[index] = 0xff123456;
    assert(boot_progress_prepare_scanout());
    expected_format = "TOUCH ERROR %x";
    panic_for_test(expected_format, 0xfe);
    assert(format_checks == 1 && panic_state);
    assert(panic_paint_pass == 1 && !panic_clipped);
    char screen[16384]; read_screen(screen, sizeof(screen));
    assert(strstr(screen, "TOUCH ERROR fe"));
    assert(strstr(screen, "fb=") && strstr(screen, "HALTED: no software reboot"));
    unsigned marker = screen_width - 12 * 14 - 30;
    assert(((uint32_t *)pixels)[(4 * LINE - 6) * screen_width + marker] == 0xffffffff);
    assert(((uint32_t *)pixels)[(4 * LINE - 6) * screen_width + screen_width - 4] == 0xffffffff);
    uint32_t painted = ((uint32_t *)pixels)[(6 * LINE + 4) * screen_width + 2];
    panic_paint(1, 0);
    assert(panic_paint_pass == 2);
    assert(((uint32_t *)pixels)[(6 * LINE + 4) * screen_width + 2] == painted);
    free(pixels);
    puts("PASS: caller/raw panic format visible before vsnprintf, no full-frame clear, report repaints complete and idempotent");
}
