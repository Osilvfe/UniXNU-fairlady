#pragma once
#include <stdint.h>

struct DisplaySwapTrace {
    uint32_t entered, locked, dispatched, endpoints, validated, accepted;
    int32_t method_status, endpoint_status;
};

static inline void display_swap_enter(struct DisplaySwapTrace *trace)
{
    __atomic_add_fetch(&trace->entered, 1, __ATOMIC_RELAXED);
}

static inline void display_swap_step(struct DisplaySwapTrace *trace, uint32_t phase, int32_t status)
{
    if (phase == 2) __atomic_add_fetch(&trace->locked, 1, __ATOMIC_RELAXED);
    if (phase == 3) {
        __atomic_store_n(&trace->method_status, status, __ATOMIC_RELAXED);
        __atomic_add_fetch(&trace->dispatched, 1, __ATOMIC_RELAXED);
    }
}

static inline void display_swap_endpoint(struct DisplaySwapTrace *trace, int32_t status)
{
    __atomic_store_n(&trace->endpoint_status, status, __ATOMIC_RELAXED);
    __atomic_add_fetch(&trace->endpoints, 1, __ATOMIC_RELAXED);
}

static inline void display_swap_validation(struct DisplaySwapTrace *trace, int accepted)
{
    if (accepted) __atomic_add_fetch(&trace->accepted, 1, __ATOMIC_RELAXED);
    __atomic_add_fetch(&trace->validated, 1, __ATOMIC_RELAXED);
}

static inline struct DisplaySwapTrace display_swap_snapshot(const struct DisplaySwapTrace *trace)
{
    struct DisplaySwapTrace result = {
        __atomic_load_n(&trace->entered, __ATOMIC_RELAXED),
        __atomic_load_n(&trace->locked, __ATOMIC_RELAXED),
        __atomic_load_n(&trace->dispatched, __ATOMIC_RELAXED),
        __atomic_load_n(&trace->endpoints, __ATOMIC_RELAXED),
        __atomic_load_n(&trace->validated, __ATOMIC_RELAXED),
        __atomic_load_n(&trace->accepted, __ATOMIC_RELAXED),
        __atomic_load_n(&trace->method_status, __ATOMIC_RELAXED),
        __atomic_load_n(&trace->endpoint_status, __ATOMIC_RELAXED)
    };
    return result;
}
