#include <array>
#include <cassert>
#include <cstdio>
#include <vector>
#include "GpuAperture.h"

struct Port {
    std::vector<std::array<uint64_t, 8>> requests;
    unsigned bank = 19, delayCalls = 0, configCalls = 0;
    bool unavailable = false, queryError = false, configError = false;
    bool interrupt = false, endlessInterrupt = false, busy = false, endlessBusy = false;
    bool resumed = false;
    uint64_t busyStatus = UINT64_MAX - 11;
    void apertureDelay() { delayCalls++; }
    void smc(uint64_t registers[8])
    {
        std::array<uint64_t, 8> request;
        for (unsigned index = 0; index < 8; index++) request[index] = registers[index];
        requests.push_back(request);
        const bool query = registers[1] == 1;
        assert(registers[0] == (query ? 0x42000601U : 0x42000c1bU) ||
            (registers[0] == 1 && (interrupt || endlessInterrupt)));
        assert(registers[1] == (query ? 1U : 4U));
        assert(registers[2] == (query ? 0x02000c1bU : (0xffff0000U | bank)));
        assert(registers[3] == (query ? 0U : 0xffffffffU));
        assert(registers[4] == registers[3] && registers[5] == registers[3]);
        assert(!registers[7]);
        if (registers[0] == 1) { assert(registers[6] == 0x12345678); resumed = true; }
        else assert(!registers[6]);
        if (endlessInterrupt || (interrupt && !query && !resumed)) {
            registers[0] = 1; registers[6] = 0x12345678; return;
        }
        if (!query) {
            configCalls++;
            if (endlessBusy || (busy && configCalls == 1)) {
                registers[0] = busyStatus; return;
            }
        }
        registers[0] = (query ? queryError : configError) ? UINT64_MAX : 0;
        registers[1] = query ? (unavailable ? 0 : 1) : 0xfeed;
    }
};

int main()
{
    FairladyGpuApertureReport report;
    for (unsigned bank : {0U, 19U, 31U, 255U}) {
        Port model; model.bank = bank;
        assert(gpuApertureConfigure(model, bank, &report));
        assert(report.configured && report.phase == 3 && !report.result && report.available);
        assert(report.bank == bank && report.calls == 2 && !report.interrupted && !report.busyRetries);
        assert(report.reply == 0xfeed && model.configCalls == 1);
    }
    for (unsigned bank : {256U, UINT32_MAX}) {
        Port model;
        assert(!gpuApertureConfigure(model, bank, &report) && model.requests.empty());
        assert(report.result == 130 && !report.configured);
    }
    Port unsupported; unsupported.unavailable = true;
    assert(!gpuApertureConfigure(unsupported, 19, &report));
    assert(report.result == 132 && !unsupported.configCalls && report.calls == 1);
    Port queryFailure; queryFailure.queryError = true;
    assert(!gpuApertureConfigure(queryFailure, 19, &report));
    assert(report.result == 131 && !queryFailure.configCalls);
    Port failure; failure.configError = true;
    assert(!gpuApertureConfigure(failure, 19, &report));
    assert(report.result == 133 && !report.configured && report.status == UINT64_MAX);
    Port interrupted; interrupted.interrupt = true;
    assert(gpuApertureConfigure(interrupted, 19, &report));
    assert(report.interrupted == 1 && report.calls == 3 && interrupted.resumed);
    Port endless; endless.endlessInterrupt = true;
    assert(!gpuApertureConfigure(endless, 19, &report));
    assert(report.calls == 32 && report.interrupted == 32 && !report.configured);
    for (uint64_t status : {UINT64_C(0xfffffff4), UINT64_MAX - 11}) {
        Port retry; retry.busy = true; retry.busyStatus = status;
        assert(gpuApertureConfigure(retry, 19, &report));
        assert(report.busyRetries == 1 && retry.delayCalls == 1 && retry.configCalls == 2);
        Port stuck; stuck.endlessBusy = true; stuck.busyStatus = status;
        assert(!gpuApertureConfigure(stuck, 19, &report));
        assert(report.result == 133 && report.busyRetries == 1 && stuck.configCalls == 2);
    }
    puts("PASS: exact SCM CP SMMU aperture bank/VAL4 arguments, availability, x6 resume, bounded busy/errors, no unsupported fallback");
}
