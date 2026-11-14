static struct {
    uint64_t writes, bytes, syncs, failures;
    unsigned retained, valid, code, command, pass;
    int pid, descriptor, error, hard;
} lsd_io;

static void lsd_io_observe(unsigned code, const uint64_t *arguments, uint64_t result, int error)
{
    unsigned write_call = 0, sync_call = 0;
    switch (code) {
    case 4: case 121: case 154: case 397: case 412: case 415: write_call = 1; break;
    case 95: sync_call = 1; break;
    case 92:
        if (arguments[1] != 42 && arguments[1] != 51 && arguments[1] != 85) return;
        sync_call = 1; break;
    case 6: case 201: case 399: break;
    default: return;
    }
    uint64_t flags = irq_save();
    int captured_pid = 0;
    unsigned captured_pass = 0;
    lsd_io.writes += write_call;
    lsd_io.syncs += sync_call;
    if (write_call && !error) lsd_io.bytes += result;
    if (error) lsd_io.failures++;
    unsigned capture = error && (!lsd_io.valid || (lsd_hard_error(error) && !lsd_io.hard));
    if (capture) {
        lsd_io.valid = 1; lsd_io.code = code;
        captured_pid = proc_selfpid();
        captured_pass = &native_ui_passes ? native_ui_passes : 0;
        lsd_io.pid = captured_pid; lsd_io.descriptor = (int)arguments[0];
        lsd_io.command = code == 92 ? (unsigned)arguments[1] : 0;
        lsd_io.error = error; lsd_io.hard = lsd_hard_error(error);
        lsd_io.pass = captured_pass;
        lsd_io.retained++;
    }
    irq_restore(flags);
    if (capture) {
        char message[128];
        snprintf(message, sizeof(message), "IO sc=%u fd=%d cmd=%u e=%d p=%d at=%u", code,
                 (int)arguments[0], code == 92 ? (unsigned)arguments[1] : 0, error,
                 captured_pid, captured_pass);
        lsd_activity_capture(code, error, message, 1);
    }
}

static void lsd_io_progress_line(char *buffer, size_t capacity)
{
    if (lsd_io.valid) {
        snprintf(buffer, capacity, "IOERR sc=%u fd=%d cmd=%u e=%d p=%d at=%u fail=%llu",
                 lsd_io.code, lsd_io.descriptor, lsd_io.command, lsd_io.error,
                 lsd_io.pid, lsd_io.pass, (unsigned long long)lsd_io.failures);
    } else if (lsd_first_hard[0]) {
        snprintf(buffer, capacity, "HARD %.74s", lsd_first_hard);
    } else {
        snprintf(buffer, capacity, "IO w=%llu bytes=%llx sync=%llu fail=%llu",
                 (unsigned long long)lsd_io.writes, (unsigned long long)lsd_io.bytes,
                 (unsigned long long)lsd_io.syncs, (unsigned long long)lsd_io.failures);
    }
}
