#define XNU_FAIRLADY_SCANOUT_HUD 1
#define main console_test_main
#include "console.c"
#undef main

#if XNU_FAIRLADY_PERSIST_DATA
volatile uint32_t native_data_persist_state = 3, native_data_persist_gpt, native_data_persist_gpt_after;
volatile uint64_t native_data_persist_present = 17, native_data_persist_writes = 32, native_data_persist_errors;
unsigned native_owner_persistent_init = 2, native_owner_persistent_error;
#endif
#if XNU_FAIRLADY_STORE_PROBE
struct FairladyStoreProbeState fairlady_store_probe = {.state = 2, .mode = 1,
    .header_kind = 1, .tail_zero = 1, .first = 0x100000, .blocks = 8194,
    .checked_blocks = 8194, .scan_complete = 1};
#endif

static unsigned summaries;
#if XNU_FAIRLADY_UI_ROLE_PROBE
static unsigned probe_version;
void native_ui_progress_line(unsigned line, char *buffer, size_t capacity)
{
    snprintf(buffer, capacity, "probe row=%u version=%u", line, probe_version);
}
#endif
void native_legacy_scanout_line(char *buffer, size_t capacity)
{
    summaries++;
    snprintf(buffer, capacity, "HUD copy=1/0 retire=1 sample=B:0 n=1");
}

void native_legacy_wire_progress_line(unsigned line, char *buffer, size_t capacity)
{
    snprintf(buffer, capacity, "%s", line ? "ABI5 unknown byte=110 value=1" : "ABI5 n=1 map=1 reject=0 rc=0");
}

static void decode(char *text, size_t capacity)
{
    size_t used = 0;
    unsigned columns = (width - 12) / 12;
    if (columns > 80) columns = 80;
    for (unsigned line = 0; line < HUD_ROWS; line++) {
        for (unsigned character = 0; character < columns; character++) {
            uint64_t signature = 0;
            for (unsigned vertical = 0; vertical < 12; vertical++)
                for (unsigned horizontal = 0; horizontal < 5; horizontal++) {
                    uint32_t pixel = ((uint32_t *)framebuffer)[
                        (4 * LINE + line * 28 + vertical * 2) * stride + 12 + character * 12 + horizontal * 2];
                    if (pixel == 0xffffffff)
                        signature |= 1ULL << ((vertical < 6 ? 32 : 0) + (vertical % 6) * 5 + horizontal);
                }
            char value = '?';
            for (unsigned candidate = 32; candidate <= 126; candidate++)
                if ((font[candidate - 32] & 0x3fffffff3fffffffULL) == signature) { value = (char)candidate; break; }
            assert(used + 2 < capacity);
            text[used++] = value;
        }
        text[used++] = '\n';
    }
    text[used] = 0;
}

int main(void)
{
    const unsigned widths[] = {1216, 960, 360};
    for (unsigned geometry_index = 0; geometry_index < 3; geometry_index++) {
        unsigned screen_width = widths[geometry_index], screen_height = 1260;
        size_t bytes = (size_t)screen_width * screen_height * 4;
        uint32_t *pixels = malloc(bytes), *snapshot = malloc(bytes);
        assert(pixels && snapshot);
        boot_args args = {.memSize = 0x20000000,
            .Video = {(uintptr_t)pixels, 1, screen_width * 4, screen_width, screen_height, 32}};
        early_boot_progress_init(&args);
        for (size_t index = 0; index < bytes / 4; index++) pixels[index] = 0xff345678;
        memcpy(snapshot, pixels, bytes);
        unsigned old_summaries = summaries;
        boot_progress_scanout_complete();
        assert(summaries == old_summaries && !memcmp(snapshot, pixels, bytes));
        assert(boot_progress_prepare_scanout() && scanout_gate == 1);
        assert(boot_progress_prepare_scanout() && scanout_gate == 1);
        poll(NULL, NULL);
        assert(!memcmp(snapshot, pixels, bytes) && summaries == old_summaries);
        unsigned old_row = row, old_column = column, old_barriers = test_barriers;
        boot_progress_scanout_complete();
        assert(scanout_gate == 0 && scanout_owned && summaries == old_summaries + 1);
        assert(row == old_row && column == old_column && test_barriers == old_barriers + 1);
        unsigned columns = (screen_width - 12) / 12;
        if (columns > 80) columns = 80;
        size_t changed = 0;
        for (unsigned vertical = 0; vertical < screen_height; vertical++)
            for (unsigned horizontal = 0; horizontal < screen_width; horizontal++) {
                size_t index = (size_t)vertical * screen_width + horizontal;
                if (pixels[index] != snapshot[index]) {
                    assert(vertical >= 4 * LINE && vertical < 4 * LINE + HUD_ROWS * 28);
                    assert(horizontal >= 12 && horizontal < 12 + columns * 12);
                    changed++;
                }
            }
        assert(changed == (size_t)columns * 12 * HUD_ROWS * 28 && changed <= 26880 * HUD_ROWS);
        char text[1536];
        decode(text, sizeof(text));
        assert(strstr(text, "HUD copy=1/0") && strstr(text, "ABI5 n=1 map=1"));
        if (screen_width >= 960) {
            assert(strstr(text, "sample=B:0"));
#if XNU_FAIRLADY_LSD_TRACE
#if XNU_FAIRLADY_LSD_ACTIVITY
            assert(strstr(text, "LS sc=0 cap=0") && strstr(text, "ACT caller not captured"));
#if XNU_FAIRLADY_PERSIST_DATA
            assert(strstr(text, "DATA s=3 init=2 g=0/0 p=11 w=20 e=0/0"));
#endif
#if XNU_FAIRLADY_STORE_PROBE
#if XNU_FAIRLADY_STORE_SCAN
            assert(strstr(text, "STORE RO s=2 done=2002/2002 nz=0 g=0/0 bad=none W=0"));
#else
            assert(strstr(text, "STORE RO s=2 g=0/0 h=1 z=1 L=100000 n=2002 W=0"));
#endif
#endif
#else
            assert(strstr(text, "LS sc=0 cap=0") && strstr(text, "probe row=8"));
#endif
#elif XNU_FAIRLADY_UI_ROLE_PROBE
            assert(strstr(text, "UI BB X=0 E=0 st=0 SB X=0 E=0 st=0") && strstr(text, "probe row=8"));
#else
            assert(strstr(text, "unknown byte=110 value=1"));
#endif
        }
        printf("%u: %zu bounded pixel stores\n%s", screen_width, changed, text);
        memcpy(snapshot, pixels, bytes);
        scanout_gate = 2;
        assert(!boot_progress_prepare_scanout());
        scanout_overlay();
        assert(!memcmp(snapshot, pixels, bytes));
        scanout_gate = 0;
        busy = 1;
        scanout_overlay();
        assert(!memcmp(snapshot, pixels, bytes));
        busy = 0;
        old_barriers = test_barriers;
        poll(NULL, NULL);
        assert(summaries == old_summaries + 2 && test_barriers == old_barriers);
#if XNU_FAIRLADY_UI_ROLE_PROBE
        probe_version++;
        poll(NULL, NULL);
        assert(test_barriers == old_barriers + 1);
        decode(text, sizeof(text));
#if XNU_FAIRLADY_LSD_ACTIVITY
        assert(strstr(text, "probe row=5"));
#else
        assert(strstr(text, "probe row=8"));
#endif
#if XNU_FAIRLADY_PERSIST_DATA
        native_data_persist_state = 2;
        native_owner_persistent_init = 3;
        poll(NULL, NULL);
        decode(text, sizeof(text));
        if (screen_width >= 960) assert(strstr(text, "DATA s=2 init=3 g=0/0"));
        native_data_persist_state = 5;
        native_data_persist_errors = 1;
        poll(NULL, NULL);
        decode(text, sizeof(text));
        if (screen_width >= 960) assert(strstr(text, "DATA s=5 init=3 g=0/0 p=11 w=20 e=1/0"));
        native_data_persist_state = 3;
        native_owner_persistent_init = 2;
        native_data_persist_errors = 0;
#endif
#if XNU_FAIRLADY_STORE_SCAN
        struct FairladyStoreProbeState saved_store = fairlady_store_probe;
        fairlady_store_probe.state = 1;
        fairlady_store_probe.checked_blocks = 32;
        fairlady_store_probe.gpt_after = 255;
        poll(NULL, NULL);
        decode(text, sizeof(text));
        if (screen_width >= 960)
            assert(strstr(text, "STORE RO s=1 done=20/2002 nz=0 g=0/255 bad=none W=0"));
        fairlady_store_probe.state = 2;
        fairlady_store_probe.checked_blocks = 8194;
        fairlady_store_probe.gpt_after = 0;
        fairlady_store_probe.nonzero_blocks = 1;
        fairlady_store_probe.first_nonzero = 2049;
        poll(NULL, NULL);
        decode(text, sizeof(text));
        if (screen_width >= 960)
            assert(strstr(text, "STORE RO s=2 done=2002/2002 nz=1 g=0/0 bad=801 W=0"));
        fairlady_store_probe = saved_store;
#endif
        ui_exits[0].count = ui_exits[0].failures = 1;
        ui_exits[0].first_failure.status = 9;
#if XNU_FAIRLADY_LSD_TRACE
        lsd_trace_exit(73, "lsd", 6, 2, 6);
#endif
        poll(NULL, NULL);
        decode(text, sizeof(text));
#if XNU_FAIRLADY_LSD_TRACE
        assert(strstr(text, "LS EXIT p=73"));
#else
        assert(strstr(text, "UI BB X=1 E=1 st=9"));
#endif
        ui_faults[0].pid = 56; ui_faults[0].signal = 6; ui_faults[0].pc = 0x180001234;
        __atomic_store_n(&ui_faults[0].valid, 1, __ATOMIC_RELEASE);
        poll(NULL, NULL);
        decode(text, sizeof(text));
        assert(strstr(text, "SB fault not captured") && strstr(text, "BB p=56 sig=6"));
        assert(!strstr(text, "probe row="));
#endif
        for (size_t index = 0; index < bytes / 4; index++) pixels[index] = 0xff345678;
        assert(boot_progress_prepare_scanout());
        boot_progress_scanout_complete();
        decode(text, sizeof(text));
        assert(strstr(text, "HUD copy=1/0"));
        assert(boot_progress_prepare_scanout());
        boot_progress_cancel_scanout();
        assert(!scanout_owned && !scanout_gate);
        assert(boot_progress_prepare_scanout());
        panic_for_test("HUD must not replace genuine panic");
        assert(panic_state && !scanout_owned && !scanout_gate);
        memcpy(snapshot, pixels, bytes);
        boot_progress_scanout_complete(); poll(NULL, NULL); scanout_overlay();
        assert(!memcmp(snapshot, pixels, bytes));
        free(snapshot); free(pixels);
    }
    puts("PASS: opt-in scanout HUD, copy gate, bounded writes, unchanged-row suppression, copy repaint, decoded glyphs, faults/exits and panic freeze");
}
