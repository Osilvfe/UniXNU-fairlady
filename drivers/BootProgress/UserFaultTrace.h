enum { USER_FAULT_HISTORY = 8, UI_FAULT_TARGETS = 2 };
static struct UserTrapState fault_history[USER_FAULT_HISTORY], ui_faults[UI_FAULT_TARGETS];
static unsigned fault_count, fault_lock, fault_dropped;
static unsigned ui_fault_claims[UI_FAULT_TARGETS] __attribute__((aligned(8)));

#include "OriginalCrashInfo.h"

static void user_fault_copy(struct UserTrapState *destination, const struct UserTrapState *source)
{
    volatile unsigned char *target = (volatile unsigned char *)destination;
    const volatile unsigned char *bytes = (const volatile unsigned char *)source;
    for (size_t offset = 0; offset < sizeof(*destination); offset++) target[offset] = bytes[offset];
}

static void user_fault_clear(struct UserTrapState *record)
{
    volatile unsigned char *bytes = (volatile unsigned char *)record;
    for (size_t offset = 0; offset < sizeof(*record); offset++) bytes[offset] = 0;
}

static void user_fault_reset(void)
{
    fault_count = 0; fault_lock = 0; fault_dropped = 0;
    for (unsigned index = 0; index < UI_FAULT_TARGETS; index++) {
        ui_faults[index].valid = 0; ui_fault_claims[index] = 0;
    }
}

static int user_fault_registers(struct UserTrapState *record, const arm_saved_state_t *saved)
{
    if (!saved || !is_saved_state64(saved)) return 0;
    record->pc = get_saved_state_pc(saved); record->lr = get_saved_state_lr(saved);
    record->sp = get_saved_state_sp(saved); record->fp = get_saved_state_fp(saved);
    const unsigned registers[] = {0, 1, 8, 16};
    for (unsigned index = 0; index < 4; index++) record->registers[index] = get_saved_state_reg(saved, registers[index]);
    task_t task = get_threadtask(current_thread());
    if (task) {
        record->slide = task->task_shared_region_slide;
        record->dyld_info = task_get_all_image_info_addr(task);
    }
    return 1;
}

static void user_fault_capture(void *state, unsigned esr, uint64_t far)
{
    if (panic_state || !state) return;
    struct UserTrapState record __attribute__((uninitialized));
    user_fault_clear(&record);
    if (!user_fault_registers(&record, state)) return;
    record.pid = proc_selfpid(); proc_selfname(record.name, sizeof(record.name));
    record.esr = esr; record.far = far;
    record.target = !strcmp(record.name, "watchdogd");
    record.instruction_error = -1; record.image_error = -1;
    record.valid = 1;
    uint64_t flags = irq_save();
    if (__atomic_exchange_n(&fault_lock, 1, __ATOMIC_ACQUIRE)) {
        __atomic_fetch_add(&fault_dropped, 1, __ATOMIC_RELAXED);
        irq_restore(flags); return;
    }
    if (!panic_state) {
        user_fault_copy(&fault_history[fault_count++ % USER_FAULT_HISTORY], &record);
        if (!user_trap.valid || (record.target && !user_trap.target)) user_fault_copy(&user_trap, &record);
    }
    __atomic_store_n(&fault_lock, 0, __ATOMIC_RELEASE);
    irq_restore(flags);
}

static void user_fault_read(struct UserTrapState *record)
{
    record->instruction_error = copyin((user_addr_t)record->pc, &record->instruction, sizeof(record->instruction));
    uint64_t frame = record->fp;
    while (frame && record->frame_count < 6) {
        if ((frame & 15) || frame < record->sp || frame - record->sp > 0x100000 || frame > UINT64_MAX - 16) {
            record->frame_error = EINVAL; break;
        }
        uint64_t pair[2];
        record->frame_error = copyin((user_addr_t)frame, pair, sizeof(pair));
        if (record->frame_error) break;
        record->frames[record->frame_count++] = pair[1];
        if (!pair[0]) break;
        if (pair[0] <= frame) { record->frame_error = EINVAL; break; }
        frame = pair[0];
    }
    record->image_error = EINVAL;
    if (record->dyld_info && record->dyld_info <= UINT64_MAX - 16) {
        struct { uint32_t version, count; uint64_t array; } info = {0};
        record->image_error = copyin((user_addr_t)record->dyld_info, &info, sizeof(info));
        if (!record->image_error) {
            if (!info.count || info.count >= 4096 || !info.array || info.array > UINT64_MAX - 8) record->image_error = EINVAL;
            else record->image_error = copyin((user_addr_t)info.array, &record->image, sizeof(record->image));
        }
    }
    for (unsigned index = 0; index < 2; index++) {
        size_t copied = 0;
        record->text_error[index] = copyinstr((user_addr_t)record->registers[index ? 2 : 0],
                                             record->text[index], sizeof(record->text[index]), &copied);
        record->text[index][sizeof(record->text[index]) - 1] = 0;
        if (record->text_error[index] && record->text_error[index] != ENAMETOOLONG) record->text[index][0] = 0;
        for (unsigned offset = 0; record->text[index][offset]; offset++) {
            unsigned char value = (unsigned char)record->text[index][offset];
            if (value < 32 || value > 126) record->text[index][offset] = ' ';
        }
    }
}

static void user_fault_exit(int pid, const char *name, int status)
{
    unsigned signal = (unsigned)status & 127;
    if (panic_state || !name || pid != proc_selfpid() || signal < 3 || signal > 12 || signal == 9 ||
        !ml_get_interrupts_enabled()) return;
    unsigned index = !strcmp(name, "backboardd") ? 0 : !strcmp(name, "SpringBoard") ? 1 : UI_FAULT_TARGETS;
    unsigned selected = 0;
    if (index < UI_FAULT_TARGETS) {
        unsigned expected = 0;
        selected = __atomic_compare_exchange_n(&ui_fault_claims[index], &expected, 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED);
    }
    struct UserTrapState record __attribute__((uninitialized));
    user_fault_clear(&record);
    uint64_t flags = irq_save();
    if (__atomic_exchange_n(&fault_lock, 1, __ATOMIC_ACQUIRE)) {
        if (selected) __atomic_store_n(&ui_fault_claims[index], 0, __ATOMIC_RELEASE);
        __atomic_fetch_add(&fault_dropped, 1, __ATOMIC_RELAXED);
        irq_restore(flags); return;
    }
    unsigned legacy = user_trap.valid && user_trap.pid == pid && !user_trap.complete;
    if (selected || legacy) {
        for (unsigned depth = 0; depth < USER_FAULT_HISTORY && depth < fault_count; depth++) {
            const struct UserTrapState *candidate = &fault_history[(fault_count - 1 - depth) % USER_FAULT_HISTORY];
            if (candidate->valid && candidate->pid == pid && !strcmp(candidate->name, name) && signal != 6) {
                user_fault_copy(&record, candidate); break;
            }
        }
    }
    __atomic_store_n(&fault_lock, 0, __ATOMIC_RELEASE);
    irq_restore(flags);
    if (!selected && !legacy) return;
    if (!record.valid) {
        record.valid = user_fault_registers(&record, find_user_regs(current_thread()));
        record.pid = pid; copy_line(record.name, sizeof(record.name), name);
    }
    record.signal = signal;
    if (record.valid) {
        user_fault_read(&record);
        if (selected && index == 0 && signal == 6) user_fault_crashinfo(&record);
    }
    else record.instruction_error = record.frame_error = record.image_error = EINVAL;
    record.complete = 1; record.valid = 0;
    if (panic_state) return;
    if (selected) {
        user_fault_copy(&ui_faults[index], &record);
        __atomic_store_n(&ui_faults[index].valid, 1, __ATOMIC_RELEASE);
    }
    flags = irq_save();
    if (!__atomic_exchange_n(&fault_lock, 1, __ATOMIC_ACQUIRE)) {
        if (!panic_state && user_trap.valid && user_trap.pid == pid && !user_trap.complete) {
            unsigned target = user_trap.target;
            user_fault_copy(&user_trap, &record); user_trap.target = target; user_trap.valid = 1;
        }
        __atomic_store_n(&fault_lock, 0, __ATOMIC_RELEASE);
    }
    irq_restore(flags);
}

static unsigned ui_fault_ready(void)
{
    return __atomic_load_n(&ui_faults[0].valid, __ATOMIC_ACQUIRE) ||
           __atomic_load_n(&ui_faults[1].valid, __ATOMIC_ACQUIRE);
}

static void user_fault_line(unsigned line, char *buffer, size_t capacity)
{
    unsigned index = line < 4 ? 1 : 0;
    const char *label = index ? "SB" : "BB";
    const struct UserTrapState *record = &ui_faults[index];
    unsigned detail = line % 4;
    if (!__atomic_load_n(&record->valid, __ATOMIC_ACQUIRE)) {
        if (!detail) snprintf(buffer, capacity, "%s fault not captured", label);
        else if (capacity) buffer[0] = 0;
        return;
    }
    if (index == 0 && record->throw_count) {
        if (!detail) snprintf(buffer, capacity, "BB throw p=%d b=%llx +=%llx n=%u", record->pid,
                              (unsigned long long)record->image, (unsigned long long)record->slide, record->throw_count);
        else {
            unsigned frame = (detail - 1) * 4;
            snprintf(buffer, capacity, "t%u %llx %llx %llx %llx", frame,
                     (unsigned long long)record->throw_frames[frame], (unsigned long long)record->throw_frames[frame + 1],
                     (unsigned long long)record->throw_frames[frame + 2], (unsigned long long)record->throw_frames[frame + 3]);
        }
        return;
    }
    if (!detail) snprintf(buffer, capacity, "%s p=%d sig=%u pc=%llx lr=%llx", label, record->pid,
                          record->signal, (unsigned long long)record->pc, (unsigned long long)record->lr);
    else if (detail == 1) snprintf(buffer, capacity, "b=%llx +=%llx E%x i%x e%d/%d/%d",
                                  (unsigned long long)record->image, (unsigned long long)record->slide,
                                  record->esr, record->instruction, record->instruction_error,
                                  record->frame_error, record->image_error);
    else if (index == 0 && record->reason[0]) user_fault_reason_line(record, detail, buffer, capacity);
    else if (index == 0 && detail == 3 && record->signal == 6 && record->reason_error)
        snprintf(buffer, capacity, "BB why unavailable e%d", record->reason_error);
    else {
        unsigned frame = (detail - 2) * 3;
        snprintf(buffer, capacity, "bt %llx %llx %llx",
                 (unsigned long long)record->frames[frame], (unsigned long long)record->frames[frame + 1],
                 (unsigned long long)record->frames[frame + 2]);
    }
}
