#define main original_console_main
#include "console.c"
#undef main

unsigned native_owner_initial_var_entries = 208;
void fairlady_input_start(void) {}
void fairlady_touch_start(void) {}
void fairlady_gpu_start(void) {}
void fairlady_touch_progress_line(char *buffer, size_t capacity) { snprintf(buffer, capacity, "TOUCH ready"); }
void fairlady_gpu_status_line(char *buffer, size_t capacity) { snprintf(buffer, capacity, "GPU ready"); }
void native_legacy_scanout_line(char *buffer, size_t capacity) { snprintf(buffer, capacity, "HUD ready"); }
void native_aks_progress_line(char *buffer, size_t capacity) { snprintf(buffer, capacity, "AKS RAM"); }

@DECODE@

static void decode_all(char *text, size_t capacity)
{
    panic_content_rows = height / LINE;
    read_screen(text, capacity);
}

int main(void)
{
    const unsigned widths[] = {1216, 960};
    const unsigned heights[] = {2640, 1920};
    for (unsigned geometry_index = 0; geometry_index < 2; geometry_index++) {
        const unsigned screen_width = widths[geometry_index], screen_height = heights[geometry_index];
        const unsigned pitch = screen_width + 16, guard = 64;
        const size_t count = (size_t)pitch * screen_height;
        uint32_t *allocation = malloc((count + 2 * guard) * sizeof(*allocation));
        assert(allocation);
        for (size_t index = 0; index < count + 2 * guard; index++) allocation[index] = 0xff123456;
        boot_args args = {.memSize = 0x100000000ULL,
            .Video = {(uintptr_t)(allocation + guard), 1, pitch * 4, screen_width, screen_height, 32}};
        early_boot_progress_init(&args);
        panic_open("PANIC CANVAS");
        row = 6; column = 0; text_raw("PLACEHOLDER must be erased\n");
        panic_paint(0, 1);
        clear_line(6 * LINE); row = 6; column = 0;
        text_raw("FINAL reason preserved\n");
        panic_footer("HALTED: no software reboot");
        panic_idle();
        char text[16384];
        decode_all(text, sizeof(text));
        assert(strstr(text, "FINAL reason preserved") && !strstr(text, "PLACEHOLDER"));
        assert(strstr(text, "HALTED: no software reboot"));
        char first[16384]; strcpy(first, text);
        panic_paint(1, 0); decode_all(text, sizeof(text));
        assert(!strcmp(strstr(first, "FINAL reason"), strstr(text, "FINAL reason")));
        early_boot_progress_init(&args);
        fault_valid = 1; fault_esr = 0x96000004; fault_pc = 0xfffffff00b001234ULL;
        fault_far = 0xdeadbeef; fault_psr = 0x3c5;
        panic_for_test("PROBE PANIC %s=%u [%llx]", "reason", 7U, 0x123456789abcdef0ULL);
        decode_all(text, sizeof(text));
        assert(strstr(text, "PROBE PANIC reason=7 [123456789abcdef0]"));
        assert(strstr(text, "FORMAT (before printf)") && strstr(text, "MESSAGE"));
        assert(!strstr(text, "formatting...") && strstr(text, "HALTED: no software reboot"));
        assert(strstr(text, "ESR") && strstr(text, "96000004"));
        assert(strstr(text, "fffffff00b001234") && strstr(text, "deadbeef"));
        early_boot_progress_init(&args);
        char huge[7000]; memset(huge, 'Z', sizeof(huge) - 1); huge[sizeof(huge) - 1] = 0;
        panic_for_test("TOO LONG %s", huge);
        decode_all(text, sizeof(text));
        assert(panic_clipped && panic_report_length <= sizeof(panic_report));
        assert(strstr(text, "caller") && strstr(text, "DETAILS SHORTENED"));
        assert(strstr(text, "HALTED: no software reboot"));
        for (unsigned index = 0; index < guard; index++) {
            assert(allocation[index] == 0xff123456);
            assert(allocation[guard + count + index] == 0xff123456);
        }
        for (unsigned vertical = 0; vertical < screen_height; vertical++)
            for (unsigned horizontal = screen_width; horizontal < pitch; horizontal++)
                assert(allocation[guard + vertical * pitch + horizontal] == 0xff123456);
        free(allocation);
    }
    puts("panic canvas: cursor overwrite/clear, formatted reason, fault registers, footer, repaint and pixel guards passed");
}
