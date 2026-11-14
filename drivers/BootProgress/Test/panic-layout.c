#define main console_test_main
#include "console.c"
#undef main

static void read_screen(char *output, size_t capacity)
{
    size_t used = 0;
    for (unsigned vertical = 1; vertical < panic_content_rows; vertical++) {
        for (unsigned horizontal = 0; horizontal < width / CELL; horizontal++) {
            uint64_t signature = 0;
            for (unsigned glyph_row = 0; glyph_row < 12; glyph_row++) {
                for (unsigned glyph_column = 0; glyph_column < 5; glyph_column++) {
                    uint32_t pixel = ((uint32_t *)framebuffer)[
                        (vertical * LINE + glyph_row * SCALE) * stride + horizontal * CELL + glyph_column * SCALE];
                    if (pixel == 0xffffffff)
                        signature |= 1ULL << ((glyph_row < 6 ? 32 : 0) + (glyph_row % 6) * 5 + glyph_column);
                }
            }
            char character = '?';
            for (unsigned candidate = 32; candidate <= 126; candidate++) {
                if ((font[candidate - 32] & 0x3fffffff3fffffffULL) == signature) {
                    character = (char)candidate;
                    break;
                }
            }
            assert(used + 2 < capacity);
            output[used++] = character;
        }
        while (used && output[used - 1] == ' ') used--;
        output[used++] = '\n';
    }
    output[used] = 0;
}

static void write_frame(const char *path)
{
    FILE *file = fopen(path, "wb");
    assert(file);
    fprintf(file, "P6\n%u %u\n255\n", width, height);
    for (unsigned vertical = 0; vertical < height; vertical++) {
        for (unsigned horizontal = 0; horizontal < width; horizontal++) {
            uint32_t pixel = ((uint32_t *)framebuffer)[vertical * stride + horizontal];
            unsigned char rgb[] = {pixel >> 16, pixel >> 8, pixel};
            assert(fwrite(rgb, 1, sizeof(rgb), file) == sizeof(rgb));
        }
    }
    assert(!fclose(file));
}

void native_legacy_progress_line(unsigned line, char *buffer, size_t capacity)
{
    const char *lines[] = {
        "DISPLAY s=10 open=1/1 rc=0 copy=7/0",
        "UC backboardd[77] t=0 F=1/0",
        "M=8/9 s=6 p=2 rc=NA V=0/0 v=0"
    };
    assert(line < 3);
    snprintf(buffer, capacity, "%s", lines[line]);
}

void native_ui_snapshot(void) {}

void native_ui_progress_line(unsigned line, char *buffer, size_t capacity)
{
    const char *lines[] = {
        "CM p=64/1 u=0 s=9/1 b=100100000 +=118d8000",
        "L normal=0 permanent=0 e=0 threads=16 pass=8",
        "main pc=1cdcc1030 lr=1cdcd2b18 t=-47",
        "C1 p=64/1 u=0 s=9/1 b=100100000 +=118d8000",
        "pc=1cdcc1030 lr=1cdcd2b18 t=-36 n=8 e=0/0",
        "B4 1986c940c 1919a5c28 192a72f10 192a72ca0",
        "C2 p=64/1 u=0 s=9/1 b=100100000 +=118d8000",
        "pc=1cdcc1030 lr=1cdcd2b18 t=-47 n=8 e=0/0",
        "B4 1986c940c 1919a5c28 192a72f10 192a72ca0"
    };
    assert(line < 9);
    snprintf(buffer, capacity, "%s", lines[line]);
}

int main(int argc, char **argv)
{
    const unsigned widths[] = {1216, 960};
    const unsigned heights[] = {2640, 1920};
    for (unsigned geometry_index = 0; geometry_index < 2; geometry_index++) {
        unsigned screen_width = widths[geometry_index], screen_height = heights[geometry_index];
        uint32_t *pixels = calloc(screen_width * screen_height, sizeof(*pixels));
        assert(pixels);
        boot_args args = {.memSize = 0x20000000,
            .Video = {(uintptr_t)pixels, 1, screen_width * 4, screen_width, screen_height, 32}};
        early_boot_progress_init(&args);
        boot_progress_root("setconf returned", NULL, 0);
        for (unsigned index = 0; index < HISTORY; index++) {
            boot_progress_process_stage(50, "watchdogd", "exec load_machfile enter");
            boot_progress_cache_call("old cache discovery must not be displayed");
        }
        const char *keybag = "****** DEVICE HAS EPHEMERAL DATA VOLUME, SKIP INIT ****\n";
        boot_progress_keybag_write(keybag, strlen(keybag), "historical write", 0);
        user_trap.valid = 1; user_trap.target = 1; user_trap.pid = 50;
        strcpy(user_trap.name, "watchdogd");
        user_trap.esr = 0xf2000001; user_trap.instruction = 0xd4200020;
        user_trap.pc = user_trap.lr = 0x10036d82c;
        user_trap.frame_count = 4;
        user_trap.frames[0] = 0x10036bbb0; user_trap.frames[1] = 0x100369498;
        user_trap.frames[2] = 0x1d58e4344; user_trap.frames[3] = 0;
        boot_progress_exit(210, "SpringBoard", 9, 1, 2);
        boot_progress_exit(213, "SpringBoard", 6, 2, 6);
        boot_progress_exit(109, "unrelated", 1, 6, 1);
        boot_progress_exit(108, "watchdogd", 5, 2, 5);
        boot_progress_critical_exit(108, "watchdogd[108] exited", 128);
        boot_progress_ux_exception(108, "watchdogd", 6, 5, 1, 0x1012d482c);
        native_watchdog_compat_started = 1; native_watchdog_compat_opens = 3;
        native_watchdog_compat_checks = 0; native_watchdog_compat_closes = 2;
        native_legacy_stage = 10; native_legacy_client_calls = 3;
        native_legacy_transfer_calls = 7; native_legacy_transfer_status = 0;
        native_owner_data_stage = 4; native_owner_data_status = 0; native_owner_data_readonly = 0;
        native_owner_data_directories = 32; native_ram_block_ready = 1;
        native_ram_block_writes = 113; mem_size = 0x20000000;
        vm_page_free_count = 2845; vm_page_wire_count = 74911;
        memorystatus_available_pages = 36301; memorystatus_available_pages_critical = 13106;
        poll(NULL, NULL);
        panic_content_rows = log_top;
        char header[4096];
        read_screen(header, sizeof(header));
        assert(strstr(header, "DISPLAY s=10 open=1/1 rc=0 copy=7/0"));
        assert(strstr(header, "UC backboardd[77] t=0 F=1/0"));
        assert(strstr(header, "M=8/9 s=6 p=2 rc=NA V=0/0 v=0"));
        assert(strstr(header, "ROOT setconf returned"));
        assert(strstr(header, "CM p=64/1 u=0 s=9/1 b=100100000 +=118d8000"));
        assert(strstr(header, "L normal=0 permanent=0 e=0 threads=16 pass=8"));
        assert(strstr(header, "XPC pending m=0 r=0"));
        assert(!strstr(header, "C1 p=64/1") && !strstr(header, "C2 p=64/1"));
        poll(NULL, NULL);
        read_screen(header, sizeof(header));
        assert(strstr(header, "DISPLAY s=10 open=1/1 rc=0 copy=7/0"));
        assert(strstr(header, "M=8/9 s=6 p=2 rc=NA V=0/0 v=0"));
        assert(boot_progress_prepare_scanout());
        memset(pixels + 2 * LINE * screen_width, 0, 3 * LINE * screen_width * sizeof(*pixels));
        boot_progress_cancel_scanout(); poll(NULL, NULL);
        read_screen(header, sizeof(header));
        assert(strstr(header, "UC backboardd[77] t=0 F=1/0"));
        panic_content_rows = 0;
        struct UserTrapState replay[2];
        for (unsigned index = 0; index < 2; index++) {
            replay[index] = (struct UserTrapState){.valid = 1, .pid = 56 + index, .signal = index ? 5 : 6,
                .pc = 0x20b7014f0, .lr = 0x21ac8ac1c, .image = 0x100b5a000, .slide = 0x490f0000,
                .esr = index ? 0xf2000000 : 0, .instruction = index ? 0xd4200000 : 0x540000e3,
                .frames = {0x21ac8ac1c, 0x1d1234560, 0x1d1234564, 0x1d1234568, 0x1d123456c, 0x1d1234570}};
            ui_faults[index] = replay[index];
        }
        strcpy(ui_faults[0].reason, "reason: Missing display dependency captured from the original annotation");
        ui_faults[0].reason_source = 1; replay[0] = ui_faults[0];
        poll(NULL, NULL);
        panic_content_rows = log_top;
        read_screen(header, sizeof(header));
        assert(strstr(header, "CM p=64/1") && strstr(header, "SB p=57 sig=5"));
        assert(strstr(header, "BB why CF Missing display dependency"));
        assert(!memcmp(ui_faults, replay, sizeof(replay)));
        panic_content_rows = 0;
        panic_for_test("watchdogd[108] exited -- exit reason namespace 2 subcode 0x5 description: none");
        assert(!panic_clipped && panic_content_rows > 0 && panic_content_rows <= 37);
        char screen[16384];
        read_screen(screen, sizeof(screen));
        assert(strstr(screen, "XNU PANIC / RUN90"));
        assert(strstr(screen, "PC=10036d82c LR=10036d82c"));
        assert(strstr(screen, "FIRST BRK watchdogd[50]"));
        assert(strstr(screen, "EXIT watchdogd[108]"));
        assert(strstr(screen, "RAM Data stage=4 status=0 RO=0 ready=1"));
        assert(strstr(screen, "WD svc=1 open=3 check=0 close=2 reject=0"));
        assert(strstr(screen, "DISPLAY s=10 open=1/1 rc=0 copy=7/0"));
        assert(strstr(screen, "UC backboardd[77] t=0 F=1/0"));
        assert(strstr(screen, "M=8/9 s=6 p=2 rc=NA V=0/0 v=0"));
        assert(strstr(screen, "CM p=64/1 u=0 s=9/1 b=100100000 +=118d8000"));
        assert(strstr(screen, "SB p=57 sig=5 pc=20b7014f0 lr=21ac8ac1c"));
        assert(strstr(screen, "BB p=56 sig=6 pc=20b7014f0 lr=21ac8ac1c"));
        assert(strstr(screen, "BB why CF Missing display dependency"));
        assert(strstr(screen, "SB X=2 E=2 first=210 st=9 ns=1 c=2"));
        assert(strstr(screen, "last: watchdogd[50]: exec load_machfile enter"));
        const char *removed[] = {"CRITICAL HOOK", "EXIT HOOK", "INIT CACHE", "DISCOVERY", "KEYBAGD",
            "EPHEMERAL", "RECENT STAGES", "SP=", "x16=", "x0 text (best effort)", "old cache"};
        for (unsigned index = 0; index < sizeof(removed) / sizeof(removed[0]); index++)
            assert(!strstr(screen, removed[index]));
        printf("%ux%u: %u/%u rows\n%s", screen_width, screen_height, panic_content_rows,
               screen_height / LINE, screen);
        if (argc > 1 && !geometry_index) write_frame(argv[1]);
        uint32_t *frozen = malloc(screen_width * screen_height * sizeof(*pixels));
        assert(frozen);
        memcpy(frozen, pixels, screen_width * screen_height * sizeof(*pixels));
        boot_progress_putc('X'); boot_progress_stage("must not change panic"); poll(NULL, NULL);
        assert(!memcmp(frozen, pixels, screen_width * screen_height * sizeof(*pixels)));
        free(frozen);
        early_boot_progress_init(&args);
        memcpy(ui_faults, replay, sizeof(replay));
        char long_message[3000];
        memset(long_message, 'P', sizeof(long_message) - 1); long_message[sizeof(long_message) - 1] = 0;
        panic_for_test("FIRST ERROR: %s", long_message);
        assert(panic_clipped && panic_content_rows > 0 && panic_content_rows < screen_height / LINE - 2);
        read_screen(screen, sizeof(screen));
        assert(strstr(screen, "FIRST ERROR:") && strstr(screen, "[details shortened]"));
        assert(strstr(screen, "WD svc=1") && strstr(screen, "RAM Data stage=4"));
        assert(!strncmp(boot_progress_panic_text, "FIRST ERROR:", 12));
        free(pixels);
    }
    puts("PASS: decoded real framebuffer, compact panic, narrow layout, long-message budget and freeze");
    return 0;
}
