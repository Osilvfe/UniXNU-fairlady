// SPDX-License-Identifier: BSD-2-Clause-Patent
// Compile with -fsanitize=address,undefined; uses the actual renderer and map builder.
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <errno.h>
#if defined(XNU_FAIRLADY_LSD_TRACE) && XNU_FAIRLADY_LSD_TRACE
static char *strnstr(const char *haystack, const char *needle, size_t capacity)
{
    size_t length = strlen(needle);
    for (size_t offset = 0; offset + length <= capacity && haystack[offset]; offset++)
        if (!strncmp(haystack + offset, needle, length)) return (char *)haystack + offset;
    return NULL;
}
#endif
#define BOOT_PROGRESS_TEST 1
#ifndef T0SZ_BOOT
#define T0SZ_BOOT 26
#endif
typedef struct boot_args {
    uint16_t Revision, Version;
    uint64_t virtBase, physBase, memSize, topOfKernelData;
    struct { uint64_t v_baseAddr, v_display, v_rowBytes, v_width, v_height, v_depth; } Video;
} boot_args;
typedef void *thread_call_t;
enum { NSEC_PER_SEC = 1000000000, THREAD_CALL_PRIORITY_KERNEL = 1, THREAD_CALL_OPTIONS_ONCE = 1 };
struct { uint32_t timebase_frequency_hz; } gPEClockFrequencyInfo;
volatile uint32_t armdt_platform_configured, armcpu_registered, armcpu_gic_ready, armcpu_gic_boot[8];
volatile uint64_t armcpu_timer_interrupts;
void early_boot_progress_vectors_done(void) {}
static uintptr_t ml_io_map_wcomb(uintptr_t base, uint64_t size) { (void)size; return base; }
static void clock_interval_to_deadline(unsigned n, unsigned scale, uint64_t *deadline) { *deadline = (uint64_t)n * scale; }
static unsigned scheduled;
static void thread_call_enter_delayed(thread_call_t call, uint64_t deadline) { (void)call; assert(deadline == NSEC_PER_SEC); scheduled++; }
static void thread_call_enter(thread_call_t call) { assert(call); }
static thread_call_t thread_call_allocate_with_options(void (*fn)(void *, void *), void *arg, int priority, int options)
{ (void)fn; (void)arg; (void)priority; (void)options; return (void *)1; }
typedef uintptr_t user_addr_t;
typedef struct { uint64_t pc, lr, sp, fp, registers[29]; unsigned bits; } arm_saved_state_t;
static int is_saved_state64(const arm_saved_state_t *state) { return state->bits == 64; }
static uint64_t get_saved_state_pc(const arm_saved_state_t *state) { return state->pc; }
static uint64_t get_saved_state_lr(const arm_saved_state_t *state) { return state->lr; }
static uint64_t get_saved_state_sp(const arm_saved_state_t *state) { return state->sp; }
static uint64_t get_saved_state_fp(const arm_saved_state_t *state) { return state->fp; }
static uint64_t get_saved_state_reg(const arm_saved_state_t *state, unsigned index) { assert(index < 29); return state->registers[index]; }
static char test_process_name[32] = "watchdogd";
static int test_process_pid = 106;
static int proc_selfpid(void) { return test_process_pid; }
static void proc_selfname(char *name, int size) { snprintf(name, (size_t)size, "%s", test_process_name); }
struct test_task { uint64_t task_shared_region_slide, images; };
typedef struct test_task *task_t;
typedef void *thread_t;
static struct test_task test_task = {.task_shared_region_slide = 0x362000};
static arm_saved_state_t *test_saved_state;
static int test_interrupts_enabled = 1;
static thread_t current_thread(void) { return (void *)1; }
static task_t get_threadtask(thread_t thread) { assert(thread == (void *)1); return &test_task; }
static uint64_t task_get_all_image_info_addr(task_t task) { assert(task == &test_task); return task->images; }
static arm_saved_state_t *find_user_regs(thread_t thread) { assert(thread == (void *)1); return test_saved_state; }
static int ml_get_interrupts_enabled(void) { return test_interrupts_enabled; }
static struct { uintptr_t address; size_t size; const void *backing; } test_regions[16];
static unsigned test_copy_calls;
static unsigned fault_lock;
static int copyin(user_addr_t address, void *destination, size_t size)
{
    assert(!fault_lock && test_interrupts_enabled);
    test_copy_calls++;
    for (unsigned index = 0; index < sizeof(test_regions) / sizeof(test_regions[0]); index++) {
        if (address >= test_regions[index].address && size <= test_regions[index].size &&
            address - test_regions[index].address <= test_regions[index].size - size) {
            const unsigned char *source = test_regions[index].backing ? test_regions[index].backing : (const void *)test_regions[index].address;
            memcpy(destination, source + (address - test_regions[index].address), size); return 0;
        }
    }
    return EFAULT;
}
static int copyinstr(user_addr_t address, void *destination, size_t size, size_t *copied)
{
    char *text = destination;
    *copied = 0;
    for (size_t index = 0; index < size; index++) {
        if (address > UINTPTR_MAX - index || copyin(address + index, text + index, 1)) return EFAULT;
        *copied = index + 1;
        if (!text[index]) return 0;
    }
    return ENAMETOOLONG;
}
#include "../BootProgress.c"
uint64_t native_init_cache_syscalls;
char native_init_cache_discovery[112], native_init_cache_failure[112];
volatile int native_owner_cache_status, native_owner_cache_native_union;
volatile uint64_t native_owner_cache_dyld_flags;
uint64_t mem_size;
unsigned vm_page_free_count, vm_page_wire_count;
unsigned memorystatus_available_pages, memorystatus_available_pages_critical;
unsigned long cs_native4k_full_blocks, cs_native4k_ready_blobs;
unsigned long native_owner_cache_carrier_accepts, native_owner_cache_carrier_rejects;
volatile uint32_t native_ufs_probe_calls, native_ufs_matched, native_ufs_probe_requested;
volatile uint32_t native_ufs_mapped, native_ufs_status, native_ufs_root_step, native_ufs_blocks_published;
volatile uint64_t native_ufs_block_reads, native_ufs_block_failures;
const char *volatile native_ufs_root_failure;
volatile int native_owner_data_status = -1, native_owner_data_stage, native_owner_data_readonly = -1;
unsigned native_owner_data_directories;
volatile uint32_t native_ram_block_ready;
volatile uint64_t native_ram_block_bytes, native_ram_block_writes, native_ram_block_failures;
volatile uint32_t native_watchdog_compat_started, native_watchdog_compat_opens;
volatile uint32_t native_watchdog_compat_checks, native_watchdog_compat_closes, native_watchdog_compat_rejections;
volatile uint32_t native_watchdog_compat_boot_stage_writes, native_watchdog_compat_boot_stage;
volatile uint32_t native_legacy_stage, native_legacy_client_calls, native_legacy_transfer_calls;
volatile int native_legacy_transfer_status;

static void panic_for_test(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    boot_progress_panic(format, &args, 0xfffffff007123456, 9, 0x140);
    va_end(args);
}

int main(void)
{
    enum { W = 126, H = 420, PITCH = 132, GUARD = 32 };
    uint32_t *allocation = malloc((PITCH * H + 2 * GUARD) * sizeof(uint32_t));
    assert(allocation);
    for (unsigned i = 0; i < PITCH * H + 2 * GUARD; i++) allocation[i] = 0x12345678;
    boot_args args = { .virtBase = 0xfffffff007004000ULL, .physBase = 0xc0004000,
                      .memSize = 0x10000000, .Video = { (uintptr_t)(allocation + GUARD), 1, PITCH * 4, W, H, 32 } };
    early_boot_progress_init(&args);
    assert(handoff_memory_size == 0x10000000);
    assert(boot_progress_active());
    for (unsigned i = 0; i < 5000; i++) boot_progress_putc((i % 41) ? 'X' : '\n');
    boot_progress_stage("wrap, CR\rLF\n and invalid bytes \1\377");
    unsigned process_row = row, process_column = column, process_barriers = test_barriers;
    size_t screen_bytes = PITCH * H * sizeof(uint32_t);
    void *process_screen = malloc(screen_bytes);
    assert(process_screen);
    memcpy(process_screen, allocation + GUARD, screen_bytes);
    unsigned process_stages = stage_count;
    for (unsigned process = 0; process < 1000; process++)
        boot_progress_process_stage(108, "watchdogd", "exec load_machfile enter");
    assert(stage_count == process_stages + 1000);
    assert(!memcmp(process_screen, allocation + GUARD, screen_bytes));
    free(process_screen);
    boot_progress_process_stage(108, "watchdogd", "exec load_machfile enter");
    assert(row == process_row && column == process_column && test_barriers == process_barriers);
    assert(!strcmp(stages[(stage_count - 1) % HISTORY],
                   "watchdogd[108]: exec load_machfile enter"));
    for (unsigned i = 0; i < GUARD; i++) {
        assert(allocation[i] == 0x12345678);
        assert(allocation[GUARD + PITCH * H + i] == 0x12345678);
    }
    for (unsigned y = 0; y < H; y++)
        for (unsigned x = W; x < PITCH; x++) assert(allocation[GUARD + y * PITCH + x] == 0x12345678);
    assert(!geometry(UINTPTR_MAX - 3, W, H, PITCH * 4, 32));
    assert(!geometry(4, W, H, W * 4 - 4, 32));
    assert(!geometry(4, W, H, PITCH * 4, 16));
    assert(!geometry(4, W, 100000, PITCH * 4, 32));
    assert(!geometry(5, W, H, PITCH * 4, 32));
    args.Video.v_width += 1ULL << 32;
    early_boot_progress_init(&args);
    assert(!boot_progress_active() && framebuffer_pa == 0);
    args.Video.v_width = W;
    early_boot_progress_init(&args);

    uint64_t *tables = aligned_alloc(4096, 4 * 4096);
    assert(tables);
    memset(tables, 0, 4 * 4096);
    framebuffer_pa = 0x3ffff000;
    assert(early_boot_progress_map(tables, (uintptr_t)(tables + 512), (uintptr_t)(tables + 1536)));
    assert(tables[0] == ((uintptr_t)(tables + 512) | 3));
    assert(tables[1] == ((uintptr_t)(tables + 1024) | 3));
    assert(tables[512 + 511] == (0x3fe00000ULL | (1ULL << 54) | (1ULL << 53) | 0x605));
    assert(tables[1024] == (0x40000000ULL | (1ULL << 54) | (1ULL << 53) | 0x605));
    for (unsigned i = 1536; i < 2048; i++) assert(tables[i] == 0);
    // A repeated map uses the existing tables without consuming another page.
    assert(early_boot_progress_map(tables, (uintptr_t)(tables + 1536), (uintptr_t)(tables + 1536)));
    tables[1024] ^= 4;
    assert(!early_boot_progress_map(tables, (uintptr_t)(tables + 1536), (uintptr_t)(tables + 1536)));
    memset(tables, 0, 4 * 4096);
    assert(!early_boot_progress_map(tables, (uintptr_t)(tables + 512), (uintptr_t)(tables + 512)));
    assert(tables[0] == 0);
    framebuffer_pa = (1ULL << (64 - T0SZ_BOOT)) - 4096;
    assert(!early_boot_progress_map(tables, (uintptr_t)(tables + 512), (uintptr_t)(tables + 1536)));
    framebuffer_pa = 1ULL << (64 - T0SZ_BOOT);
    assert(!early_boot_progress_map(tables, (uintptr_t)(tables + 512), (uintptr_t)(tables + 1536)));
    assert(tables[0] == 0);
    armcpu_timer_interrupts = 7;
    boot_progress_start(); poll(NULL, NULL);
    assert(poll_count == 1 && armcpu_timer_interrupts == 7);
    boot_progress_root("root device wait begin", "IOMedia Content=Apple_HFS", 60);
    assert(root_sequence == 1 && root_value == 60);
    assert(!strcmp(root_stage, "root device wait begin"));
    assert(!strcmp(root_detail, "IOMedia Content=Apple_HFS"));
    for (unsigned index = 0; index < 11; index++) {
        char message[40];
        snprintf(message, sizeof(message), "sc=5 C=0 ret=%x dyld", index);
        boot_progress_cache_call(message);
    }
    assert(cache_call_count == 11);
    assert(!strcmp(cache_calls[3], "sc=5 C=0 ret=3 dyld"));
    assert(!strcmp(cache_calls[2], "sc=5 C=0 ret=a dyld"));
    boot_progress_kernel_exception(0x96000010, 0xfffffff007345678, 0x12345000);
    assert(fault_valid && fault_esr == 0x96000010 && fault_far == 0x12345000);
    panic_for_test("Failed to mount %s: %u %llx %%", "root device", 60U, 0x123456789abcdef0ULL);
    assert(panic_state == 1 && busy);
    assert(!strcmp(boot_progress_panic_text, "Failed to mount root device: 60 123456789abcdef0 %"));
    assert(allocation[GUARD] == 0xffff4040);
    assert(allocation[GUARD + W / 3] == 0xff40ff40);
    assert(allocation[GUARD + 2 * W / 3] == 0xff4080ff);
    unsigned before_scheduled = scheduled, before_stages = stage_count;
    boot_progress_putc('X'); boot_progress_stage("must not overwrite panic");
    boot_progress_process_stage(999, "late process", "must not overwrite panic");
    boot_progress_root("must not replace root state", NULL, 1); poll(NULL, NULL);
    assert(scheduled == before_scheduled && stage_count == before_stages && root_sequence == 1);
    boot_progress_cache_call("must not overwrite cache trace after panic");
    assert(cache_call_count == 11 && !strcmp(cache_calls[2], "sc=5 C=0 ret=a dyld"));
    assert(poll_count == 1 && armcpu_timer_interrupts == 7);
    uintptr_t before_framebuffer = framebuffer;
    boot_progress_bind(4, W, H, PITCH * 4, 32);
    assert(framebuffer == before_framebuffer);
    panic_for_test("nested failure %d", 123);
    assert(!strcmp(boot_progress_panic_text, "Failed to mount root device: 60 123456789abcdef0 %"));
    boot_progress_kernel_exception(0x96000004, 0xabcd, 0xdead);
    assert(fault_esr == 0x96000010); // The first fault remains available.
    early_boot_progress_init(&args);
    assert(cache_call_count == 0);
    char long_message[3000];
    memset(long_message, 'P', sizeof(long_message) - 1); long_message[sizeof(long_message) - 1] = 0;
    for (unsigned i = 0; i < HISTORY + 3; i++) boot_progress_stage("history wraps within its fixed storage");
    panic_for_test("%s", long_message);
    assert(strlen(boot_progress_panic_text) == sizeof(boot_progress_panic_text) - 1 && panic_clipped);
    assert(allocation[GUARD] == 0xffff4040); // Long text never wraps over the panic banner.
    for (unsigned i = 0; i < GUARD; i++) {
        assert(allocation[i] == 0x12345678);
        assert(allocation[GUARD + PITCH * H + i] == 0x12345678);
    }
    for (unsigned y = 0; y < H; y++)
        for (unsigned x = W; x < PITCH; x++) assert(allocation[GUARD + y * PITCH + x] == 0x12345678);
    early_boot_progress_suspend();
    assert(!boot_progress_active());
    free(tables); free(allocation);
    enum { PHONE_WIDTH = 1216, PHONE_HEIGHT = 2640 };
    uint32_t *phone_pixels = calloc(PHONE_WIDTH * PHONE_HEIGHT, sizeof(uint32_t));
    assert(phone_pixels);
    args.Video.v_baseAddr = (uintptr_t)phone_pixels;
    args.Video.v_width = PHONE_WIDTH;
    args.Video.v_height = PHONE_HEIGHT;
    args.Video.v_rowBytes = PHONE_WIDTH * 4;
    args.memSize = 0x20000000;
    early_boot_progress_init(&args);
    assert(handoff_memory_size == 0x20000000);
    mem_size = args.memSize;
    vm_page_free_count = 4000;
    vm_page_wire_count = 30000;
    memorystatus_available_pages = 3190;
    memorystatus_available_pages_critical = 3276;
    native_init_cache_syscalls = 128;
    strcpy(native_init_cache_discovery, "sc=5 C=0 ret=0 /System/Library/Caches/com.apple.dyld/");
    strcpy(native_init_cache_failure, "sc=92 fd=1 cmd=97 C=1 ret=55");
    boot_progress_root("setconf returned", NULL, 0);
    for (unsigned index = 0; index < 8; index++) {
        boot_progress_stage("exec process signature accepted");
        boot_progress_cache_call("sc=5 C=1 ret=2 /private/preboot/System/Library/Caches/com.apple.dyld/dyld_shared_cache_arm64.development");
    }
    panic_for_test("initproc failed to start -- exit reason namespace 6 subcode 0x1 description: "
        "Library not loaded: /usr/lib/libSystem.B.dylib\nReferenced from: <5C15DB07-B3BC-3DF3-B62F-3E498B993B8E> /sbin/launchd\n"
        "Reason: tried: '/usr/lib/libSystem.B.dylib' (no such file, no dyld cache), "
        "'/usr/local/lib/libSystem.B.dylib' (no such file)");
    assert(!panic_clipped);
    early_boot_progress_init(&args);
    boot_progress_root("setconf returned", NULL, 0);
    for (unsigned index = 0; index < 8; index++) {
        boot_progress_stage("exec process signature accepted");
        boot_progress_cache_call("sc=5 C=1 ret=2 /private/preboot/System/Library/Caches/com.apple.dyld/dyld_shared_cache_arm64.development");
    }
    boot_progress_keybag_write("old\nolder\n", 10, "first", 0);
    boot_progress_keybag_write("split", 5, "split", 0);
    const char *fatal_text = " line\nFATAL KEYBAG ERROR: failed to load system bag\n";
    boot_progress_keybag_write(fatal_text, strlen(fatal_text), "split done", 0);
    boot_progress_keybag_write("REBOOTING INTO RECOVERY MODE.\n", 30, "write sc=4 fd=3 C=0 ret=30 captured=30 copy=0", 0);
    assert(keybag_completed == 3 && keybag_line_length == 0);
    assert(!strcmp(keybag_lines[(keybag_line_index + 1) % KEYBAG_LINES], "split line"));
    assert(!strcmp(keybag_lines[(keybag_line_index + 2) % KEYBAG_LINES], "FATAL KEYBAG ERROR: failed to load system bag"));
    boot_progress_reboot("keybagd", 11, 0, NULL);
    native_owner_data_status = 0;
    native_owner_data_stage = 4;
    native_owner_data_readonly = 0;
    native_owner_data_directories = 32;
    native_ram_block_ready = 1;
    native_ram_block_bytes = 0x2000000;
    native_ram_block_writes = 1509;
    assert(!strcmp(reboot_context, "REBOOT REQUEST keybagd[11] opt=0x0"));
    panic_for_test("vnode_rele_ext: vp 0xfffffff9e60e71f0 usecount -ve : -1.  v_tag = 0, v_type = 8, v_flag = 84801.\n"
        "VNODE CONTEXT keybagd[17] sc=59 io=2 lflag=8000\n"
        "release=0xfffffff00b30c000 root=0xfffffff9e60e71f0 mount=0xfffffff9e6030000\n"
        "BT count=8 flags=2\n"
        "0xfffffff00b30c000 0xfffffff00b30c040\n0xfffffff00b30c080 0xfffffff00b30c0c0\n"
        "0xfffffff00b30c100 0xfffffff00b30c140\n0xfffffff00b30c180 0xfffffff00b30c1c0");
    assert(!panic_clipped && strstr(boot_progress_panic_text, "BT count=8"));
    boot_progress_keybag_write("bad\n", 4, "bad", 0);
    boot_progress_reboot("bad", 99, 99, "bad");
    assert(!strcmp(reboot_context, "REBOOT REQUEST keybagd[11] opt=0x0"));
    assert(!strcmp(keybag_write_status, "write sc=4 fd=3 C=0 ret=30 captured=30 copy=0"));
    early_boot_progress_init(&args);
    assert(!reboot_context[0] && !keybag_write_status[0] && !keybag_completed && !keybag_line_length);
    memset(long_message, 'L', 300);
    long_message[299] = '\t';
    boot_progress_keybag_write(long_message, 300, "long write tail", 1);
    assert(keybag_line_length == KEYBAG_LINE_BYTES - 1);
    assert(keybag_lines[0][KEYBAG_LINE_BYTES - 2] == ' ');
    boot_progress_keybag_write("\r\001\000\377\n", 5, "sanitized", 0);
    assert(!strcmp(keybag_lines[0] + KEYBAG_LINE_BYTES - 5, " ..."));
    boot_progress_keybag_write("must not join", 13, "partial", 0);
    boot_progress_keybag_write("actual tail\n", 12, "tail", 1);
    assert(!strcmp(keybag_lines[1], "actual tail"));
    free(phone_pixels);
    puts("PASS: framebuffer/map bounds, root state, panic formatting, truncation, first-fault retention and frozen observer");
    return 0;
}
