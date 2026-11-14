enum { CONTAINER_CALL_LIMIT = 4096, CONTAINER_FRAME_LIMIT = 32 };
static struct {
    unsigned valid, publish, samples, matches;
    int pid, daemon_pid, daemon_trap, read_error;
    uint64_t error, caller;
} container_call;

static void container_call_reset(void)
{
    container_call.valid = 0; container_call.publish = 0; container_call.samples = 0;
    container_call.matches = 0; container_call.pid = 0; container_call.daemon_pid = 0;
    container_call.daemon_trap = 0; container_call.read_error = 0;
    container_call.error = 0; container_call.caller = 0;
    container_xpc_reset();
}

static int container_error_caller(uint64_t address, uint64_t slide)
{
    return address >= slide && address - slide >= 0x18dd9ea08ULL &&
           address - slide <= 0x18dd9eb00ULL;
}

static int container_call_capture(uint64_t frame, uint64_t stack, uint64_t caller, uint64_t slide)
{
    if ((frame & 15) || frame < stack || frame - stack > 0x100000 || frame < 0x48 ||
        frame - 0x48 < stack) return 0;
    uint64_t error = 0;
    uint64_t saved[2];
    int result = copyin((user_addr_t)frame, saved, sizeof(saved));
    if (result || (saved[1] != slide + 0x18dd9eba8ULL && saved[1] != slide + 0x18dd9e94cULL)) return 0;
    result = copyin((user_addr_t)(frame - 0x48), &error, sizeof(error));
    __atomic_store_n(&container_call.read_error, result, __ATOMIC_RELAXED);
    if (result || error <= 1 || error > 4096) return 0;
    unsigned char uuid[16];
    result = copyin((user_addr_t)(user_crash_cache_base + slide + 88), uuid, sizeof(uuid));
    if (result) { __atomic_store_n(&container_call.read_error, result, __ATOMIC_RELAXED); return 0; }
    for (unsigned index = 0; index < sizeof(uuid); index++) {
        if (uuid[index] != user_crash_cache_uuid[index]) {
            __atomic_store_n(&container_call.read_error, EINVAL, __ATOMIC_RELAXED); return 0;
        }
    }
    if (__atomic_exchange_n(&container_call.publish, 1, __ATOMIC_ACQUIRE)) return 0;
    if (!__atomic_load_n(&container_call.valid, __ATOMIC_RELAXED)) {
        container_call.error = error; container_call.caller = caller;
        __atomic_store_n(&container_call.valid, 1, __ATOMIC_RELEASE);
    }
    __atomic_store_n(&container_call.publish, 0, __ATOMIC_RELEASE);
    return 1;
}

void boot_progress_container_call(void *state)
{
    if (panic_state || !state || !ml_get_interrupts_enabled() || !is_saved_state64(state)) return;
    char name[32];
    proc_selfname(name, sizeof(name));
    if (!strcmp(name, "containermanagerd") || !strcmp(name, "containermanagerd_system")) {
        __atomic_store_n(&container_call.daemon_pid, proc_selfpid(), __ATOMIC_RELAXED);
        __atomic_store_n(&container_call.daemon_trap, (int)get_saved_state_reg(state, 16), __ATOMIC_RELAXED);
        return;
    }
    if (strcmp(name, "backboardd") ||
        (__atomic_load_n(&container_call.valid, __ATOMIC_ACQUIRE) &&
         __atomic_load_n(&container_xpc.complete, __ATOMIC_ACQUIRE)) ||
        __atomic_load_n(&container_call.samples, __ATOMIC_RELAXED) >= CONTAINER_CALL_LIMIT) return;
    int pid = proc_selfpid(), expected = 0;
    __atomic_compare_exchange_n(&container_call.pid, &expected, pid, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED);
    if (__atomic_load_n(&container_call.pid, __ATOMIC_RELAXED) != pid) return;
    if (__atomic_fetch_add(&container_call.samples, 1, __ATOMIC_RELAXED) >= CONTAINER_CALL_LIMIT) return;
    task_t task = get_threadtask(current_thread());
    uint64_t slide = task ? task->task_shared_region_slide : UINT64_MAX;
    if (slide > 0x100000000ULL) return;
    uint64_t stack = get_saved_state_sp(state), frame = get_saved_state_fp(state);
    uint64_t caller = get_saved_state_lr(state);
    container_xpc_capture(frame, stack, caller, slide);
    if (!__atomic_load_n(&container_call.valid, __ATOMIC_ACQUIRE) && container_error_caller(caller, slide)) {
        __atomic_fetch_add(&container_call.matches, 1, __ATOMIC_RELAXED);
        if (container_call_capture(frame, stack, caller, slide)) return;
    }
    for (unsigned depth = 0; frame && depth < CONTAINER_FRAME_LIMIT; depth++) {
        if ((frame & 15) || frame < stack || frame - stack > 0x100000 || frame > UINT64_MAX - 16) return;
        uint64_t pair[2];
        int error = copyin((user_addr_t)frame, pair, sizeof(pair));
        if (error) { __atomic_store_n(&container_call.read_error, error, __ATOMIC_RELAXED); return; }
        container_xpc_capture(frame, stack, pair[1], slide);
        if (pair[0] <= frame) return;
        if (!__atomic_load_n(&container_call.valid, __ATOMIC_ACQUIRE) && container_error_caller(pair[1], slide)) {
            __atomic_fetch_add(&container_call.matches, 1, __ATOMIC_RELAXED);
            if (container_call_capture(pair[0], stack, pair[1], slide)) return;
        }
        frame = pair[0];
    }
}

static void container_call_line(char *buffer, size_t capacity)
{
    if (__atomic_load_n(&container_call.valid, __ATOMIC_ACQUIRE))
        snprintf(buffer, capacity, "MCM p=%d error=%llu at=%llx CM p=%d", container_call.pid,
                 (unsigned long long)container_call.error, (unsigned long long)container_call.caller,
                 __atomic_load_n(&container_call.daemon_pid, __ATOMIC_RELAXED));
    else snprintf(buffer, capacity, "MCM n=%u m=%u r=%d CM p=%d t=%d X=%u/%u",
                  __atomic_load_n(&container_call.samples, __ATOMIC_RELAXED),
                  __atomic_load_n(&container_call.matches, __ATOMIC_RELAXED),
                  __atomic_load_n(&container_call.read_error, __ATOMIC_RELAXED),
                  __atomic_load_n(&container_call.daemon_pid, __ATOMIC_RELAXED),
                  __atomic_load_n(&container_call.daemon_trap, __ATOMIC_RELAXED), ui_exits[2].count, ui_exits[2].failures);
}
