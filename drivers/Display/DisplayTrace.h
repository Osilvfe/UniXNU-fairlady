#pragma once
#include <stdint.h>

enum { DISPLAY_TRACE_SLOTS = 16 };

struct DisplayTraceEntry {
    uint32_t phase, serial, kind, selector;
    int32_t pid, status;
};

struct DisplayTrace {
    struct DisplayTraceEntry entries[DISPLAY_TRACE_SLOTS];
    uint32_t serial, methods, method_returns, notifications, notification_returns, dropped;
};

static inline uint32_t display_trace_begin(struct DisplayTrace *trace, uint32_t kind,
                                         uint32_t selector, int32_t pid)
{
    if (kind) __atomic_add_fetch(&trace->notifications, 1, __ATOMIC_RELAXED);
    else __atomic_add_fetch(&trace->methods, 1, __ATOMIC_RELAXED);
    uint32_t serial = __atomic_add_fetch(&trace->serial, 1, __ATOMIC_RELAXED);
    for (uint32_t attempt = 0; attempt < DISPLAY_TRACE_SLOTS; attempt++) {
        uint32_t index = (serial + attempt) % DISPLAY_TRACE_SLOTS;
        struct DisplayTraceEntry *entry = &trace->entries[index];
        uint32_t phase = __atomic_load_n(&entry->phase, __ATOMIC_ACQUIRE);
        if (phase != 0 && phase != 4) continue;
        if (!__atomic_compare_exchange_n(&entry->phase, &phase, 5, 0,
                                         __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) continue;
        __atomic_store_n(&entry->serial, serial, __ATOMIC_RELAXED);
        __atomic_store_n(&entry->kind, kind, __ATOMIC_RELAXED);
        __atomic_store_n(&entry->selector, selector, __ATOMIC_RELAXED);
        __atomic_store_n(&entry->pid, pid, __ATOMIC_RELAXED);
        __atomic_store_n(&entry->status, -1, __ATOMIC_RELAXED);
        __atomic_store_n(&entry->phase, 1, __ATOMIC_RELEASE);
        return index + 1;
    }
    __atomic_add_fetch(&trace->dropped, 1, __ATOMIC_RELAXED);
    return 0;
}

static inline void display_trace_step(struct DisplayTrace *trace, uint32_t token,
                                     uint32_t phase, int32_t status)
{
    if (!token || token > DISPLAY_TRACE_SLOTS || phase < 2 || phase > 4) return;
    struct DisplayTraceEntry *entry = &trace->entries[token - 1];
    if (phase == 4) {
        if (__atomic_load_n(&entry->kind, __ATOMIC_RELAXED))
            __atomic_add_fetch(&trace->notification_returns, 1, __ATOMIC_RELAXED);
        else __atomic_add_fetch(&trace->method_returns, 1, __ATOMIC_RELAXED);
    }
    __atomic_store_n(&entry->status, status, __ATOMIC_RELAXED);
    __atomic_store_n(&entry->phase, phase, __ATOMIC_RELEASE);
}

static inline struct DisplayTraceEntry display_trace_snapshot(const struct DisplayTrace *trace)
{
    struct DisplayTraceEntry selected = {0, 0, 0, 0, 0, -1};
    for (uint32_t index = 0; index < DISPLAY_TRACE_SLOTS; index++) {
        const struct DisplayTraceEntry *entry = &trace->entries[index];
        uint32_t phase = __atomic_load_n(&entry->phase, __ATOMIC_ACQUIRE);
        if (!phase || phase > 4) continue;
        struct DisplayTraceEntry candidate = {
            phase, __atomic_load_n(&entry->serial, __ATOMIC_RELAXED),
            __atomic_load_n(&entry->kind, __ATOMIC_RELAXED),
            __atomic_load_n(&entry->selector, __ATOMIC_RELAXED),
            __atomic_load_n(&entry->pid, __ATOMIC_RELAXED),
            __atomic_load_n(&entry->status, __ATOMIC_RELAXED)
        };
        if (__atomic_load_n(&entry->phase, __ATOMIC_ACQUIRE) != phase ||
            __atomic_load_n(&entry->serial, __ATOMIC_RELAXED) != candidate.serial) continue;
        if (!selected.phase || (phase < 4 && selected.phase == 4) ||
            (phase < 4 && selected.phase < 4 && candidate.serial < selected.serial) ||
            (phase == 4 && selected.phase == 4 && candidate.serial > selected.serial)) selected = candidate;
    }
    return selected;
}
