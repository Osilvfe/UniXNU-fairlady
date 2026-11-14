#pragma once
#include "GpuSecureAssign.h"

namespace fairlady_gpu_secure {

struct BridgeReport {
    CallReport enableQuery, createQuery, enable, create;
    uint64_t physical, bytes, handle;
    bool enabled, registered, uncertain;
};

template <class Port>
struct CapturePort {
    Port &port;
    uint64_t last[8] = {};
    void smc(uint64_t registers[8])
    {
        port.smc(registers);
        for (unsigned index = 0; index < 8; index++) last[index] = registers[index];
    }
    void delayMilliseconds(unsigned milliseconds) { port.delayMilliseconds(milliseconds); }
};

template <class Port>
static bool bridgeAvailable(Port &port, uint64_t function, CallReport &report)
{
    const uint64_t registers[8] = {availableFunction, 1, function & UINT64_C(0x3fffffff), 0, 0, 0, 0, 0};
    report = invoke(port, registers);
    return report.completed && !report.status && report.reply == 1;
}

template <class Port>
static bool registerBridge(Port &port, uint64_t physical, uint64_t bytes, BridgeReport &state)
{
    if (state.physical || !physicalRange(physical, bytes, 4096) || (bytes & 4095U) || bytes > 65536)
        return false;
    state.physical = physical;
    state.bytes = bytes;
    if (!bridgeAvailable(port, UINT64_C(0x42000c1c), state.enableQuery) ||
        !bridgeAvailable(port, UINT64_C(0x42000c1e), state.createQuery)) return false;
    const uint64_t enable[8] = {UINT64_C(0x42000c1c), 0, 0, 0, 0, 0, 0, 0};
    state.enable = invoke(port, enable);
    if (!state.enable.completed || state.enable.status || state.enable.reply) {
        state.uncertain = !state.enable.completed;
        return false;
    }
    state.enabled = true;
    const uint64_t create[8] = {UINT64_C(0x42000c1e), 4, physical | 6U, physical | 6U,
        bytes | (UINT64_C(1) << 9), 3, 0, 0};
    CapturePort<Port> capture = {port, {}};
    state.create = invoke(capture, create);
    if (!state.create.completed || state.create.status || state.create.reply) {
        state.uncertain = true;
        return false;
    }
    state.handle = capture.last[2];
    state.registered = true;
    return true;
}

}
