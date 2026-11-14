enum { LSD_LIVE_LIMIT = 64, LSD_HARD_LIMIT = 16, LSD_ACTIVE_FRAMES = 16 };
#ifndef XNU_FAIRLADY_LSD_LONGRUN
#define XNU_FAIRLADY_LSD_LONGRUN 0
#endif
static unsigned lsd_live_captures, lsd_hard_captures, lsd_live_pass, lsd_live_started;
static unsigned lsd_recent_pass, lsd_recent_valid;
static char lsd_recent_path[256], lsd_first_hard[256];
static struct {
    unsigned count, failures;
    int pid, status;
    unsigned name_space;
    uint64_t code;
} lsd_install_exit;
struct LsdActiveTrace {
    unsigned valid, generation, pass, count, frame_error, code, capturing;
    int pid, error;
    uint64_t pc, slide, frames[LSD_ACTIVE_FRAMES];
    char path[256];
};
static struct LsdActiveTrace lsd_active;

static unsigned lsd_hard_error(int error)
{
    return error == EPERM || error == EIO || error == EACCES || error == ENOSPC ||
           error == EROFS || error == EDQUOT;
}

static void lsd_activity_reset(void)
{
    lsd_live_captures = lsd_hard_captures = lsd_live_pass = lsd_live_started = 0;
    lsd_recent_path[0] = lsd_first_hard[0] = 0;
    lsd_recent_pass = lsd_recent_valid = 0;
    lsd_active.valid = lsd_active.generation = lsd_active.capturing = 0;
    lsd_install_exit.count = lsd_install_exit.failures = 0;
}

static unsigned lsd_activity_claim(int error)
{
    unsigned pass = &native_ui_passes ? native_ui_passes : 0;
    if (lsd_hard_error(error) && lsd_hard_captures < LSD_HARD_LIMIT) {
        lsd_hard_captures++; return 2;
    }
    unsigned interval = XNU_FAIRLADY_LSD_LONGRUN && lsd_live_captures >= LSD_LIVE_LIMIT ? 4 : 1;
    if ((!lsd_live_started || pass - lsd_live_pass >= interval) &&
        (XNU_FAIRLADY_LSD_LONGRUN || lsd_live_captures < LSD_LIVE_LIMIT)) {
        lsd_live_started = 1; lsd_live_pass = pass;
        if (lsd_live_captures != UINT32_MAX) lsd_live_captures++;
        return 1;
    }
    return 0;
}

static void lsd_activity_capture(unsigned code, int error, const char *message, unsigned hard)
{
    unsigned pass = &native_ui_passes ? native_ui_passes : 0;
    uint64_t flags = irq_save();
    if (lsd_active.capturing || (lsd_active.valid && pass - lsd_active.pass < 4 && !hard)) {
        irq_restore(flags); return;
    }
    lsd_active.capturing = 1;
    irq_restore(flags);
    struct LsdActiveTrace record __attribute__((uninitialized));
    volatile unsigned char *bytes = (volatile unsigned char *)&record;
    for (size_t offset = 0; offset < sizeof(record); offset++) bytes[offset] = 0;
    record.pid = proc_selfpid(); record.code = code; record.error = error; record.pass = pass;
    copy_line(record.path, sizeof(record.path), message);
    arm_saved_state_t *state = find_user_regs(current_thread());
    if (!state || !is_saved_state64(state)) record.frame_error = 1;
    else {
        record.pc = get_saved_state_pc(state);
        task_t task = get_threadtask(current_thread());
        if (task) record.slide = task->task_shared_region_slide;
        uint64_t stack = get_saved_state_sp(state), frame = get_saved_state_fp(state);
        for (unsigned depth = 0; frame && depth < LSD_ACTIVE_FRAMES; depth++) {
            if ((frame & 15) || frame < stack || frame - stack > 0x100000 || frame > UINT64_MAX - 16) {
                record.frame_error = 1; break;
            }
            uint64_t pair[2];
            if (copyin((user_addr_t)frame, pair, sizeof(pair))) { record.frame_error = 2; break; }
            if (pair[1] < 0x100000000ULL || pair[1] >= 0x8000000000ULL) {
                record.frame_error = 3; break;
            }
            record.frames[record.count++] = pair[1];
            if (!pair[0]) break;
            if (pair[0] <= frame) { record.frame_error = 4; break; }
            frame = pair[0];
        }
    }
    flags = irq_save();
    if (!panic_state) {
        record.valid = 1; record.generation = lsd_active.generation + 1;
        volatile unsigned char *destination = (volatile unsigned char *)&lsd_active;
        const volatile unsigned char *source = (const volatile unsigned char *)&record;
        for (size_t offset = 0; offset < sizeof(record); offset++) destination[offset] = source[offset];
    }
    lsd_active.capturing = 0;
    irq_restore(flags);
}

static void lsd_activity_installer_exit(int pid, int status, unsigned ns, uint64_t code)
{
    lsd_install_exit.count++;
    if (status || ns || code) lsd_install_exit.failures++;
    if (lsd_install_exit.failures > 1 || (!status && !ns && !code && lsd_install_exit.failures)) return;
    lsd_install_exit.pid = pid; lsd_install_exit.status = status;
    lsd_install_exit.name_space = ns; lsd_install_exit.code = code;
}

static void lsd_activity_line(unsigned line, char *buffer, size_t capacity)
{
    if (!line) {
        if (!lsd_active.valid) snprintf(buffer, capacity, "ACT caller not captured busy=%u", lsd_active.capturing);
#if XNU_FAIRLADY_LSD_LONGRUN
        else snprintf(buffer, capacity, "ACT #%u p=%d sc=%u e=%d n=%u/%u +=%llx at=%u age=%u",
                      lsd_active.generation, lsd_active.pid, lsd_active.code, lsd_active.error,
                      lsd_active.count, lsd_active.frame_error, (unsigned long long)lsd_active.slide,
                      lsd_active.pass, (&native_ui_passes ? native_ui_passes : 0) - lsd_active.pass);
#else
        else snprintf(buffer, capacity, "ACT #%u p=%d sc=%u e=%d n=%u/%u pc=%llx +=%llx at=%u",
                      lsd_active.generation, lsd_active.pid, lsd_active.code, lsd_active.error,
                      lsd_active.count, lsd_active.frame_error, (unsigned long long)lsd_active.pc,
                      (unsigned long long)lsd_active.slide, lsd_active.pass);
#endif
    } else if (line == 1) {
        unsigned pass = &native_ui_passes ? native_ui_passes : 0;
        unsigned start = lsd_active.valid ? ((pass - lsd_active.pass) % 4) * 4 : 0;
        snprintf(buffer, capacity, "ACT #%u b%u %llx %llx %llx %llx", lsd_active.generation, start,
                 (unsigned long long)lsd_active.frames[start], (unsigned long long)lsd_active.frames[start + 1],
                 (unsigned long long)lsd_active.frames[start + 2], (unsigned long long)lsd_active.frames[start + 3]);
    } else if (lsd_install_exit.count) {
        snprintf(buffer, capacity, "IN EXIT p=%d X=%u E=%u st=%x ns=%u c=%llx", lsd_install_exit.pid,
                 lsd_install_exit.count, lsd_install_exit.failures, (unsigned)lsd_install_exit.status,
                 lsd_install_exit.name_space, (unsigned long long)lsd_install_exit.code);
    } else {
        size_t length = 0;
        while (lsd_active.path[length]) length++;
        snprintf(buffer, capacity, "ACTPATH #%u %s%s", lsd_active.generation, length > 58 ? "..." : "",
                 length > 58 ? lsd_active.path + length - 58 : lsd_active.path);
    }
}
