#define XNU_FAIRLADY_SCANOUT_HUD 1
#define main original_console_test_main
#include "console.c"
#undef main

static unsigned stale_rows, new_status;
unsigned native_owner_initial_var_entries = 208;

void native_legacy_scanout_line(char *buffer, size_t capacity)
{
    snprintf(buffer, capacity, "HUD copy=7/0 retire=7 sample=S:3210240 n=7");
}

void native_legacy_wire_progress_line(unsigned line, char *buffer, size_t capacity)
{
    (void)line;
    snprintf(buffer, capacity, "SW5 c/l/d/e=7/7/7/7 rc=0/0 V=7/7 why=0");
}

void native_ui_progress_line(unsigned line, char *buffer, size_t capacity)
{
    stale_rows++;
    snprintf(buffer, capacity, "STALE SB/CH/LA %u", line);
}

void native_aks_progress_line(char *buffer, size_t capacity)
{
    snprintf(buffer, capacity, "AKS RAM on=1 o=2 q7/17/35=1/2/3 last=35 rc=%x", new_status);
}

@DECODE@

int main(void)
{
    assert(HUD_ROWS == 4);
    for (unsigned screen_width = 360; screen_width <= 1216; screen_width += 428) {
        unsigned screen_height = 1260;
        size_t bytes = (size_t)screen_width * screen_height * 4;
        uint32_t *pixels = malloc(bytes), *snapshot = malloc(bytes);
        assert(pixels && snapshot);
        boot_args args = {.memSize = 0x100000000ULL,
            .Video = {(uintptr_t)pixels, 1, screen_width * 4, screen_width, screen_height, 32}};
        mem_size = args.memSize;
        early_boot_progress_init(&args);
        native_owner_data_stage = 4;
        native_owner_data_status = 0;
        for (size_t index = 0; index < bytes / 4; index++) pixels[index] = 0xff123456;
        assert(boot_progress_prepare_scanout());
        boot_progress_scanout_complete();
        assert(scanout_owned && !scanout_gate && !stale_rows);
        for (unsigned vertical = 0; vertical < screen_height; vertical++) {
            for (unsigned horizontal = 0; horizontal < screen_width; horizontal++) {
                if (pixels[(size_t)vertical * screen_width + horizontal] == 0xff123456) continue;
                assert(vertical >= 4 * LINE && vertical < 4 * LINE + 4 * 28);
                unsigned columns = (screen_width - 12) / 12;
                if (columns > 80) columns = 80;
                assert(horizontal >= 12 && horizontal < 12 + columns * 12);
            }
        }
        char text[1536];
        decode(text, sizeof(text));
        assert(strstr(text, "HUD copy=7/0") && strstr(text, "SW5 c/l/d/e="));
        if (screen_width >= 960) {
            assert(strstr(text, "RUN106 RAM=4096/4096M DATA=4/0 init=208 W=OFF"));
            assert(strstr(text, "AKS RAM on=1") && !strstr(text, "STALE"));
        }
        memcpy(snapshot, pixels, bytes);
        unsigned old_barriers = test_barriers;
        scanout_overlay();
        assert(!memcmp(snapshot, pixels, bytes) && test_barriers == old_barriers);
        new_status++;
        scanout_overlay();
        assert(test_barriers == old_barriers + 1);
        ui_exits[0].count = ui_exits[0].failures = 1;
        scanout_overlay();
        decode(text, sizeof(text));
        assert(strstr(text, "UI BB X=1 E=1"));
        ui_faults[0].pid = 56; ui_faults[0].signal = 6; ui_faults[0].pc = 0x180001234;
        __atomic_store_n(&ui_faults[0].valid, 1, __ATOMIC_RELEASE);
        scanout_overlay();
        decode(text, sizeof(text));
        assert(strstr(text, "BB p=56 sig=6"));
        panic_for_test("Run106 panic priority");
        assert(panic_state && !scanout_owned && !scanout_gate);
        memcpy(snapshot, pixels, bytes);
        scanout_overlay();
        boot_progress_scanout_complete();
        assert(!memcmp(snapshot, pixels, bytes));
        free(snapshot);
        free(pixels);
    }
    puts("PASS: four bounded HUD rows, no old stack pages, no unchanged repaint, real exit/fault/panic priority");
}
