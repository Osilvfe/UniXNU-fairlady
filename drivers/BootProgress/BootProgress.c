// SPDX-License-Identifier: BSD-2-Clause-Patent
#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>
#ifndef BOOT_PROGRESS_TEST
#include <pexpert/pexpert.h>
#include <pexpert/arm64/boot.h>
#include <machine/machine_routines.h>
#include <kern/clock.h>
#include <kern/thread_call.h>
#include <kern/thread.h>
#include <kern/task.h>
#include <arm/thread.h>
#include <kern/boot_progress.h>
#include <kern/early_boot_progress.h>
#include <arm64/proc_reg.h>
#include <mach/arm/thread_status.h>
#include <sys/errno.h>
#include <kern/misc_protos.h>
#include <libsa/string.h>
extern int proc_selfpid(void);
extern void proc_selfname(char *, int);
_Static_assert(ARM_PGBYTES == 4096 && (T0SZ_BOOT == 25 || T0SZ_BOOT == 26) && CACHE_ATTRINDX_WRITECOMB == 1,
               "Early framebuffer map requires the native 4 KiB bootstrap ABI");
#endif
#include <DiagFont.h>

#ifndef XNU_FAIRLADY_SCANOUT_HUD
#define XNU_FAIRLADY_SCANOUT_HUD 0
#endif
#ifndef XNU_FAIRLADY_UI_ROLE_PROBE
#define XNU_FAIRLADY_UI_ROLE_PROBE 0
#endif
#ifndef XNU_FAIRLADY_LSD_TRACE
#define XNU_FAIRLADY_LSD_TRACE 0
#endif
#ifndef XNU_FAIRLADY_LSD_ACTIVITY
#define XNU_FAIRLADY_LSD_ACTIVITY 0
#endif
#ifndef XNU_FAIRLADY_LSD_LONGRUN
#define XNU_FAIRLADY_LSD_LONGRUN 0
#endif
#ifndef XNU_FAIRLADY_STORE_PROBE
#define XNU_FAIRLADY_STORE_PROBE 0
#endif
#ifndef XNU_FAIRLADY_STORE_SCAN
#define XNU_FAIRLADY_STORE_SCAN 0
#endif
#ifndef XNU_FAIRLADY_PERSIST_DATA
#define XNU_FAIRLADY_PERSIST_DATA 0
#endif
#if XNU_FAIRLADY_PERSIST_DATA
extern volatile uint32_t native_data_persist_state, native_data_persist_gpt, native_data_persist_gpt_after;
extern volatile uint64_t native_data_persist_present, native_data_persist_writes, native_data_persist_errors;
extern unsigned native_owner_persistent_init, native_owner_persistent_error;
#endif
_Static_assert(!XNU_FAIRLADY_STORE_SCAN || XNU_FAIRLADY_STORE_PROBE,
               "Store scan requires the read-only probe profile");
#if XNU_FAIRLADY_STORE_PROBE
#include "StoreProbeState.h"
#endif
_Static_assert(!XNU_FAIRLADY_LSD_ACTIVITY || (XNU_FAIRLADY_LSD_TRACE && XNU_FAIRLADY_UI_ROLE_PROBE),
               "LSD activity requires trace and role slots");

_Static_assert(offsetof(boot_args, Video) == 0x28, "DarwinBoot video ABI");
_Static_assert(offsetof(boot_args, physBase) == 0x10, "DarwinBoot memory ABI");

extern volatile uint32_t armdt_platform_configured, armcpu_registered, armcpu_gic_ready;
extern volatile uint64_t armcpu_timer_interrupts;
extern volatile uint32_t armcpu_gic_boot[8];
extern void early_boot_progress_vectors_done(void);
extern volatile uint32_t native_ufs_probe_calls __attribute__((weak));
extern volatile uint32_t native_ufs_matched __attribute__((weak));
extern volatile uint32_t native_ufs_probe_requested __attribute__((weak));
extern volatile uint32_t native_ufs_mapped __attribute__((weak));
extern volatile uint32_t native_ufs_status __attribute__((weak));
extern volatile uint32_t native_ufs_root_step __attribute__((weak));
extern const char *volatile native_ufs_root_failure __attribute__((weak));
extern volatile uint32_t native_ufs_blocks_published __attribute__((weak));
extern volatile uint64_t native_ufs_block_reads __attribute__((weak));
extern volatile uint64_t native_ufs_block_failures __attribute__((weak));
extern volatile int native_owner_data_status __attribute__((weak));
extern volatile int native_owner_data_stage __attribute__((weak));
extern volatile int native_owner_data_readonly __attribute__((weak));
extern unsigned native_owner_data_directories __attribute__((weak));
extern volatile uint32_t native_ram_block_ready __attribute__((weak));
extern volatile uint64_t native_ram_block_bytes __attribute__((weak));
extern volatile uint64_t native_ram_block_writes __attribute__((weak));
extern volatile uint64_t native_ram_block_failures __attribute__((weak));
extern volatile uint32_t native_watchdog_compat_started __attribute__((weak));
extern volatile uint32_t native_watchdog_compat_opens __attribute__((weak));
extern volatile uint32_t native_watchdog_compat_checks __attribute__((weak));
extern volatile uint32_t native_watchdog_compat_closes __attribute__((weak));
extern volatile uint32_t native_watchdog_compat_rejections __attribute__((weak));
extern volatile uint32_t native_watchdog_compat_boot_stage_writes __attribute__((weak));
extern volatile uint32_t native_watchdog_compat_boot_stage __attribute__((weak));
extern volatile uint32_t native_legacy_stage __attribute__((weak));
extern volatile uint32_t native_legacy_client_calls __attribute__((weak));
extern volatile uint32_t native_legacy_transfer_calls __attribute__((weak));
extern volatile int native_legacy_transfer_status __attribute__((weak));
extern void native_legacy_progress_line(unsigned, char *, size_t) __attribute__((weak));
extern void native_legacy_wire_progress_line(unsigned, char *, size_t) __attribute__((weak));
extern void native_legacy_scanout_line(char *, size_t) __attribute__((weak));
extern void native_ui_snapshot(void) __attribute__((weak));
extern void native_ui_progress_line(unsigned, char *, size_t) __attribute__((weak));
extern void native_lsd_storage_line(char *, size_t) __attribute__((weak));
extern unsigned long cs_native4k_full_blocks __attribute__((weak));
extern unsigned long cs_native4k_ready_blobs __attribute__((weak));
extern uint64_t native_init_cache_syscalls __attribute__((weak));
extern char native_init_cache_discovery[112] __attribute__((weak));
extern char native_init_cache_failure[112] __attribute__((weak));
extern volatile int native_owner_cache_status __attribute__((weak));
extern volatile int native_owner_cache_native_union __attribute__((weak));
extern volatile uint64_t native_owner_cache_dyld_flags __attribute__((weak));
extern unsigned long mem_size __attribute__((weak));
extern unsigned vm_page_free_count __attribute__((weak));
extern unsigned vm_page_wire_count __attribute__((weak));
extern unsigned memorystatus_available_pages __attribute__((weak));
extern unsigned memorystatus_available_pages_critical __attribute__((weak));

// These values are also read by the stackless fatal exception entry.
uint64_t early_boot_args_pa, early_boot_phys_base, early_boot_virt_base;
uint64_t early_boot_stage;
static const uint64_t font[] = GLYPH_FONT;
static uintptr_t framebuffer, framebuffer_pa;
static unsigned width, height, stride, column, row = 6;
static unsigned log_top = 6;
static uint64_t poll_count;
static uint64_t handoff_memory_size;
static thread_call_t poll_call;
static int busy; // shortcut: single-core observer, add SMP synchronization before enabling more CPUs.
enum { SCALE = 3, CELL = 6 * SCALE, LINE = 14 * SCALE, LOG_TOP = 6 };
enum { UI_PROCESS_ROWS = 9, UI_EXIT_TARGETS = 3, UI_ROWS = UI_PROCESS_ROWS + UI_EXIT_TARGETS };
enum { HISTORY = 8, STAGE_BYTES = 80 };
static char stages[HISTORY][STAGE_BYTES], root_stage[STAGE_BYTES], root_detail[192];
static unsigned stage_count, panic_state, panic_limit, panic_clipped, panic_content_rows;
static unsigned console_pending;
static unsigned scanout_owned;
#if XNU_FAIRLADY_SCANOUT_HUD
_Alignas(8) static unsigned scanout_gate;
enum { HUD_ROWS = XNU_FAIRLADY_LSD_TRACE ? 14 : XNU_FAIRLADY_UI_ROLE_PROBE ? 12 : 3 };
_Alignas(8) static unsigned hud_dirty;
static char hud_lines[HUD_ROWS][96];
static void scanout_overlay(void);
#endif
static char display_lines[3][96];
static char ui_lines[UI_ROWS][96];
#ifdef BOOT_PROGRESS_TEST
static unsigned test_barriers;
#endif
static char cache_calls[8][112];
static unsigned cache_call_count;
enum { KEYBAG_LINES = 4, KEYBAG_LINE_BYTES = 96 };
static char keybag_lines[KEYBAG_LINES][KEYBAG_LINE_BYTES], keybag_write_status[112];
static unsigned keybag_line_index, keybag_line_length, keybag_completed;
static char reboot_context[112], reboot_message[96];
static uint64_t root_sequence, root_value, root_tick, fault_esr, fault_pc, fault_far, fault_psr;
static int fault_valid;
char boot_progress_panic_text[2048];
struct UserTrapState {
    unsigned valid, capturing, target, frame_count, complete, signal;
    int pid, instruction_error, frame_error, image_error, text_error[2];
    uint32_t esr, instruction;
    uint64_t pc, lr, sp, fp, far, slide, image, dyld_info, registers[4], frames[6];
    int reason_error;
    unsigned reason_source;
    char reason[256];
    uint64_t throw_frames[12];
    unsigned throw_count;
    int throw_error;
    char name[32];
    char text[2][128];
};
static struct UserTrapState user_trap;
static struct {
    unsigned valid;
    int pid, status;
    unsigned name_space;
    uint64_t code;
    char name[32];
} process_exit;
static const char *ui_exit_names[UI_EXIT_TARGETS] = {"backboardd", "SpringBoard", "containermanagerd"};
static const char *ui_exit_labels[UI_EXIT_TARGETS] = {"BB", "SB", "CM"};
struct ui_exit_event {
    int pid, status;
    unsigned name_space;
    uint64_t code;
};
static struct {
    unsigned count, failures;
    struct ui_exit_event first_failure, last;
} ui_exits[UI_EXIT_TARGETS];
static struct {
    unsigned valid;
    int pid, exception, signal;
    uint64_t code, subcode;
    char name[32];
} user_exception;
static int critical_exit_pid;
static int watchdog_exit_pid, watchdog_exit_status;
static char critical_exit[128];
extern int vsnprintf(char *, size_t, const char *, va_list);

static void barrier(void)
{
#ifndef BOOT_PROGRESS_TEST
    __asm__ volatile("dsb sy" ::: "memory");
#else
    test_barriers++;
#endif
}

static uint64_t irq_save(void)
{
    uint64_t flags = 0;
#ifndef BOOT_PROGRESS_TEST
    __asm__ volatile("mrs %0, daif; msr daifset, #15" : "=r"(flags) :: "memory");
#endif
    return flags;
}

static void irq_restore(uint64_t flags)
{
#ifndef BOOT_PROGRESS_TEST
    __asm__ volatile("msr daif, %0" :: "r"(flags) : "memory");
#else
    (void)flags;
#endif
}

static uint64_t frequency(void)
{
    uint64_t value = 19200000;
#ifndef BOOT_PROGRESS_TEST
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(value));
#endif
    return value;
}

static uint64_t counter(void)
{
    uint64_t value = 0;
#ifndef BOOT_PROGRESS_TEST
    __asm__ volatile("mrs %0, cntvct_el0" : "=r"(value));
#endif
    return value;
}

static void copy_line(char *to, size_t size, const char *from)
{
    size_t i = 0;
    if (from) for (; i + 1 < size && from[i]; i++)
        to[i] = from[i] >= 32 && from[i] <= 126 ? from[i] : ' ';
    to[i] = 0;
}

static void record_stage(const char *s)
{
    copy_line(stages[stage_count % HISTORY], STAGE_BYTES, s);
    stage_count++;
}

static int geometry(uintptr_t base, uint64_t w, uint64_t h, uint64_t pitch, uint64_t depth)
{
    return base != 0 && (base & 3) == 0 && (depth & 255) == 32 &&
        w >= CELL && w <= 8192 && h >= (LOG_TOP + 1) * LINE && h <= 8192 &&
        pitch >= w * 4 && pitch <= 32768 && (pitch & 3) == 0 &&
        pitch * h <= 64 * 1024 * 1024 && base <= UINTPTR_MAX - pitch * h;
}

static void clear_line(unsigned y)
{
    if (!framebuffer || y + LINE > height) return;
    for (unsigned dy = 0; dy < LINE; dy++) {
        volatile uint32_t *pixels = (volatile uint32_t *)framebuffer + (y + dy) * stride;
        for (unsigned x = 0; x < width; x++) pixels[x] = 0xff000000;
    }
}

static void glyph(unsigned char c, unsigned x, unsigned y, uint32_t color)
{
    if (!framebuffer || x + CELL > width || y + LINE > height) return;
    if (c < 32 || c > 126) c = '?';
    uint64_t bits = font[c - 32];
    for (unsigned gy = 0; gy < 12; gy++) {
        unsigned scan = (unsigned)((gy < 6 ? bits >> 32 : bits & 0xffffffff) >> ((gy % 6) * 5));
        for (unsigned dy = 0; dy < SCALE; dy++) {
            volatile uint32_t *line = (volatile uint32_t *)framebuffer + (y + gy * SCALE + dy) * stride + x;
            for (unsigned gx = 0; gx < 6; gx++) {
                uint32_t pixel = gx < 5 && ((scan >> gx) & 1) ? color : 0xff000000;
                for (unsigned dx = 0; dx < SCALE; dx++) line[gx * SCALE + dx] = pixel;
            }
        }
    }
}

static void putc_raw(char c)
{
    if (!framebuffer) return;
    if (panic_state && row >= panic_limit) { panic_clipped = 1; return; }
    if (c == '\t') c = ' ';
    if (c == '\r') { column = 0; return; }
    if (c == '\n' || (column + 1) * CELL > width) {
        column = 0;
        row++;
        if (panic_state && row >= panic_limit) { panic_clipped = 1; return; }
        if ((row + 1) * LINE > height) row = log_top;
        clear_line(row * LINE);
        if (c == '\n') return;
    }
    glyph((unsigned char)c, column++ * CELL, row * LINE, 0xffffffff);
}

static void text_raw(const char *s)
{
    while (*s) putc_raw(*s++);
}

static void __attribute__((format(printf, 1, 2))) format_raw(const char *format, ...)
{
    char message[192];
    va_list args;
    va_start(args, format);
    vsnprintf(message, sizeof(message), format, args);
    va_end(args);
    text_raw(message);
}

static void limited_text_raw(const char *text, unsigned lines)
{
    unsigned limit = row + (lines ? lines : 1);
    while (*text) {
        if ((*text == '\n' || (column + 1) * CELL > width) && row + 1 >= limit) break;
        putc_raw(*text++);
    }
    if (*text == '\n' && !text[1]) text++;
    if (*text) {
        row = limit - 1; column = 0; clear_line(row * LINE);
        text_raw("... [details shortened]\n");
        panic_clipped = 1;
    } else if (column) putc_raw('\n');
}

static void hex_raw(uint64_t n)
{
    for (int shift = 60; shift >= 0; shift -= 4) {
        unsigned digit = (unsigned)(n >> shift) & 15;
        putc_raw((char)(digit < 10 ? '0' + digit : 'a' + digit - 10));
    }
}

static void value_raw(const char *name, uint64_t n)
{
    text_raw(name); text_raw(" 0x"); hex_raw(n); putc_raw('\n');
}

static void native_ufs_state_raw(void)
{
    if (&native_ufs_probe_calls == NULL) return;
    if (native_ufs_block_failures)
        format_raw("UFS failures=%llu reads=%llu\n", (unsigned long long)native_ufs_block_failures,
                   (unsigned long long)native_ufs_block_reads);
    if (native_ufs_root_failure) {
        text_raw("UFS: "); limited_text_raw(native_ufs_root_failure, 3);
    }
}

static void memory_state_raw(void)
{
    format_raw("RAM MiB=%llu/%llu free=%u wired=%u\n",
               (unsigned long long)(handoff_memory_size >> 20),
               (unsigned long long)((&mem_size ? mem_size : 0) >> 20),
               &vm_page_free_count ? vm_page_free_count : 0,
               &vm_page_wire_count ? vm_page_wire_count : 0);
    format_raw("pages available=%u critical=%u\n",
               &memorystatus_available_pages ? memorystatus_available_pages : 0,
               &memorystatus_available_pages_critical ? memorystatus_available_pages_critical : 0);
}

void boot_progress_bind(uintptr_t base, unsigned w, unsigned h, unsigned pitch, unsigned depth)
{
    if (panic_state) return;
    if (!geometry(base, w, h, pitch, depth)) return;
    framebuffer = base; width = w; height = h; stride = pitch / 4;
    if ((row + 1) * LINE > height) row = log_top;
    if ((column + 1) * CELL > width) column = 0;
}

int boot_progress_active(void) { return framebuffer != 0; }

void boot_progress_putc(char c)
{
    uint64_t flags = irq_save();
    if (!busy && !panic_state && !scanout_owned) {
        busy = 1;
        putc_raw(c);
        if (c == '\n' || ++console_pending >= 64) { barrier(); console_pending = 0; }
        busy = 0;
    }
    irq_restore(flags);
}

void boot_progress_stage(const char *s)
{
    uint64_t flags = irq_save();
    if (!busy && !panic_state) {
        busy = 1;
        record_stage(s);
        if (!scanout_owned) {
            if (column) putc_raw('\n');
            text_raw("[XNU] "); text_raw(s); putc_raw('\n'); barrier();
        }
        busy = 0;
    }
    irq_restore(flags);
}

void boot_progress_root(const char *stage, const char *detail, uint64_t value)
{
    uint64_t flags = irq_save();
    if (!panic_state && !busy) {
        busy = 1;
        copy_line(root_stage, sizeof(root_stage), stage);
        copy_line(root_detail, sizeof(root_detail), detail);
        root_value = value; root_tick = counter(); root_sequence++;
        record_stage(stage);
        char *entry = stages[(stage_count - 1) % HISTORY];
        unsigned n = 0;
        while (entry[n]) n++;
        if (root_detail[0] && n + 3 < STAGE_BYTES) {
            entry[n++] = ':'; entry[n++] = ' ';
            copy_line(entry + n, STAGE_BYTES - n, root_detail);
        }
        if (scanout_owned) { busy = 0; irq_restore(flags); return; }
        if (column) putc_raw('\n');
        text_raw("[ROOT] "); text_raw(root_stage); text_raw(" value=0x"); hex_raw(value); putc_raw('\n');
        if (root_detail[0]) { text_raw(root_detail); putc_raw('\n'); }
        unsigned saved_row = row, saved_column = column;
        row = LOG_TOP - 1; column = 0; clear_line(row * LINE);
        text_raw("ROOT ");
        for (unsigned i = 0; root_stage[i] && column < width / CELL; i++) putc_raw(root_stage[i]);
        row = saved_row; column = saved_column;
        barrier(); busy = 0;
    }
    irq_restore(flags);
}

void boot_progress_cache_call(const char *message)
{
    uint64_t flags = irq_save();
    if (!panic_state) {
        copy_line(cache_calls[cache_call_count % 8], sizeof(cache_calls[0]), message);
        cache_call_count++;
    }
    irq_restore(flags);
}

void boot_progress_keybag_write(const char *bytes, size_t count, const char *status, int discontinuous)
{
    uint64_t flags = irq_save();
    if (!panic_state) {
        copy_line(keybag_write_status, sizeof(keybag_write_status), status);
        if (discontinuous) {
            keybag_line_length = 0;
            keybag_lines[keybag_line_index][0] = 0;
        }
        for (size_t index = 0; index < count; index++) {
            unsigned char value = (unsigned char)bytes[index];
            if (value == '\r') continue;
            if (value == '\n') {
                if (!keybag_line_length) continue;
                if (keybag_completed < KEYBAG_LINES - 1) keybag_completed++;
                keybag_line_index = (keybag_line_index + 1) % KEYBAG_LINES;
                keybag_line_length = 0;
                keybag_lines[keybag_line_index][0] = 0;
                continue;
            }
            if (value < 32 || value > 126) value = value == '\t' ? ' ' : '.';
            char *line = keybag_lines[keybag_line_index];
            if (keybag_line_length == KEYBAG_LINE_BYTES - 1) {
                for (unsigned offset = 1; offset < keybag_line_length; offset++) line[offset - 1] = line[offset];
                keybag_line_length--;
            }
            line[keybag_line_length++] = (char)value;
            line[keybag_line_length] = 0;
        }
    }
    irq_restore(flags);
}

void boot_progress_reboot(const char *name, int pid, unsigned options, const char *message)
{
    uint64_t flags = irq_save();
    if (!panic_state) {
        extern int snprintf(char *, size_t, const char *, ...);
        snprintf(reboot_context, sizeof(reboot_context), "REBOOT REQUEST %s[%d] opt=0x%x", name, pid, options);
        copy_line(reboot_message, sizeof(reboot_message), message ? message : "");
    }
    irq_restore(flags);
}

static void keybag_state_raw(void)
{
    if (!reboot_context[0]) return;
    text_raw(reboot_context); putc_raw('\n');
    if (reboot_message[0]) limited_text_raw(reboot_message, 2);
    if (!keybag_write_status[0]) return;
    unsigned count = keybag_completed + (keybag_line_length != 0);
    unsigned start = (keybag_line_index + KEYBAG_LINES - keybag_completed) % KEYBAG_LINES;
    if (count > 2) { start = (start + count - 2) % KEYBAG_LINES; count = 2; }
    for (unsigned index = 0; index < count; index++) {
        limited_text_raw(keybag_lines[(start + index) % KEYBAG_LINES], 2);
    }
}

static void ram_data_state_raw(void)
{
    if (!&native_owner_data_status || native_owner_data_status == -1) return;
    format_raw("RAM Data stage=%d status=%d RO=%d ready=%u\n",
               &native_owner_data_stage ? native_owner_data_stage : 0, native_owner_data_status,
               &native_owner_data_readonly ? native_owner_data_readonly : -1,
               &native_ram_block_ready ? native_ram_block_ready : 0);
    format_raw("writes=%llu fail=%llu dirs=%u (volatile)\n",
               (unsigned long long)(&native_ram_block_writes ? native_ram_block_writes : 0),
               (unsigned long long)(&native_ram_block_failures ? native_ram_block_failures : 0),
               &native_owner_data_directories ? native_owner_data_directories : 0);
}

static void watchdog_compat_state_raw(void)
{
    if (&native_watchdog_compat_started == NULL) return;
    format_raw("WD svc=%u open=%u check=%u close=%u reject=%u\n",
               native_watchdog_compat_started, native_watchdog_compat_opens,
               native_watchdog_compat_checks, native_watchdog_compat_closes,
               native_watchdog_compat_rejections);
    format_raw("PMU stage=0x%x writes=%u (RAM, no hardware)\n",
               native_watchdog_compat_boot_stage, native_watchdog_compat_boot_stage_writes);
    if (watchdog_exit_pid && (!process_exit.valid || process_exit.pid != watchdog_exit_pid))
        format_raw("watchdogd[%d] status=0x%x\n", watchdog_exit_pid, (unsigned)watchdog_exit_status);
}

static void user_trap_state_raw(void)
{
    if (!user_trap.valid) return;
    format_raw("FIRST %s %s[%d] ESR=%x insn=%x\n",
               user_trap.esr >> 26 == 0x3c ? "BRK" : "FAULT",
               user_trap.name, user_trap.pid, user_trap.esr, user_trap.instruction);
    format_raw("PC=%llx LR=%llx\n", (unsigned long long)user_trap.pc, (unsigned long long)user_trap.lr);
    if (user_trap.instruction_error)
        format_raw("instruction copy error=%d\n", user_trap.instruction_error);
    text_raw("FP chain:\n");
    for (unsigned index = 0; index < user_trap.frame_count; index++) {
        format_raw("%llx", (unsigned long long)user_trap.frames[index]);
        putc_raw(index % 2 || index + 1 == user_trap.frame_count ? '\n' : ' ');
    }
    for (unsigned index = 0; index < 2; index++) {
        if (user_trap.text[index][0]) {
            text_raw(index ? "x8: " : "x0: "); limited_text_raw(user_trap.text[index], 2);
        }
    }
    if (user_trap.frame_error) format_raw("frame copy error=%d\n", user_trap.frame_error);
}

#include "UserFaultTrace.h"
#include "ContainerXpcTrace.h"
#include "ContainerCallTrace.h"
#include "LsdTrace.h"

static void process_exit_state_raw(void)
{
    if (process_exit.valid) {
        format_raw("EXIT %s[%d] status=%x ns=%u code=%llx\n", process_exit.name,
                   process_exit.pid, (unsigned)process_exit.status, process_exit.name_space,
                   (unsigned long long)process_exit.code);
    } else if (critical_exit_pid) {
        limited_text_raw(critical_exit, 2);
    }
    if (user_exception.valid)
        format_raw("UX %s[%d] exc=%d sig=%d code=%llx pc=%llx\n", user_exception.name,
                   user_exception.pid, user_exception.exception, user_exception.signal,
                   (unsigned long long)user_exception.code, (unsigned long long)user_exception.subcode);
}

static void ui_progress_line(unsigned line, char *buffer, size_t capacity)
{
    if (line < UI_PROCESS_ROWS) {
        if (line && ui_fault_ready()) user_fault_line(line - 1, buffer, capacity);
        else if (native_legacy_wire_progress_line) native_legacy_wire_progress_line(line, buffer, capacity);
        else if (line >= 3) container_xpc_line(line - 3, buffer, capacity);
        else native_ui_progress_line(line, buffer, capacity);
        return;
    }
    unsigned index = line - UI_PROCESS_ROWS;
    if (index >= UI_EXIT_TARGETS) { if (capacity) buffer[0] = 0; return; }
    if (index == 2 && (__atomic_load_n(&container_call.samples, __ATOMIC_RELAXED) ||
                      __atomic_load_n(&container_call.daemon_pid, __ATOMIC_RELAXED))) {
        container_call_line(buffer, capacity); return;
    }
    if (!ui_exits[index].count) {
        snprintf(buffer, capacity, "%s X=0 E=0 (no named exit captured)", ui_exit_labels[index]);
        return;
    }
    const struct ui_exit_event *event = ui_exits[index].failures ?
        &ui_exits[index].first_failure : &ui_exits[index].last;
    snprintf(buffer, capacity, "%s X=%u E=%u %s=%d st=%x ns=%u c=%llx", ui_exit_labels[index],
             ui_exits[index].count, ui_exits[index].failures,
             ui_exits[index].failures ? "first" : "last", event->pid,
             (unsigned)event->status, event->name_space, (unsigned long long)event->code);
}

static void panic_halt(void)
{
    barrier();
#ifndef BOOT_PROGRESS_TEST
    for (;;) __asm__ volatile("wfe");
#endif
}

static void panic_open(const char *title)
{
    scanout_owned = 0;
#if XNU_FAIRLADY_SCANOUT_HUD
    __atomic_store_n(&scanout_gate, 0, __ATOMIC_RELEASE);
#endif
    panic_state = 1; busy = 1; panic_clipped = 0;
    panic_limit = height / LINE - 2;
    for (unsigned y = 0; y + LINE <= height; y += LINE) clear_line(y);
    for (unsigned y = 0; y < 12; y++) {
        volatile uint32_t *pixels = (volatile uint32_t *)framebuffer + y * stride;
        for (unsigned x = 0; x < width; x++)
            pixels[x] = x < width / 3 ? 0xffff4040 : x < 2 * width / 3 ? 0xff40ff40 : 0xff4080ff;
    }
    row = 1; column = 0; text_raw(title); putc_raw('\n');
}

static void panic_footer(const char *status)
{
    if (!panic_content_rows) panic_content_rows = row;
    unsigned clipped = panic_clipped;
    panic_limit = height / LINE;
    row = panic_limit - 2; column = 0; clear_line(row * LINE); clear_line((row + 1) * LINE);
    text_raw(clipped ? "DETAILS SHORTENED\n" : "\n");
    text_raw(status); barrier();
}

void boot_progress_panic(const char *format, va_list *args, unsigned long caller,
                         unsigned reason, uint64_t options)
{
    if (!framebuffer) return;
    irq_save();
    if (panic_state) {
        panic_footer("NESTED PANIC: first message preserved"); panic_halt(); return;
    }
    panic_open("OnePlus 15T / XNU PANIC / RUN90");
    value_raw("caller", caller);
    unsigned message_row = row;
    text_raw("MESSAGE (formatting...)\n"); barrier();
    if (format && args) {
        va_list copy;
        va_copy(copy, *args);
        int n = vsnprintf(boot_progress_panic_text, sizeof(boot_progress_panic_text), format, copy);
        va_end(copy);
        if (n < 0) copy_line(boot_progress_panic_text, sizeof(boot_progress_panic_text), "<panic formatting failed>");
        if (n >= (int)sizeof(boot_progress_panic_text)) panic_clipped = 1;
    } else {
        copy_line(boot_progress_panic_text, sizeof(boot_progress_panic_text), format ? format : "<no panic format>");
    }
    for (unsigned r = message_row; r < row && r < panic_limit; r++) clear_line(r * LINE);
    row = message_row; column = 0; text_raw("MESSAGE\n");
    unsigned message_lines = row < panic_limit ? (panic_limit - row) / 4 : 1;
    limited_text_raw(boot_progress_panic_text, message_lines > 12 ? 12 : message_lines);
    process_exit_state_raw();
    user_trap_state_raw();
    watchdog_compat_state_raw();
    if (native_legacy_progress_line) {
        for (unsigned line = 0; line < 3; line++) {
            char display[96];
            native_legacy_progress_line(line, display, sizeof(display));
            limited_text_raw(display, 1);
        }
    } else if (&native_legacy_stage)
        format_raw("DISPLAY stage=%u client=%u copy=%u status=%x\n", native_legacy_stage,
                   native_legacy_client_calls, native_legacy_transfer_calls, (unsigned)native_legacy_transfer_status);
    keybag_state_raw();
    if (native_ui_progress_line) {
        unsigned process_rows = UI_PROCESS_ROWS;
        for (unsigned line = 0; line < process_rows; line++) {
            char ui[96];
            ui_progress_line(line, ui, sizeof(ui));
            limited_text_raw(ui, 1);
        }
        for (unsigned line = UI_PROCESS_ROWS; line < UI_ROWS; line++) {
            char ui[96];
            ui_progress_line(line, ui, sizeof(ui));
            limited_text_raw(ui, 1);
        }
    }
    ram_data_state_raw();
    memory_state_raw();
    native_ufs_state_raw();
    format_raw("reason=%u options=%llx\n", reason, (unsigned long long)options);
    if (fault_valid) {
        format_raw("KERNEL ESR=%llx PC=%llx\n", (unsigned long long)fault_esr, (unsigned long long)fault_pc);
        format_raw("FAR=%llx PSR=%llx\n", (unsigned long long)fault_far, (unsigned long long)fault_psr);
    }
    text_raw("last: "); limited_text_raw(stage_count ? stages[(stage_count - 1) % HISTORY] : "none", 2);
    text_raw("root: "); limited_text_raw(root_sequence ? root_stage : "not entered", 2);
    panic_footer("HALTED: no software reboot"); panic_halt();
}

// No kernel services, stack protector, SIMD, or relocated pointers on this path.
void early_boot_progress_init(boot_args *args)
{
    early_boot_args_pa = (uintptr_t)args;
    early_boot_phys_base = args->physBase;
    early_boot_virt_base = args->virtBase;
    handoff_memory_size = args->memSize;
    early_boot_stage = 1;
    panic_state = 0; stage_count = 0; root_sequence = 0; fault_valid = 0; panic_content_rows = 0;
    console_pending = 0; scanout_owned = 0;
#if XNU_FAIRLADY_SCANOUT_HUD
    scanout_gate = 0;
    hud_dirty = 1;
#endif
    user_trap.valid = 0; user_trap.capturing = 0; user_trap.target = 0;
    user_trap.complete = 0;
    user_fault_reset();
    container_call_reset();
#if XNU_FAIRLADY_LSD_TRACE
    lsd_trace_reset();
#endif
    process_exit.valid = 0; user_exception.valid = 0;
    for (unsigned index = 0; index < UI_EXIT_TARGETS; index++) {
        ui_exits[index].count = 0; ui_exits[index].failures = 0;
        ui_exits[index].first_failure.pid = 0; ui_exits[index].last.pid = 0;
    }
    watchdog_exit_pid = 0; watchdog_exit_status = 0;
    critical_exit_pid = 0; critical_exit[0] = 0;
    cache_call_count = 0;
    keybag_line_index = 0; keybag_line_length = 0; keybag_completed = 0;
    keybag_lines[0][0] = 0; keybag_write_status[0] = 0;
    reboot_context[0] = 0; reboot_message[0] = 0;
    boot_progress_panic_text[0] = 0;
    log_top = native_ui_progress_line && args->Video.v_height >= (16 + UI_ROWS) * LINE ? LOG_TOP + UI_ROWS : LOG_TOP;
    framebuffer = 0; column = 0; row = log_top; busy = 0;
    for (unsigned line = 0; line < 3; line++) display_lines[line][0] = 0;
    for (unsigned line = 0; line < UI_ROWS; line++) ui_lines[line][0] = 0;
    framebuffer_pa = 0;
    if (!geometry(args->Video.v_baseAddr, args->Video.v_width, args->Video.v_height,
                  args->Video.v_rowBytes, args->Video.v_depth)) return;
    boot_progress_bind(args->Video.v_baseAddr, (unsigned)args->Video.v_width, (unsigned)args->Video.v_height,
                       (unsigned)args->Video.v_rowBytes, (unsigned)args->Video.v_depth);
    framebuffer_pa = framebuffer;
    for (unsigned y = 0; y + LINE <= height; y += LINE) clear_line(y);
    unsigned saved = row;
    row = 0; text_raw("OnePlus 15T / source XNU / RUN90"); row = saved; column = 0;
    boot_progress_stage("S1: XNU entry, MMU off");
    value_raw("args PA", (uintptr_t)args);
    value_raw("RAM PA", args->physBase);
    value_raw("RAM VA", args->virtBase);
    value_raw("RAM bytes", args->memSize);
    value_raw("CNTFRQ Hz", frequency());
    barrier();
}

// Called with MMU off. Extend the existing TTBR0 identity map only over GOP.
int early_boot_progress_map(uint64_t *l1, uintptr_t free_page, uintptr_t end)
{
    const uint64_t block = 1ULL << 21, table_mask = 0x0000fffffffff000ULL;
    if (!framebuffer) return 1;
    uint64_t first = framebuffer_pa & ~(block - 1);
    uint64_t limit = (framebuffer_pa + (uint64_t)stride * 4 * height + block - 1) & ~(block - 1);
    // The kernel selects a full or half L1 table; never alias addresses beyond it.
    if (limit > (1ULL << (64 - T0SZ_BOOT)) || (free_page & 4095) || (end & 4095)) return 0;
    for (uint64_t pa = first; pa < limit; pa += block) {
        uint64_t *slot = &l1[(pa >> 30) & 511];
        if (*slot == 0) {
            if (free_page > end || end - free_page < 4096) return 0;
            volatile uint64_t *page = (volatile uint64_t *)free_page;
            for (unsigned i = 0; i < 512; i++) page[i] = 0;
            *slot = free_page | 3;
            free_page += 4096;
        }
        if ((*slot & 3) != 3) return 0;
        uint64_t *l2 = (uint64_t *)(uintptr_t)(*slot & table_mask);
        // Attr1 = normal non-cacheable in XNU's MAIR, outer-shareable, AF, EL1 RW, XN.
        uint64_t mapping = pa | (1ULL << 54) | (1ULL << 53) | 0x605;
        if (l2[(pa >> 21) & 511] != 0 && l2[(pa >> 21) & 511] != mapping) return 0;
        l2[(pa >> 21) & 511] = mapping;
    }
    barrier();
    early_boot_stage = 2;
    boot_progress_stage("S2: bootstrap maps ready");
    return 1;
}

void early_boot_progress_mmu_on(void) { early_boot_stage = 3; boot_progress_stage("S3: MMU enabled"); }
void early_boot_progress_arm_init(void) { early_boot_stage = 4; boot_progress_stage("S4: arm_init entered"); }
void early_boot_progress_suspend(void) { early_boot_stage = 0x50; barrier(); framebuffer = 0; }

void early_boot_progress_vm_ready(void)
{
    uintptr_t mapped = framebuffer_pa ? ml_io_map_wcomb(framebuffer_pa, (uint64_t)stride * 4 * height) : 0;
    if (mapped) framebuffer = mapped;
    early_boot_progress_vectors_done();
    early_boot_stage = 6;
    boot_progress_stage("S6: kernel VM and exception vectors ready");
}

void boot_progress_init(void)
{
    early_boot_stage = 5;
    boot_progress_stage("S5: PE_init_platform ready");
    value_raw("kernel timebase Hz", gPEClockFrequencyInfo.timebase_frequency_hz);
    barrier();
}

// The assembly fatal path re-enters with physical addresses and MMU/cache off.
void early_boot_progress_fatal(boot_args *args, uint64_t esr, uint64_t elr, uint64_t far, uint64_t spsr, uint64_t stage)
{
    early_boot_progress_init(args);
    if (framebuffer) panic_open("OnePlus 15T / EARLY EXCEPTION / RUN90");
    value_raw("last checkpoint", stage);
    value_raw("ESR_EL1", esr); value_raw("ELR_EL1", elr);
    value_raw("FAR_EL1", far); value_raw("SPSR_EL1", spsr);
    if (framebuffer) panic_footer("HALTED: no software reboot");
    panic_halt();
}

void boot_progress_kernel_exception(uint64_t esr, uint64_t elr, uint64_t far)
{
    uint64_t flags = irq_save();
    if (panic_state) {
        panic_limit = height / LINE;
        row = panic_limit - 2; column = 0; clear_line(row * LINE); clear_line((row + 1) * LINE);
        text_raw("NESTED EXCEPTION ESR "); hex_raw(esr); putc_raw('\n');
        text_raw("ELR "); hex_raw(elr); text_raw(" FAR "); hex_raw(far);
        panic_halt(); return;
    }
    fault_valid = 1; fault_esr = esr; fault_pc = elr; fault_far = far;
#ifndef BOOT_PROGRESS_TEST
    __asm__ volatile("mrs %0, spsr_el1" : "=r"(fault_psr));
#endif
    boot_progress_stage("kernel exception");
    value_raw("ESR_EL1", esr); value_raw("ELR_EL1", elr); value_raw("FAR_EL1", far);
    barrier(); irq_restore(flags);
}

static void poll(void *unused0, void *unused1)
{
    (void)unused0; (void)unused1;
    if (panic_state) return;
    if (native_ui_snapshot) native_ui_snapshot();
    uint64_t flags = irq_save();
    if (framebuffer && !busy && !scanout_owned) {
        busy = 1;
        unsigned saved_row = row, saved_column = column;
        row = 1; column = 0; clear_line(LINE);
        format_raw("alive=%llx pages=%x", (unsigned long long)++poll_count,
                   &memorystatus_available_pages ? memorystatus_available_pages : 0);
        row = 2; column = 0;
        if (native_legacy_progress_line) {
            for (unsigned line = 0; line < 3; line++) {
                char display[96];
                native_legacy_progress_line(line, display, sizeof(display));
                if (strcmp(display, display_lines[line])) {
                    row = line + 2; column = 0; clear_line(row * LINE);
                    for (unsigned index = 0; display[index] && column < width / CELL; index++)
                        putc_raw(display[index]);
                    copy_line(display_lines[line], sizeof(display_lines[line]), display);
                }
            }
        } else if (&native_legacy_stage) {
            clear_line(2 * LINE);
            format_raw("DISPLAY stage=%u clients=%u copies=%u status=%x", native_legacy_stage,
                       native_legacy_client_calls, native_legacy_transfer_calls, (unsigned)native_legacy_transfer_status);
        } else { clear_line(2 * LINE); text_raw("owned bytes="); hex_raw(handoff_memory_size); }
        if (log_top > LOG_TOP && native_ui_progress_line) {
            for (unsigned line = 0; line < UI_ROWS; line++) {
                char ui[96];
                ui_progress_line(line, ui, sizeof(ui));
                if (strcmp(ui, ui_lines[line])) {
                    row = LOG_TOP + line; column = 0; clear_line(row * LINE);
                    for (unsigned index = 0; ui[index] && column < width / CELL; index++) putc_raw(ui[index]);
                    copy_line(ui_lines[line], sizeof(ui_lines[line]), ui);
                }
            }
        }
        row = saved_row; column = saved_column; barrier(); busy = 0;
    }
    irq_restore(flags);
    uint64_t deadline;
#if XNU_FAIRLADY_SCANOUT_HUD
    scanout_overlay();
#endif
    clock_interval_to_deadline(1, NSEC_PER_SEC, &deadline);
    thread_call_enter_delayed(poll_call, deadline);
}

void boot_progress_start(void)
{
    poll_call = thread_call_allocate_with_options(poll, NULL, THREAD_CALL_PRIORITY_KERNEL, THREAD_CALL_OPTIONS_ONCE);
    if (!poll_call) { boot_progress_stage("timer observer allocation failed"); return; }
    boot_progress_stage("progress monitor started");
    thread_call_enter(poll_call);
}

// Existing later-stage hooks stay observational; this profile has no userspace yet.
void boot_progress_irq(uint64_t pc, uint64_t psr, uint64_t sp) { (void)pc; (void)psr; (void)sp; }
void boot_progress_poll(void) {}
int boot_progress_prepare_scanout(void)
{
    uint64_t flags = irq_save();
    if (panic_state || busy || !framebuffer) { irq_restore(flags); return 0; }
#if XNU_FAIRLADY_SCANOUT_HUD
    unsigned expected = 0;
    if (!__atomic_compare_exchange_n(&scanout_gate, &expected, 1, 0,
                                     __ATOMIC_ACQ_REL, __ATOMIC_RELAXED) && expected != 1) {
        irq_restore(flags); return 0;
    }
#endif
    scanout_owned = 1;
    irq_restore(flags);
    return 1;
}

void boot_progress_cancel_scanout(void)
{
    uint64_t flags = irq_save();
    if (!panic_state) {
        scanout_owned = 0;
#if XNU_FAIRLADY_SCANOUT_HUD
        __atomic_store_n(&scanout_gate, 0, __ATOMIC_RELEASE);
#endif
        for (unsigned line = 0; line < 3; line++) display_lines[line][0] = 0;
        for (unsigned line = 0; line < UI_ROWS; line++) ui_lines[line][0] = 0;
    }
    irq_restore(flags);
}

#if XNU_FAIRLADY_SCANOUT_HUD
static void scanout_service_line(unsigned line, char *buffer, size_t capacity)
{
#if XNU_FAIRLADY_UI_ROLE_PROBE
#if XNU_FAIRLADY_LSD_TRACE
#if XNU_FAIRLADY_PERSIST_DATA
    if (line == 2 && !ui_fault_ready()) {
        snprintf(buffer, capacity, "DATA s=%u init=%u g=%u/%u p=%llx w=%llx e=%llx/%u",
            native_data_persist_state, native_owner_persistent_init,
            native_data_persist_gpt, native_data_persist_gpt_after,
            (unsigned long long)native_data_persist_present,
            (unsigned long long)native_data_persist_writes,
            (unsigned long long)native_data_persist_errors, native_owner_persistent_error);
        return;
    }
#endif
#if XNU_FAIRLADY_STORE_PROBE
    if (line == 2 && !ui_fault_ready()) {
        unsigned state = __atomic_load_n(&fairlady_store_probe.state, __ATOMIC_ACQUIRE);
#if XNU_FAIRLADY_STORE_SCAN
        uint64_t checked = __atomic_load_n(&fairlady_store_probe.checked_blocks, __ATOMIC_ACQUIRE);
        uint64_t nonzero = __atomic_load_n(&fairlady_store_probe.nonzero_blocks, __ATOMIC_RELAXED);
        uint64_t blocks = __atomic_load_n(&fairlady_store_probe.blocks, __ATOMIC_RELAXED);
        uint64_t first_nonzero = __atomic_load_n(&fairlady_store_probe.first_nonzero, __ATOMIC_RELAXED);
        char first[20];
        if (nonzero) snprintf(first, sizeof(first), "%llx", (unsigned long long)first_nonzero);
        else copy_line(first, sizeof(first), "none");
        snprintf(buffer, capacity, "STORE RO s=%u done=%llx/%llx nz=%llx g=%u/%u bad=%s W=0",
                 state, (unsigned long long)checked, (unsigned long long)blocks,
                 (unsigned long long)nonzero,
                 __atomic_load_n(&fairlady_store_probe.gpt_before, __ATOMIC_RELAXED),
                 __atomic_load_n(&fairlady_store_probe.gpt_after, __ATOMIC_RELAXED), first);
#else
        if (state < 2) snprintf(buffer, capacity, "STORE RO state=%u", state);
        else snprintf(buffer, capacity, "STORE RO s=%u g=%u/%u h=%u z=%u L=%llx n=%llx W=0",
                      state, fairlady_store_probe.gpt_before, fairlady_store_probe.gpt_after,
                      fairlady_store_probe.header_kind, fairlady_store_probe.tail_zero,
                      (unsigned long long)fairlady_store_probe.first,
                      (unsigned long long)fairlady_store_probe.blocks);
#endif
        return;
    }
#endif
#if XNU_FAIRLADY_LSD_LONGRUN
    if (!ui_fault_ready()) {
        if (line == 6) {
            if (native_lsd_storage_line) native_lsd_storage_line(buffer, capacity);
            else copy_line(buffer, capacity, "VAR probe unavailable");
            return;
        }
        if (line == 7) { lsd_io_progress_line(buffer, capacity); return; }
        if (line == 8) {
            if (native_ui_progress_line) native_ui_progress_line(3, buffer, capacity);
            return;
        }
    }
#endif
    if (line < 3) { lsd_trace_line(line, buffer, capacity); return; }
#if XNU_FAIRLADY_LSD_ACTIVITY
    if (line >= 9 && !ui_fault_ready()) { lsd_activity_line(line - 9, buffer, capacity); return; }
#endif
    line -= 2;
#endif
    if (!line) {
        snprintf(buffer, capacity, "UI BB X=%u E=%u st=%x SB X=%u E=%u st=%x", ui_exits[0].count,
                 ui_exits[0].failures, ui_exits[0].failures ? (unsigned)ui_exits[0].first_failure.status : 0,
                 ui_exits[1].count, ui_exits[1].failures,
                 ui_exits[1].failures ? (unsigned)ui_exits[1].first_failure.status : 0);
    } else if (ui_fault_ready()) {
        if (line < 9) user_fault_line(line - 1, buffer, capacity);
        else snprintf(buffer, capacity, "UI first faults retained; dropped=%u", fault_dropped);
    } else if (native_ui_progress_line) native_ui_progress_line(line - 1, buffer, capacity);
#else
    (void)line; (void)buffer; (void)capacity;
#endif
}

static void scanout_overlay(void)
{
    enum { HUD_SCALE = 2, HUD_CELL = 12, HUD_LINE = 28, HUD_COLUMNS = 80 };
    uint64_t flags = irq_save();
    if (panic_state || busy || !framebuffer || !scanout_owned || !native_legacy_scanout_line ||
        width < 2 * HUD_CELL || height < 4 * LINE + HUD_ROWS * HUD_LINE) { irq_restore(flags); return; }
    unsigned expected = 0;
    if (!__atomic_compare_exchange_n(&scanout_gate, &expected, 2, 0,
                                     __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) { irq_restore(flags); return; }
    busy = 1;
    unsigned columns = (width - HUD_CELL) / HUD_CELL;
    if (columns > HUD_COLUMNS) columns = HUD_COLUMNS;
    unsigned drawn = 0;
    for (unsigned line = 0; line < HUD_ROWS; line++) {
        char message[96] = {0};
        if (!line) native_legacy_scanout_line(message, sizeof(message));
        else if (XNU_FAIRLADY_UI_ROLE_PROBE && line >= 2)
            scanout_service_line(line - 2, message, sizeof(message));
        else if (native_legacy_wire_progress_line)
            native_legacy_wire_progress_line(line - 1, message, sizeof(message));
        if (!hud_dirty && !strcmp(message, hud_lines[line])) continue;
        drawn++;
        unsigned ended = 0;
        for (unsigned character = 0; character < columns; character++) {
            unsigned char value = ended ? ' ' : (unsigned char)message[character];
            if (!value) { ended = 1; value = ' '; }
            if (value < 32 || value > 126) value = '?';
            uint64_t bits = font[value - 32];
            for (unsigned vertical = 0; vertical < HUD_LINE; vertical++) {
                unsigned glyph_row = vertical / HUD_SCALE;
                unsigned scan = glyph_row < 12 ?
                    (unsigned)((glyph_row < 6 ? bits >> 32 : bits & 0xffffffff) >> ((glyph_row % 6) * 5)) : 0;
                volatile uint32_t *destination = (volatile uint32_t *)framebuffer +
                    (4 * LINE + line * HUD_LINE + vertical) * stride + HUD_CELL + character * HUD_CELL;
                for (unsigned horizontal = 0; horizontal < HUD_CELL; horizontal++) {
                    unsigned glyph_column = horizontal / HUD_SCALE;
                    destination[horizontal] = glyph_column < 5 && ((scan >> glyph_column) & 1) ?
                        0xffffffff : 0xff000000;
                }
            }
        }
        copy_line(hud_lines[line], sizeof(hud_lines[line]), message);
    }
    hud_dirty = 0;
    if (drawn) barrier();
    busy = 0;
    __atomic_store_n(&scanout_gate, 0, __ATOMIC_RELEASE);
    irq_restore(flags);
}
#endif

void boot_progress_scanout_complete(void)
{
#if XNU_FAIRLADY_SCANOUT_HUD
    if (panic_state) return;
    hud_dirty = 1;
    __atomic_store_n(&scanout_gate, 0, __ATOMIC_RELEASE);
    scanout_overlay();
#endif
}

void boot_progress_user_breakpoint(void *state, unsigned esr)
{
    user_fault_capture(state, esr, 0);
}
void boot_progress_user_abort(void *state, unsigned esr, uint64_t far) { user_fault_capture(state, esr, far); }
void boot_progress_critical_exit(int pid, char *s, unsigned long n)
{
    (void)n;
    uint64_t flags = irq_save();
    if (!panic_state) {
        critical_exit_pid = pid;
        copy_line(critical_exit, sizeof(critical_exit), s);
    }
    irq_restore(flags);
}
void boot_progress_process_stage(int pid, const char *name, const char *stage)
{
    uint64_t flags = irq_save();
    if (!panic_state && !busy) {
        busy = 1;
        char message[STAGE_BYTES];
        snprintf(message, sizeof(message), "%s[%d]: %s",
                 name && name[0] ? name : "process", pid, stage ? stage : "exec");
        record_stage(message);
        busy = 0;
    }
    irq_restore(flags);
}
void boot_progress_exit(int pid, const char *name, int status, unsigned ns, uint64_t code)
{
    user_fault_exit(pid, name, status);
    uint64_t flags = irq_save();
    if (!panic_state) {
        process_exit.valid = 1;
#if XNU_FAIRLADY_LSD_TRACE
        lsd_trace_exit(pid, name, status, ns, code);
#endif
        process_exit.pid = pid; process_exit.status = status;
        process_exit.name_space = ns; process_exit.code = code;
        copy_line(process_exit.name, sizeof(process_exit.name), name ? name : "<null>");
        for (unsigned index = 0; name && index < UI_EXIT_TARGETS; index++) {
            if (strcmp(name, ui_exit_names[index]) &&
                !(index == 2 && !strcmp(name, "containermanagerd_system"))) continue;
            struct ui_exit_event event = {pid, status, ns, code};
            ui_exits[index].count++;
            ui_exits[index].last = event;
            if (status || ns || code) {
                if (!ui_exits[index].failures) ui_exits[index].first_failure = event;
                ui_exits[index].failures++;
            }
        }
        if (name && strcmp(name, "watchdogd") == 0) {
            watchdog_exit_pid = pid; watchdog_exit_status = status;
        }
    }
    irq_restore(flags);
}
void boot_progress_ux_exception(int pid, const char *name, int exception, int signal,
                                uint64_t code, uint64_t subcode)
{
    if (signal != 5) return;
    uint64_t flags = irq_save();
    if (!panic_state) {
        user_exception.valid = 1;
        user_exception.pid = pid; user_exception.exception = exception; user_exception.signal = signal;
        user_exception.code = code; user_exception.subcode = subcode;
        copy_line(user_exception.name, sizeof(user_exception.name), name ? name : "<null>");
    }
    irq_restore(flags);
}
