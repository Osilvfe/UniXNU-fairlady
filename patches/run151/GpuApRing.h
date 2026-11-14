#pragma once
#include "GpuExecSeq.h"
#include "NativeAdrenoRing.h"

template <class Port>
static bool gpuApPrepare(Port &port, FairladyGpuBootMemory &memory, FairladyGpuExecReport &state)
{
    if (port.apReady || port.apPending || port.rawInFlight || !port.gpuAccessReady() ||
        !memory.frozen || !memory.translation.attached || memory.translation.bank != 0 ||
        !memory.ring.host || !memory.memptrs.host ||
        memory.ring.bytes != 8192 || (memory.ring.address & 8191U) ||
        memory.memptrs.bytes != 4096 || (memory.memptrs.address & 4095U) ||
        memory.ring.address >= UINT64_C(0xf0000000) || memory.memptrs.address >= UINT64_C(0xf0000000)) return false;
    const unsigned cursors[] = {0x806U, 0x807U};
    for (unsigned word : cursors) {
        state.address = 0x3d00000 + word * 4;
        state.value = port.read(word);
        if (state.value || port.accessDenied) return false;
    }
    const NativeAdrenoRingIo io = {&port,
        [](void *cookie, uint32_t word, uint32_t value) {
            auto &owner = *static_cast<Port *>(cookie);
            if (!owner.gpuAccessReady() || owner.apPending || owner.rawInFlight) return -1;
            if (word == 0x807 && value) return owner.apDoorbell(value) ? 0 : -1;
            owner.write(word, value);
            return owner.accessDenied ? -1 : 0;
        },
        [](void *cookie, uint32_t word, uint32_t *value) {
            auto &owner = *static_cast<Port *>(cookie);
            if (!value || !owner.gpuAccessReady() || owner.apPending || owner.rawInFlight) return -1;
            *value = owner.read(word);
            return *value == UINT32_MAX || owner.accessDenied ? -1 : 0;
        },
        [](void *cookie) { static_cast<Port *>(cookie)->fence(); return 0; }};
    const NativeAdrenoRingCache cache = {&port,
        [](void *cookie, const volatile uint32_t *words, size_t bytes) {
            auto &owner = *static_cast<Port *>(cookie);
            if (words != owner.gpuMemory.ring.host || bytes != owner.gpuMemory.ring.bytes ||
                owner.apPending || !owner.gpuHealth(false)) return -1;
            owner.fence();
            return 0;
        },
        [](void *cookie, volatile uint32_t *words, size_t bytes) {
            auto &owner = *static_cast<Port *>(cookie);
            if (words != owner.gpuMemory.memptrs.host || bytes != owner.gpuMemory.memptrs.bytes ||
                !owner.gpuHealth(false)) return -1;
            owner.fence();
            return 0;
        }};
    if (port.apRing.useChip(&NativeAdrenoChipA8xx) ||
        port.apRing.attach(&io, &cache, const_cast<uint32_t *>(memory.ring.host), memory.ring.bytes,
            memory.ring.address, const_cast<uint32_t *>(memory.memptrs.host), memory.memptrs.bytes,
            memory.memptrs.address)) return false;
    port.write(0x808, uint32_t(memory.memptrs.address + 8));
    port.write(0x809, uint32_t((memory.memptrs.address + 8) >> 32));
    const uint32_t image[][2] = {
        {0x800, uint32_t(memory.ring.address)}, {0x801, uint32_t(memory.ring.address >> 32)},
        {0x802, 0x20a}, {0x804, uint32_t(memory.memptrs.address)},
        {0x805, uint32_t(memory.memptrs.address >> 32)}, {0x806, 0}, {0x807, 0},
        {0x808, uint32_t(memory.memptrs.address + 8)}, {0x809, uint32_t((memory.memptrs.address + 8) >> 32)}
    };
    for (const auto &setting : image) {
        state.address = 0x3d00000 + setting[0] * 4;
        state.value = port.read(setting[0]);
        if (state.value != setting[1] || port.accessDenied) return false;
    }
    state.address = 0x3d02054; state.value = 1;
    port.write(0x815, 1);
    port.fence();
    state.value = port.read(0x815);
    if (state.value != 1 || port.accessDenied || !port.gpuHealth()) return false;
    port.apReady = true;
    return true;
}

template <class Port>
static bool gpuApCommand(Port &port, const uint32_t *command, unsigned words)
{
    if (!port.apReady || port.apPending || port.rawInFlight || !port.gpuAccessReady() ||
        !gpuOwnedCommand(command, words, 131, port.gpuMemory)) return false;
    port.apFence = 0;
    const int result = port.apRing.submit(command + 1, words - 1, &port.apFence);
    return !result && port.apPending && port.apFence;
}

template <class Port>
static bool gpuApIdle(Port &port)
{
    if (!port.apReady || !port.apPending || !port.apFence || port.rawInFlight) return false;
    const NativeAdrenoRingClock clock = {&port,
        [](void *cookie) {
            auto &owner = *static_cast<Port *>(cookie);
            const uint64_t ticks = owner.ticks(), frequency = owner.frequency();
            return ticks / frequency * 1000000 + ticks % frequency * 1000000 / frequency;
        },
        [](void *cookie) {
            auto &owner = *static_cast<Port *>(cookie);
            if (!owner.gpuHealth(false)) return -1;
            owner.delay();
            return 0;
        }};
    gpuCheckpoint(port.activeExec ? port.activeExec->phase : 26, 6, 0x3d0201c, port.apFence);
    const auto result = port.apRing.wait(port.apFence, &clock, 200000, nullptr);
    if (result != NativeAdrenoRingFenceComplete) return false;
    port.apPending = false;
    gpuCheckpoint(port.activeExec ? port.activeExec->phase : 26, 7, 0x3d0201c, port.apFence);
    return port.gpuHealth();
}
