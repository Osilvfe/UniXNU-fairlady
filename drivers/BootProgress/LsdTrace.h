#ifndef XNU_FAIRLADY_LSD_TRACE
#define XNU_FAIRLADY_LSD_TRACE 0
#endif

#if XNU_FAIRLADY_LSD_TRACE
extern volatile unsigned native_ui_passes __attribute__((weak));
extern volatile unsigned native_ui_worker __attribute__((weak));
extern volatile unsigned native_ui_target __attribute__((weak));
enum { LSD_TRACE_LIMIT = 512, LSD_PATH_BYTES = 192 };
static struct {
    unsigned events, captured, dropped, reads_failed, exits, failures;
    int exit_pid, status;
    unsigned name_space;
    uint64_t code;
    char database[256], db_error[256], first_error[256];
} lsd_trace;
#if XNU_FAIRLADY_LSD_ACTIVITY
#include "LsdActivityTrace.h"
#if XNU_FAIRLADY_LSD_LONGRUN
#include "LsdIoTrace.h"
#endif
#endif

static void lsd_trace_reset(void)
{
    lsd_trace.events = lsd_trace.captured = lsd_trace.dropped = lsd_trace.reads_failed = 0;
    lsd_trace.exits = lsd_trace.failures = 0;
    lsd_trace.database[0] = lsd_trace.db_error[0] = lsd_trace.first_error[0] = 0;
#if XNU_FAIRLADY_LSD_ACTIVITY
    lsd_activity_reset();
#if XNU_FAIRLADY_LSD_LONGRUN
    memset(&lsd_io, 0, sizeof(lsd_io));
#endif
#endif
}

void boot_progress_lsd_syscall(unsigned code, const uint64_t *arguments, uint64_t result, int error)
{
    if (panic_state || !arguments || error < 0 || !ml_get_interrupts_enabled()) return;
    char name[32];
    proc_selfname(name, sizeof(name));
    if (strcmp(name, "lsd")) return;
#if XNU_FAIRLADY_LSD_ACTIVITY && XNU_FAIRLADY_LSD_LONGRUN
    lsd_io_observe(code, arguments, result, error);
#endif
    unsigned path_index;
    switch (code) {
    case 5: case 10: case 33: case 128: case 136: case 188: case 190:
    case 216: case 292: case 338: case 340: case 341: case 342: case 398: case 484:
        path_index = 0; break;
    case 218: case 463: case 464: case 465: case 469: case 470: case 472: case 475: case 488:
        path_index = 1; break;
    default: return;
    }
    uint64_t flags = irq_save();
    lsd_trace.events++;
    unsigned extra = 0;
    if (lsd_trace.captured == LSD_TRACE_LIMIT) {
#if XNU_FAIRLADY_LSD_ACTIVITY
        extra = lsd_activity_claim(error);
#endif
        if (!extra) { lsd_trace.dropped++; irq_restore(flags); return; }
    } else {
        lsd_trace.captured++;
#if XNU_FAIRLADY_LSD_ACTIVITY
        if (lsd_hard_error(error) && lsd_hard_captures < LSD_HARD_LIMIT) {
            lsd_hard_captures++; extra = 2;
        }
#endif
    }
    irq_restore(flags);
    char path[LSD_PATH_BYTES] = {0}, message[256];
    size_t copied = 0;
    int read_error = copyinstr((user_addr_t)arguments[path_index], path, sizeof(path), &copied);
    path[sizeof(path) - 1] = 0;
    for (unsigned offset = 0; path[offset]; offset++)
        if ((unsigned char)path[offset] < 32 || (unsigned char)path[offset] > 126) path[offset] = '?';
    unsigned database = (!read_error || read_error == ENAMETOOLONG) &&
        (strnstr(path, "LaunchServices", sizeof(path)) || strnstr(path, ".csstore", sizeof(path)) ||
         strnstr(path, "com.apple.lsd", sizeof(path)) || strnstr(path, "sqlite", sizeof(path)));
    snprintf(message, sizeof(message), "sc=%u e=%d r=%llx cp=%d %s", code, error,
             (unsigned long long)result, read_error, path);
    flags = irq_save();
    if (!panic_state) {
#if XNU_FAIRLADY_LSD_ACTIVITY
        copy_line(lsd_recent_path, sizeof(lsd_recent_path), message);
        lsd_recent_pass = &native_ui_passes ? native_ui_passes : 0;
        lsd_recent_valid = 1;
        if (lsd_hard_error(error) && !lsd_first_hard[0])
            copy_line(lsd_first_hard, sizeof(lsd_first_hard), message);
#endif
        lsd_trace.reads_failed += read_error != 0;
        if (database) copy_line(lsd_trace.database, sizeof(lsd_trace.database), message);
        if (database && error && !lsd_trace.db_error[0])
            copy_line(lsd_trace.db_error, sizeof(lsd_trace.db_error), message);
        if (error && !lsd_trace.first_error[0])
            copy_line(lsd_trace.first_error, sizeof(lsd_trace.first_error), message);
    }
    irq_restore(flags);
#if XNU_FAIRLADY_LSD_ACTIVITY
    if (extra) lsd_activity_capture(code, error, message, extra == 2);
#endif
}

static void lsd_trace_exit(int pid, const char *name, int status, unsigned ns, uint64_t code)
{
#if XNU_FAIRLADY_LSD_ACTIVITY
    if (name && !strcmp(name, "installd")) { lsd_activity_installer_exit(pid, status, ns, code); return; }
#endif
    if (!name || strcmp(name, "lsd")) return;
    lsd_trace.exits++;
    if (status || ns || code) lsd_trace.failures++;
    if (lsd_trace.failures > 1 || (!status && !ns && !code && lsd_trace.failures)) return;
    lsd_trace.exit_pid = pid; lsd_trace.status = status; lsd_trace.name_space = ns; lsd_trace.code = code;
}

static void lsd_trace_line(unsigned line, char *buffer, size_t capacity)
{
    if (!line) {
        if (lsd_trace.exits)
            snprintf(buffer, capacity, "LS EXIT p=%d X=%u E=%u st=%x ns=%u c=%llx", lsd_trace.exit_pid,
                     lsd_trace.exits, lsd_trace.failures, (unsigned)lsd_trace.status, lsd_trace.name_space,
                     (unsigned long long)lsd_trace.code);
#if XNU_FAIRLADY_LSD_ACTIVITY
#if XNU_FAIRLADY_LSD_LONGRUN
        else {
            char age[16];
            if (lsd_recent_valid) snprintf(age, sizeof(age), "%u",
                (&native_ui_passes ? native_ui_passes : 0) - lsd_recent_pass);
            else copy_line(age, sizeof(age), "NA");
            snprintf(buffer, capacity, "LS sc=%u live=%u hard=%u pass=%u FSage=%s", lsd_trace.events,
                     lsd_live_captures, lsd_hard_captures,
                     &native_ui_passes ? native_ui_passes : 0, age);
        }
#else
        else snprintf(buffer, capacity, "LS sc=%u cap=%u drop=%u live=%u hard=%u pass=%u pg=%u w=%u:%u", lsd_trace.events,
                      lsd_trace.captured, lsd_trace.dropped, lsd_live_captures, lsd_hard_captures,
                      &native_ui_passes ? native_ui_passes : 0, &native_ui_passes ? native_ui_passes % 4 : 0,
                      &native_ui_worker ? native_ui_worker : 0, &native_ui_target ? native_ui_target : 0);
#endif
#else
        else snprintf(buffer, capacity, "LS sc=%u cap=%u drop=%u cp=%u pass=%u pg=%u w=%u:%u", lsd_trace.events,
                      lsd_trace.captured, lsd_trace.dropped, lsd_trace.reads_failed,
                      &native_ui_passes ? native_ui_passes : 0, &native_ui_passes ? native_ui_passes % 4 : 0,
                      &native_ui_worker ? native_ui_worker : 0, &native_ui_target ? native_ui_target : 0);
#endif
        return;
    }
    const char *message = line == 1 ? lsd_trace.database :
                          lsd_trace.db_error[0] ? lsd_trace.db_error : lsd_trace.first_error;
    const char *label = line == 1 ? "DB" : lsd_trace.db_error[0] ? "DBERR" : "FSERR";
#if XNU_FAIRLADY_LSD_ACTIVITY
    if (line == 1 && lsd_recent_path[0]) { message = lsd_recent_path; label = "FS"; }
    if (line == 2 && lsd_first_hard[0]) { message = lsd_first_hard; label = "HARD"; }
#endif
    if (!message[0]) {
        snprintf(buffer, capacity, "%s not captured", line == 1 ? "LS database path" : "LS filesystem error");
        return;
    }
    size_t length = 0;
    while (message[length]) length++;
    snprintf(buffer, capacity, "%s %.25s%s%s", label,
             message, length > 75 ? " ..." : "", length > 75 ? message + length - 44 : message + (length > 25 ? 25 : length));
}
#endif
