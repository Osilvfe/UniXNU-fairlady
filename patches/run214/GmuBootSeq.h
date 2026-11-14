#pragma once
#include <stdint.h>
#include "GmuHfiTables.h"
#include "GmuHfiAck.h"
#include "GmuHfiFault.h"
#include "GmuContext.h"
#include "GmuServices.h"
#include "GpuSecureRequest.h"

struct FairladyGmuBootInput {
    uint32_t hfiAddress, logAddress, vrbAddress, hfiVersion;
    bool clockReady, memoryReady, uncached;
    bool startEnabled = false;
    bool aqeEnabled = false;
    bool aqeConfigure = false;
    bool hostRing = false;
};

struct FairladyGmuBootReport {
    FairladyGmuContext context;
    FairladyGmuServiceReport services;
    FairladyGmuHfiFault fault;
    uint32_t aqeEnabled, aqeConfigured;
    uint32_t hostRing;
    uint32_t phase, fwResult, hfiStatus, ack, replyData, replyStatus, reset;
    uint32_t address, value, released, debugMessages, sequence;
    uint32_t captured, bootMark, aoStatus, smmuFsr, globalFsr, smmuSyndrome;
    uint64_t smmuFar;
    int result;
    uint32_t sequenceRolling, sequenceWraps;
    uint64_t sequenceTotal;
};

static inline uint32_t gmuBootNextSequence(const FairladyGmuBootReport &state)
{
    return (state.sequence + 1U) & 0xfffU;
}

static inline bool gmuBootAdvanceSequence(FairladyGmuBootReport &state, uint32_t sequence)
{
    if (sequence > 4095 || (state.sequenceRolling ?
        sequence != gmuBootNextSequence(state) || state.sequenceTotal == UINT64_MAX :
        sequence <= state.sequence)) return false;
    if (state.sequenceRolling) {
        state.sequenceTotal++;
        if (!sequence) __atomic_add_fetch(&state.sequenceWraps, 1U, __ATOMIC_RELEASE);
    } else state.sequenceTotal = sequence;
    state.sequence = sequence;
    return true;
}

static inline bool gmuBootReadyForGpu(const FairladyGmuBootInput &input,
    const FairladyGmuBootReport &state)
{
    const bool configure = input.aqeConfigure || input.aqeEnabled;
    return input.startEnabled && !state.result && state.phase == 12 &&
        state.hostRing == unsigned(input.hostRing) &&
        state.aqeConfigured == unsigned(configure) &&
        state.aqeEnabled == unsigned(input.aqeEnabled) && state.ack == (input.hostRing ? 4U : 6U) + unsigned(configure);
}

enum : uint32_t {
    gmuBootReset = 0x1f800,
    gmuBootFwResult = 0x1f81c,
    gmuBootHfiStatus = 0x1f980,
    gmuBootHfiInit = 0x1f986,
    gmuBootToHostClear = 0x1f991,
    gmuBootToHostInfo = 0x1f992,
    gmuBootToHostMask = 0x1f993,
    gmuBootDoorbell = 0x1f994,
    gmuBootAoClear = 0x23b04,
    gmuBootAoStatus = 0x23b05,
    gmuBootAoMask = 0x23b06,
    gmuBootAoMaskBits = 0x7f,
};

template <class Port>
static bool gmuBootRead(Port &port, uint32_t word, uint32_t *value, FairladyGmuBootReport &state)
{
    state.address = 0x3d00000U + word * 4;
    state.value = *value = port.read(word);
    return *value != 0xffffffffU;
}

template <class Port>
static bool gmuBootWrite(Port &port, uint32_t word, uint32_t value, uint32_t mask,
                          FairladyGmuBootReport &state)
{
    port.write(word, value);
    uint32_t actual;
    const bool readable = gmuBootRead(port, word, &actual, state);
    return (readable || (value == 0xffffffffU && mask == 0xffffffffU)) && (actual & mask) == (value & mask);
}

template <class Port>
static int gmuBootFail(Port &port, FairladyGmuBootReport &state, int code)
{
    if (state.released) {
        port.capture(state);
        port.write(gmuBootReset, 1);
        port.fence();
        state.reset = port.read(gmuBootReset);
    }
    return state.result = code;
}

template <class Port>
static bool gmuBootFault(Port &port, FairladyGmuBootReport &state)
{
    const uint32_t previousAddress = state.address, previousValue = state.value;
    uint32_t interrupt;
    if (!gmuBootRead(port, gmuBootFwResult, &state.fwResult, state) ||
        !gmuBootRead(port, gmuBootAoStatus, &interrupt, state)) return true;
    state.aoStatus = interrupt;
    const bool fault = (state.fwResult & 0xe00U) || (interrupt & 0x29U);
    if (!fault) { state.address = previousAddress; state.value = previousValue; }
    return fault;
}

template <class Port>
static int gmuBootWait(Port &port, uint32_t word, uint32_t mask, uint32_t value,
                        uint32_t *sample, unsigned milliseconds, FairladyGmuBootReport &state)
{
    const uint64_t start = port.ticks(), budget = port.frequency() * milliseconds / 1000;
    for (unsigned attempt = 0; attempt < 100000; attempt++) {
        if (gmuBootFault(port, state)) return 77;
        if (!gmuBootRead(port, word, sample, state)) return 73;
        if ((*sample & mask) == value) return 0;
        if (port.ticks() - start >= budget) break;
        port.delay();
    }
    return word == gmuBootFwResult ? 75 : 76;
}

template <class Port>
static bool gmuBootQueuesValid(Port &port, const FairladyGmuBootInput &input)
{
    if (port.hfiRead(0) || port.hfiRead(1) != 210 || port.hfiRead(2) != 6 ||
        port.hfiRead(3) != 12 || port.hfiRead(4) != 3 || port.hfiRead(5) != 3) return false;
    for (unsigned queue = 0; queue < 3; queue++) {
        const unsigned header = 6 + queue * 12;
        if (port.hfiRead(header) != 1 || port.hfiRead(header + 1) != input.hfiAddress + 848 + queue * 4096 ||
            port.hfiRead(header + 2) != queue ||
            port.hfiRead(header + 3) != 1024 || port.hfiRead(header + 10) || port.hfiRead(header + 11))
            return false;
    }
    return true;
}

template <class Port>
static int gmuBootReadMessage(Port &port, unsigned queue, uint32_t *packet, unsigned *count, unsigned capacity = 64)
{
    const unsigned header = 6 + queue * 12, base = 212 + queue * 1024;
    const uint32_t read = port.hfiRead(header + 10), write = port.hfiRead(header + 11);
    if (read >= 1024 || write >= 1024 || (read & 3U) || (write & 3U)) return -81;
    if (read == write) return 0;
    port.fence();
    const uint32_t first = port.hfiRead(base + read);
    const unsigned size = (first >> 8) & 255U, aligned = (size + 3) & ~3U;
    const unsigned available = (write + 1024 - read) % 1024;
    if (!packet || !count || !size || size > capacity || aligned > available) return -81;
    for (unsigned index = 0; index < size; index++) packet[index] = port.hfiRead(base + (read + index) % 1024);
    port.fence();
    port.hfiWrite(header + 10, (read + aligned) % 1024);
    port.fence();
    *count = size;
    return 1;
}

template <class Port>
static int gmuBootFaultResult(Port &port, const FairladyGmuBootInput &input, FairladyGmuBootReport &state)
{
    for (unsigned queue = 1; queue <= 2; queue++) {
        for (unsigned handled = 0; handled < 64; handled++) {
            uint32_t packet[255] = {};
            unsigned count = 0;
            const int received = gmuBootReadMessage(port, queue, packet, &count, 255);
            if (received < 0) return -received;
            if (!received) break;
            if ((packet[0] & 255U) == 150) {
                state.address = input.hfiAddress + 848 + queue * 4096;
                state.value = packet[0];
                return gmuHfiDecodeFault(packet, count, &state.fault);
            }
        }
    }
    return 77;
}

template <class Port>
static int gmuBootQueueWrite(Port &port, const uint32_t *command, unsigned words)
{
    const unsigned aligned = (words + 3) & ~3U;
    const unsigned read = port.hfiRead(16), write = port.hfiRead(17);
    if (!words || words > 255 || ((command[0] >> 8) & 255U) != words ||
        read >= 1024 || write >= 1024 || (read & 3U) || (write & 3U) ||
        (read + 1024 - write - 1) % 1024 < aligned) return 79;
    for (unsigned index = 0; index < aligned; index++)
        port.hfiWrite(212 + (write + index) % 1024, index < words ? command[index] : 0xfafafafaU);
    port.fence();
    port.hfiWrite(17, (write + aligned) % 1024);
    port.fence();
    port.write(gmuBootDoorbell, 1);
    return 0;
}

template <class Port>
static int gmuBootService(Port &port, const uint32_t *packet, unsigned words, FairladyGmuBootReport &state)
{
    const unsigned id = packet[0] & 255U;
    if (((packet[0] >> 16) & 15U) || state.services.requests == UINT32_MAX) return 89;
    state.services.requests++;
    if (state.phase != 12 && state.services.requests > 128) return 89;
    uint32_t reply[11] = {};
    unsigned count = 0;
    if (id == 20) {
        FairladyGmuMemRequest request;
        const int decoded = gmuServiceDecode(packet, words, &request);
        state.services.kind = request.kind; state.services.flags = request.flags;
        state.services.size = request.size;
        if (decoded && !(decoded == 90 && fairlady_gpu_secure::cswWireAllowed(request))) return decoded;
        const int allocated = port.allocate(request, state.services);
        if (allocated) return allocated;
        gmuServiceReply(request, reply);
        count = 11;
    } else if (id == 110) {
        if (words != 3) return 89;
        reply[2] = packet[1]; reply[3] = packet[2];
        count = 6;
    } else if (id == 200) {
        if (words != 3 || packet[1] != 0 || !port.scaleGmu(packet[2])) return 93;
        state.services.scales++;
        return 0;
    } else return 87;
    const uint32_t nextSequence = gmuBootNextSequence(state);
    if (!gmuBootAdvanceSequence(state, nextSequence)) return 89;
    reply[0] = (nextSequence << 20) | (1U << 16) | (count << 8) | id;
    reply[1] = packet[0];
    const int result = gmuBootQueueWrite(port, reply, count);
    if (!result && id == 110) state.services.counters++;
    return result;
}

template <class Port>
static int gmuBootTransfer(Port &port, const FairladyGmuBootInput &input,
    const uint32_t *command, unsigned words, FairladyGmuBootReport &state,
    int (*observe)(Port &, FairladyGmuBootReport &) = nullptr)
{
    if (!command || !words || words > 255 || ((command[0] >> 8) & 255U) != words ||
        (command[0] & 0xf0000U) || (!(command[0] >> 20) && !state.sequenceRolling)) return 79;
    const uint32_t sent = command[0];
    if (((sent & 255U) == 11 || (sent & 255U) == 14) &&
        (state.context.result || !state.context.totalKiB || !state.context.gmemKiB)) return 88;
    const bool starting = (sent & 255U) == 10;
    if (starting && (!input.startEnabled || state.phase != 11 || state.ack != (input.hostRing ? 3U : 5U) + state.aqeConfigured ||
        bool(input.aqeConfigure || input.aqeEnabled) != bool(state.aqeConfigured) ||
        input.aqeEnabled != bool(state.aqeEnabled) ||
        state.context.result || !state.context.totalKiB)) return 94;
    if (!gmuBootAdvanceSequence(state, sent >> 20)) return 79;
    if (observe) {
        const int observed = observe(port, state);
        if (observed) return observed;
    }
    const int queued = gmuBootQueueWrite(port, command, words);
    if (queued) return queued;
    state.replyData = state.replyStatus = 0;
    const uint64_t start = port.ticks(), budget = port.frequency() * (starting ? 5U : 1U);
    bool acknowledged = false;
    for (unsigned attempt = 0; attempt < 100000; attempt++) {
        if (observe) {
            const int observed = observe(port, state);
            if (observed) return observed;
        }
        if (gmuBootFault(port, state)) return gmuBootFaultResult(port, input, state);
        bool backlog = false;
        for (unsigned queue = 1; queue <= 2; queue++) {
            for (unsigned handled = 0; handled < 32; handled++) {
                if (observe) {
                    const int observed = observe(port, state);
                    if (observed) return observed;
                }
                if (gmuBootFault(port, state)) return gmuBootFaultResult(port, input, state);
                if (port.ticks() - start >= budget) return 80;
                uint32_t packet[255] = {};
                unsigned count = 0;
                const int received = gmuBootReadMessage(port, queue, packet, &count, 255);
                if (received < 0) return -received;
                if (!received) break;
                if (handled == 31) backlog = true;
                if (received) {
                    state.address = input.hfiAddress + 848 + queue * 4096;
                    state.value = packet[0];
                    if ((packet[0] & 255U) == 150)
                        return gmuHfiDecodeFault(packet, count, &state.fault);
                    if ((packet[0] & 255U) == 100) {
                        state.replyStatus = count > 1 ? packet[1] : 0xffffffffU;
                        return 84;
                    }
                    if (((packet[0] >> 16) & 15U) == 1 && queue == 1) {
                        if (acknowledged) return 82;
                        FairladyGmuHfiAck reply;
                        const int decoded = gmuHfiDecodeAck(packet, count, sent, input.hfiVersion, &reply);
                        state.ack += reply.matched;
                        state.replyData = reply.data;
                        state.replyStatus = reply.status;
                        if (decoded) return decoded;
                        if ((sent & 255U) == 11 && reply.data) return 83;
                        acknowledged = true;
                    } else {
                        const unsigned id = packet[0] & 255U;
                        if (queue == 1 && (starting || state.phase == 12) && (id == 20 || id == 110 || id == 200)) {
                            const int serviced = gmuBootService(port, packet, count, state);
                            state.replyData = state.services.kind; state.replyStatus = state.services.flags;
                            if (serviced) return serviced;
                            continue;
                        }
                        if (((packet[0] >> 16) & 15U) || (id != 101 && id != 155)) return 87;
                        if (id == 101 && count < 4) return 81;
                        if (++state.debugMessages > 64) return 81;
                    }
                }
            }
        }
        if (acknowledged && !backlog) {
            if (gmuBootFault(port, state)) return gmuBootFaultResult(port, input, state);
            port.write(gmuBootToHostClear, 1);
            port.fence();
            return 0;
        }
        if (port.ticks() - start >= budget) break;
        if (!backlog) port.delay();
    }
    return 80;
}

template <class Port>
static int gmuBootSend(Port &port, const FairladyGmuBootInput &input,
    const uint32_t *command, unsigned words, FairladyGmuBootReport &state)
{
    if (!command || !gmuHfiBootCommandAllowed(command[0]) ||
        !gmuHfiBootPayloadAllowed(command, words)) return 79;
    return gmuBootTransfer(port, input, command, words, state);
}

template <class Port>
static int gmuBootSequence(Port &port, const FairladyGmuBootInput &input, FairladyGmuBootReport *report)
{
    *report = {};
    auto &state = *report;
    state.phase = 1;
    if (input.hostRing && (input.aqeConfigure || input.aqeEnabled)) return state.result = 71;
    state.hostRing = unsigned(input.hostRing);
    if (!input.clockReady || !input.memoryReady || !input.uncached || !input.hfiVersion ||
        (input.hfiAddress & 4095U) || (input.logAddress & 4095U) || (input.vrbAddress & 4095U) ||
        input.logAddress < 0x60000000U || uint64_t(input.logAddress) + 65536 > input.hfiAddress ||
        uint64_t(input.hfiAddress) + 16384 > input.vrbAddress || input.vrbAddress > 0x7ffff000U ||
        port.frequency() < 1000 || port.frequency() > 2000000000ULL) return state.result = 71;
    if (!gmuBootRead(port, gmuBootReset, &state.reset, state)) return state.result = 73;
    if (state.reset != 1) return state.result = 71;
    if (!port.pollingSafe()) return state.result = 72;
    if (!gmuBootQueuesValid(port, input)) return state.result = 78;
    if (!port.prepareTables(state)) return state.result = 86;
    if (!port.prepareContext(state)) return state.result = 88;
    if (!gmuBootRead(port, gmuBootHfiStatus, &state.hfiStatus, state)) return state.result = 73;
    if (state.hfiStatus & 1U) return state.result = 71;
    state.phase = 2;
    if (!gmuBootWrite(port, gmuBootToHostMask, 0xffffffffU, 0xffffffffU, state) ||
        !gmuBootWrite(port, gmuBootAoMask, 0xffffffffU, gmuBootAoMaskBits, state)) return state.result = 74;
    port.write(gmuBootToHostClear, 0xffffffffU);
    port.write(gmuBootAoClear, 0xffffffffU);
    state.phase = 3;
    const uint32_t registers[] = {0x1f7e9, 0x1f7ed, 0x1f7ec, gmuBootFwResult, 0x1f801,
        0x1f985, 0x1f984, 0x23b11, 0x1f82d, 0x3c03, 0x3c04, 0x3c05, 0x3c06,
        0x3c00, 0x1f50b, 0x3c45, 0x1f9cb, 0x1f9c9, 0x1f9ca, 0x1f9c8,
        0x1f40f, 0x1f400, 0x1f401};
    const uint32_t values[] = {15, 1, 1, 0, 2, input.hfiAddress, 1, 0x80c808c0, 0x4052,
        0x71e20, 0x71e20, 0x71e20, 0x71e20, 0x20023000, 0x33, 8, input.vrbAddress,
        0, 0x08020100, input.logAddress | 15U, 1, 1, 1};
    for (unsigned index = 0; index < sizeof(registers) / sizeof(registers[0]); index++) {
        const uint32_t mask = registers[index] == gmuBootFwResult ? 0xfffU : 0U;
        if (!gmuBootWrite(port, registers[index], values[index], mask, state)) return state.result = 74;
    }
    state.phase = 4;
    state.released = 1;
    port.write(gmuBootReset, 0);
    port.fence();
    state.reset = port.read(gmuBootReset);
    if (state.reset != 0) return gmuBootFail(port, state, 85);
    int result = gmuBootWait(port, gmuBootFwResult, 0x1ff, 0x100, &state.fwResult, 100, state);
    if (result) return gmuBootFail(port, state, result);
    state.phase = 5;
    port.write(gmuBootHfiInit, 1);
    port.fence();
    result = gmuBootWait(port, gmuBootHfiStatus, 1, 1, &state.hfiStatus, 100, state);
    if (result) return gmuBootFail(port, state, result);
    state.phase = 6;
    result = gmuBootSend(port, input, port.tables.perf, 17, state);
    if (result) return gmuBootFail(port, state, result);
    state.phase = 7;
    result = gmuBootSend(port, input, port.tables.bandwidth, 160, state);
    if (result) return gmuBootFail(port, state, result);
    const uint32_t hwsched[] = {0x30040b, 1, 1, 0};
    const uint32_t profiling[] = {0x40040b, 16, 1, 0};
    const uint32_t core[] = {0x50020e, 0};
    if (input.hostRing) {
        state.phase = 10;
        const uint32_t hostCore[] = {0x30020e, 0};
        result = gmuBootSend(port, input, hostCore, 2, state);
        if (result) return gmuBootFail(port, state, result);
    } else {
    state.phase = 8;
    result = gmuBootSend(port, input, hwsched, 4, state);
    if (result) return gmuBootFail(port, state, result);
    state.phase = 9;
    result = gmuBootSend(port, input, profiling, 4, state);
    if (result) return gmuBootFail(port, state, result);
    state.phase = 10;
    result = gmuBootSend(port, input, core, 2, state);
    if (result) return gmuBootFail(port, state, result);
    }
    if (input.aqeConfigure || input.aqeEnabled) {
        state.phase = 14;
        const uint32_t aqe[] = {0x60040b, 29, unsigned(input.aqeEnabled), 0};
        result = gmuBootSend(port, input, aqe, 4, state);
        if (result) return gmuBootFail(port, state, result);
        state.aqeConfigured = 1;
        state.aqeEnabled = unsigned(input.aqeEnabled);
    }
    state.reset = port.read(gmuBootReset);
    if (state.reset) return gmuBootFail(port, state, 85);
    if (gmuBootFault(port, state)) return gmuBootFail(port, state, gmuBootFaultResult(port, input, state));
    state.phase = 11;
    if (input.startEnabled) {
        const uint32_t start = (((input.hostRing ? 4U : 6U) + state.aqeConfigured) << 20) | 0x10aU;
        result = gmuBootSend(port, input, &start, 1, state);
        if (result) return gmuBootFail(port, state, result);
        if (gmuBootFault(port, state)) return gmuBootFail(port, state, gmuBootFaultResult(port, input, state));
        state.reset = port.read(gmuBootReset);
        if (state.reset) return gmuBootFail(port, state, 85);
        state.phase = 12;
    }
    return 0;
}

template <class Port>
static int gmuBootPoll(Port &port, const FairladyGmuBootInput &input, FairladyGmuBootReport &state)
{
    if (state.result || state.phase != 12) return state.result = 94;
    state.reset = port.read(gmuBootReset);
    if (state.reset) { state.phase = 13; return gmuBootFail(port, state, 85); }
    if (gmuBootFault(port, state)) { state.phase = 13; return gmuBootFail(port, state, gmuBootFaultResult(port, input, state)); }
    for (unsigned handled = 0; handled < 64; handled++) {
        bool active = false;
        for (unsigned queue = 1; queue <= 2; queue++) {
            uint32_t packet[255] = {};
            unsigned count = 0;
            int result = gmuBootReadMessage(port, queue, packet, &count, 255);
            if (result < 0) result = -result;
            else if (result) {
                active = true;
                state.address = input.hfiAddress + 848 + queue * 4096;
                state.value = packet[0];
                const unsigned id = packet[0] & 255U, type = (packet[0] >> 16) & 15U;
                if (id == 150) result = gmuHfiDecodeFault(packet, count, &state.fault);
                else if (id == 100) result = 84;
                else if (queue == 1 && !type && (id == 20 || id == 110 || id == 200))
                    result = gmuBootService(port, packet, count, state);
                else if (!type && ((id == 101 && count >= 4) || id == 155)) result = 0;
                else result = type == 1 ? 82 : 87;
            }
            if (result) { state.phase = 13; return gmuBootFail(port, state, result); }
        }
        if (!active) {
            if (gmuBootFault(port, state)) { state.phase = 13; return gmuBootFail(port, state, gmuBootFaultResult(port, input, state)); }
            port.write(gmuBootToHostClear, 1);
            port.fence();
            return 0;
        }
    }
    state.phase = 13;
    return gmuBootFail(port, state, 81);
}

template <class Port>
static bool gmuBootSerialQueuesEmpty(Port &port)
{
    port.fence();
    for (unsigned queue = 0; queue < 3; queue++) {
        const unsigned header = 6 + queue * 12;
        const uint32_t read = port.hfiRead(header + 10), write = port.hfiRead(header + 11);
        if (read >= 1024 || write >= 1024 || ((read | write) & 3U) || read != write) return false;
    }
    port.fence();
    return true;
}

template <class Port>
static int gmuBootSerialReady(Port &port, const FairladyGmuBootInput &input, FairladyGmuBootReport &state)
{
    if (state.result || state.phase != 12 || state.sequence > 4095 ||
        (state.sequenceRolling && (state.sequenceTotal & 0xfffU) != state.sequence)) return 79;
    const uint64_t frequency = port.frequency(), started = port.ticks();
    if (frequency < 1000 || frequency > 2000000000ULL) return 79;
    for (unsigned attempt = 0; attempt < 64; attempt++) {
        const int result = gmuBootPoll(port, input, state);
        if (result) return result;
        if (gmuBootSerialQueuesEmpty(port)) {
            if (!state.sequenceRolling) {
                state.sequenceTotal = state.sequence;
                state.sequenceRolling = 1;
            }
            return 0;
        }
        if (port.ticks() - started >= frequency / 20) break;
        port.delay();
    }
    return 80;
}

