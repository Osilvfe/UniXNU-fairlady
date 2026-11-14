#pragma once
#include <stdint.h>
#include <stdio.h>

struct FairladyTurnipBootTrace {
    uint64_t lastCall, firstCallError;
    uint32_t calls, cpuPhase, cpuStatus, cpuAddress, failureReady;
    uint64_t cpuBytes, cpuWanted;
    uint32_t failurePhase, failureStatus, failureAddress;
    uint64_t failureBytes, failureWanted;
};

static inline void fairladyTurnipCall(FairladyTurnipBootTrace &trace, uint32_t method, uint32_t status)
{
    const uint64_t record = (uint64_t(method) << 32) | status;
    __atomic_store_n(&trace.lastCall, record, __ATOMIC_RELEASE);
    __atomic_fetch_add(&trace.calls, 1U, __ATOMIC_RELAXED);
    if (status) {
        uint64_t empty = 0;
        __atomic_compare_exchange_n(&trace.firstCallError, &empty, record, false, __ATOMIC_RELEASE, __ATOMIC_RELAXED);
    }
}

static inline void fairladyTurnipCpu(FairladyTurnipBootTrace &trace, uint32_t phase, uint32_t status,
    bool address, uint64_t bytes, uint64_t wanted)
{
    __atomic_store_n(&trace.cpuStatus, status, __ATOMIC_RELAXED);
    __atomic_store_n(&trace.cpuAddress, uint32_t(address), __ATOMIC_RELAXED);
    __atomic_store_n(&trace.cpuBytes, bytes, __ATOMIC_RELAXED);
    __atomic_store_n(&trace.cpuWanted, wanted, __ATOMIC_RELAXED);
    __atomic_store_n(&trace.cpuPhase, phase, __ATOMIC_RELEASE);
    if (status || (phase == 2 && (!address || bytes < wanted))) {
        uint32_t empty = 0;
        if (__atomic_compare_exchange_n(&trace.failureReady, &empty, 1U, false, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) {
            trace.failurePhase = phase;
            trace.failureStatus = status;
            trace.failureAddress = address;
            trace.failureBytes = bytes;
            trace.failureWanted = wanted;
            __atomic_store_n(&trace.failureReady, 2U, __ATOMIC_RELEASE);
        }
    }
}

static inline uint32_t fairladyTurnipError(const FairladyTurnipBootTrace &trace, char *output, uint32_t capacity)
{
    if (!output || capacity < 2) return 0;
    uint64_t call = __atomic_load_n(&trace.firstCallError, __ATOMIC_ACQUIRE);
    if (!call) call = __atomic_load_n(&trace.lastCall, __ATOMIC_ACQUIRE);
    const bool failed = __atomic_load_n(&trace.failureReady, __ATOMIC_ACQUIRE) == 2;
    const uint32_t phase = failed ? trace.failurePhase : __atomic_load_n(&trace.cpuPhase, __ATOMIC_ACQUIRE);
    const uint32_t status = failed ? trace.failureStatus : __atomic_load_n(&trace.cpuStatus, __ATOMIC_RELAXED);
    const uint32_t address = failed ? trace.failureAddress : __atomic_load_n(&trace.cpuAddress, __ATOMIC_RELAXED);
    const uint64_t bytes = failed ? trace.failureBytes : __atomic_load_n(&trace.cpuBytes, __ATOMIC_RELAXED);
    const uint64_t wanted = failed ? trace.failureWanted : __atomic_load_n(&trace.cpuWanted, __ATOMIC_RELAXED);
    const int written = snprintf(output, capacity, "TU cpu=%u kr=%x rpc=%u/%x c=%u n=%llu/%llu a=%u",
        phase, status, uint32_t(call >> 32), uint32_t(call), __atomic_load_n(&trace.calls, __ATOMIC_RELAXED),
        (unsigned long long)bytes, (unsigned long long)wanted, address);
    return written > 0 ? uint32_t(written) < capacity ? uint32_t(written) : capacity - 1 : 0;
}
