import hashlib
import json
from pathlib import Path
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
CURRENT = DEVICE / 'out/current/run169'


def method(source, marker):
    start = source.index(marker)
    opening = source.index('{', start)
    depth = 1
    ending = opening + 1
    while depth:
        depth += (source[ending] == '{') - (source[ending] == '}')
        ending += 1
    return source[start:ending]


def main():
    implementation = (PATCHES / 'GmuBoot.cpp').read_text()
    memory = (DEVICE / 'out/current/run168/build/fairlady/gpu/GmuMemory.cpp').read_text()
    legacy = (DEVICE / 'patches/run142/GmuBoot.cpp').read_text()
    target = CURRENT / 'analysis/gpu-adapter'
    target.mkdir(parents=True, exist_ok=True)
    fixture = r'''
#include <cassert>
#include <cstdio>
#include <map>
#include <vector>
#include "GmuBootSeq.h"
#include "GpuExecSeq.h"
#include "GpuRegisterProfile.h"
#include "GpuAddressLayout.h"
struct Access {
    unsigned window, offset, value;
    bool operator==(const Access &other) const {
        return window == other.window && offset == other.offset && value == other.value;
    }
};
static std::vector<Access> writes, reads;
static std::vector<unsigned> checkpointOperations;
extern "C" void fairlady_gpu_checkpoint(unsigned, unsigned operation, uint32_t, uint64_t) {
    checkpointOperations.push_back(operation);
}
static unsigned faultPublications;
extern "C" void fairlady_gpu_fault_checkpoint(const FairladyGpuExecReport *) { faultPublications++; }
struct Window {
    unsigned kind = 0, dropOffset = UINT32_MAX, dropValue = UINT32_MAX;
    std::map<unsigned, uint32_t> values;
    unsigned notifications = 0;
    void notify(unsigned offset, uint32_t value) { notifications++; write(offset, value); }
    uint32_t read(unsigned offset) { reads.push_back({kind, offset, 0}); return values[offset]; }
    uint32_t read32(unsigned offset) { return read(offset); }
    void write(unsigned offset, uint32_t value) {
        writes.push_back({kind, offset, value});
        if (offset != dropOffset || value != dropValue) values[offset] = value;
    }
};
static Window smmu;
struct Port;
static FairladyGmuBootInput bootInput;
static int transferResult;
static bool secureReady = true;
static bool FairladyGpuSecureReady() { return secureReady; }
template <class Port> static bool gpuApCommand(Port &, const uint32_t *, unsigned) { return false; }
template <class Port> static bool gpuApIdle(Port &) { return false; }
static int gmuBootTransfer(Port &, const FairladyGmuBootInput &, const uint32_t *, unsigned, FairladyGmuBootReport &, int (*)(Port &, FairladyGmuBootReport &));
'''
    fixture += method(memory, 'bool FairladyGpuMemoryFault(') + '\n'
    fixture += '''
struct Port {
    Window gmu, gpu;
    Window &smmu = ::smmu;
    FairladyGpuBootMemory gpuMemory = {};
    FairladyGpuFaultWatch faultWatch = {};
    FairladyGmuBootReport boot = {};
    FairladyGmuBootReport *activeBoot = &boot;
    bool gxActive = false, gxLease = false, rawInFlight = false;
    bool apPending = false;
    unsigned accessDenied = 0, captures = 0;
    FairladyGpuExecReport *activeExec = nullptr;
    uint32_t hfiStorage[4096] = {};
    volatile uint32_t *hfi = hfiStorage;
    void fence() {}
    uint64_t now = 0;
    uint64_t ticks() { return now; }
    uint64_t frequency() { return 1000000; }
    void delay() { now += 1000; }
    void capture(FairladyGmuBootReport &) { captures++; }
    Port() {
        gmu.kind = 1;
        faultWatch = {{0x20000, 0x22000, 0x34000}, 4096, {0, 2, 20}, 1};
        gpuMemory.translation.attached = 1;
        gpuMemory.translation.context = 0x33000;
        gmu.values[0x1f81c * 4 - 0x37000] = 0x100;
    }
'''
    for marker in ('uint32_t gxPower()', 'bool gpuAccessReady()', 'bool allowGpuAccess(', 'bool gpuHealth(', 'bool secureWindowReady()', 'static int sampleRawFault(', 'bool gpuCommand(', 'bool gpuIdle()', 'bool configureGpu(',
                   'bool finishGpuSecurity()', 'void captureGpu(', 'uint32_t read(unsigned word)', 'void write(unsigned word',
                   'uint32_t hfiRead(', 'void hfiWrite('):
        fixture += method(implementation, marker) + '\n'
    fixture += method((DEVICE / 'patches/run150/GmuBoot.cpp').read_text(), 'bool configureGpu(').replace(
        'configureGpu(', 'oldConfigureGpu(', 1) + '\n'
    fixture += '''};
static int gmuBootTransfer(Port &port, const FairladyGmuBootInput &, const uint32_t *packet,
    unsigned words, FairladyGmuBootReport &state, int (*observe)(Port &, FairladyGmuBootReport &)) {
    assert((packet[0] & 255U) == 131 && port.rawInFlight);
    assert(((packet[0] >> 8) & 255U) == words && packet[0] >> 20 == state.sequence + 1);
    state.sequence = packet[0] >> 20;
    const int before = observe ? observe(port, state) : 0;
    if (before) return before;
    assert(!gmuBootQueueWrite(port, packet, words));
    const int after = observe ? observe(port, state) : 0;
    if (after) return after;
    return transferResult;
}
struct LegacyPort { Window gmu, gpu, clocks;
'''
    for marker in ('uint32_t gxPower()', 'void write(unsigned word'):
        fixture += method(legacy, marker) + '\n'
    fixture += r'''
};
static Access expected(unsigned word, unsigned value) {
    return word >= 0xdc00 ? Access{1, word * 4 - 0x37000, value} : Access{0, word * 4, value};
}
int main() {
    smmu.kind = 2;
    Port actual;
    LegacyPort legacy;
    assert(actual.gxPower() == 0 && gpuGxPowered(actual.gxPower()));
    assert(legacy.gxPower() == 0 && !(legacy.gxPower() & (1U << 31)));
    FairladyGpuExecReport status = {};
    smmu.values[0x33058] = 0x400;
    smmu.values[0x33060] = 0xc8f027cd;
    smmu.values[0x33064] = 0x1fcc9;
    assert(!FairladyGpuMemoryFault(actual.gpuMemory, &status));
    assert(status.smmuFsr == 0x400 && status.smmuFar == 0);
    smmu.values[0x33058] = 0x408;
    assert(FairladyGpuMemoryFault(actual.gpuMemory, &status));
    assert(status.smmuFar == 0x1fcc9c8f027cdULL);
    assert(!actual.gpuHealth());
    smmu.values[0x33058] = 0x400;
    assert(!actual.configureGpu(status));
    status.oob = 1U << 31; status.gx = 0;
    actual.gmu.values[0x23b10 * 4 - 0x37000] = 1;
    assert(!actual.allowGpuAccess(status) && !actual.gxLease);
    actual.gmu.values[0x23b10 * 4 - 0x37000] = 0;
    assert(actual.allowGpuAccess(status) && actual.gxLease && status.lease);
    secureReady = false;
    assert(!actual.gpuHealth());
    secureReady = true;
    actual.gpu.values[0x3c45 * 4] = 8;
    actual.gpu.values[0xa * 4] = 1;
    assert(actual.oldConfigureGpu(status));
    assert(actual.gpu.values[0x3c45 * 4] == 8 && actual.gpu.values[0xa * 4] == 1);
    writes.clear();
    assert(actual.configureGpu(status));
    assert(!actual.gpu.values[0x3c45 * 4] && !actual.gpu.values[0xa * 4]);
    std::vector<Access> expectedWrites = {expected(0x81c, 0), expected(0x3c45, 0), expected(0xa, 0), expected(0x62, 0)};
    unsigned aperture = UINT32_MAX, dropped = 0;
    for (const auto &operation : fairladyGpuRegisters) {
        const unsigned next = operation.pipe << 12;
        if (next != aperture) {
            expectedWrites.push_back(expected(0x81c, next));
            aperture = next;
        }
        expectedWrites.push_back(expected(operation.word, operation.value));
        if (operation.word >= 0x4000 && operation.word < 0xdc00) dropped++;
    }
    expectedWrites.push_back(expected(0x81c, 0));
    assert(writes == expectedWrites && dropped != 0);
    assert(sizeof(fairladyGpuRegisters) / sizeof(fairladyGpuRegisters[0]) == 206);
    for (unsigned slot = 0; slot < 64; slot++) {
        unsigned count = 0;
        for (const auto &operation : fairladyGpuRegisters) count += operation.word == 0x850 + slot;
        assert(count == 1);
    }
    for (unsigned refused : {0x3c45U, 0xaU, 0x885U, 0x62U}) {
        Port retained;
        retained.gmu.values[0x23b10 * 4 - 0x37000] = 0;
        assert(retained.allowGpuAccess(status));
        retained.gpu.values[refused * 4] = 8;
        retained.gpu.dropOffset = refused * 4; retained.gpu.dropValue = 0;
        assert(!retained.configureGpu(status) && retained.gpu.values[refused * 4] == 8);
    }
    assert(actual.gpu.values[0x62 * 4] == 0);
    for (const auto &entry : expectedWrites) assert(!(entry == expected(fairladyGpuGmemProtect, 0x12000000)));
    writes.clear();
    assert(actual.finishGpuSecurity());
    assert(writes == std::vector<Access>({
        expected(0x81c, 1U << 12), expected(fairladyGpuGmemProtect, 0x12000000), expected(0x81c, 0)}));
    writes.clear();
    for (const auto &operation : fairladyGpuRegisters) legacy.write(operation.word, operation.value);
    assert(writes.size() + dropped == 206);
    writes.clear();
    for (unsigned word : {0U, 0x3fffU, 0x4000U, 0xdbffU, 0xdc00U, 0x27bffU}) {
        actual.write(word, word ^ 0xa55a);
        assert(writes.back() == expected(word, word ^ 0xa55a));
        assert(actual.read(word) == (word ^ 0xa55a));
    }
    const unsigned before = writes.size();
    actual.write(0x27c00, 42); actual.write(UINT32_MAX, 42);
    assert(writes.size() == before && actual.read(0x27c00) == UINT32_MAX);
    for (uint32_t raw : {0U, 1U, 2U, 3U, UINT32_MAX}) {
        actual.gmu.values[0x1f7e8 * 4 - 0x37000] = raw;
        assert(actual.gxPower() == raw);
        assert(actual.gpuHealth() == (raw == 0));
    }
    for (unsigned phase : {20U, 21U, 22U, 23U}) {
        Port unleased;
        FairladyGpuExecReport failure = {}; failure.phase = phase;
        reads.clear(); writes.clear();
        unleased.captureGpu(failure);
        assert(!failure.gxDiagnosticValid && !failure.lease && failure.gmuReset == 1);
        for (const auto &access : reads) {
            if (access.window == 2) continue;
            const unsigned word = access.window == 1 ? (access.offset + 0x37000) / 4 : access.offset / 4;
            assert(!gpuRegisterNeedsLease(word));
        }
        assert(!unleased.gxLease);
    }
    for (const auto &drop : {expected(0x81c, 1U << 12),
            expected(fairladyGpuGmemProtect, 0x12000000), expected(0x81c, 0)}) {
        Port security; security.gxLease = true;
        Window &window = drop.window == 1 ? security.gmu : security.gpu;
        window.dropOffset = drop.offset; window.dropValue = drop.value;
        writes.clear();
        assert(!security.finishGpuSecurity());
        if (drop.value == (1U << 12)) assert(writes.size() == 1);
    }
    for (uint32_t busy : {1U << 23, UINT32_MAX}) {
        Port pending; pending.gxLease = true; pending.gxActive = true; pending.rawInFlight = true;
        pending.gmu.values[0x23b0c * 4 - 0x37000] = busy;
        reads.clear(); writes.clear();
        assert(!pending.gpuIdle() && pending.rawInFlight && pending.now >= 200000);
        FairladyGpuExecReport failure = {}; failure.phase = 26;
        pending.captureGpu(failure);
        assert(failure.rawPending && !failure.gxDiagnosticValid);
        for (const auto &access : reads) {
            if (access.window == 2) continue;
            const unsigned word = access.window == 1 ? (access.offset + 0x37000) / 4 : access.offset / 4;
            assert(!gpuRegisterNeedsLease(word));
        }
    }
    for (int result : {0, 83}) {
        Port transport; transport.gxLease = transport.gxActive = true;
        transport.gpuMemory.frozen = 1;
        for (const auto &operation : fairladyGpuRegisters)
            if (operation.word >= 0xf800 && operation.word <= 0xf803) transport.write(operation.word, operation.value);
        transport.gpuMemory.pwrup.address = 0x80040000;
        FairladyGpuExecReport execution = {}; execution.phase = 26;
        transport.activeExec = &execution;
        const uint32_t initialize[] = {0, gpuType7(0x17, 1), 1U << 27, gpuType7(0x48, 7),
            0x14b, 3, 0x20000000, 2, 0x80040000, 0, 1U << 31};
        transferResult = result;
        transport.boot.sequence = 12;
        checkpointOperations.clear();
        assert(transport.gpuCommand(initialize, 11, 131) == !result);
        assert(checkpointOperations == std::vector<unsigned>({1, 1, 1, 1, 4, 8, 2, 9, 5}));
        assert(transport.hfiStorage[17] == 12 && transport.hfiStorage[212 + 11] == 0xfafafafaU);
        assert(transport.hfiStorage[212] == 0xd00b83U);
        assert(transport.rawInFlight && transport.boot.result == result && transport.gmu.notifications == 1);
        if (!result) assert(transport.gpuIdle() && !transport.rawInFlight);
        else {
            reads.clear(); transport.captureGpu(execution);
            assert(execution.rawPending && !execution.gxDiagnosticValid);
            for (const auto &access : reads) {
                if (access.window == 2) continue;
                const unsigned word = access.window == 1 ? (access.offset + 0x37000) / 4 : access.offset / 4;
                assert(!gpuRegisterNeedsLease(word));
            }
        }
    }
    Port window; window.gxLease = true;
    for (const auto &operation : fairladyGpuRegisters)
        if (operation.word >= 0xf800 && operation.word <= 0xf803) window.write(operation.word, operation.value);
    assert(window.secureWindowReady());
    for (unsigned word : {0xf800U, 0xf801U, 0xf802U, 0xf803U}) {
        const uint32_t original = window.read(word);
        window.write(word, original ^ 1);
        assert(!window.secureWindowReady());
        window.write(word, original);
        assert(window.secureWindowReady());
    }
    window.rawInFlight = true;
    reads.clear();
    assert(!window.secureWindowReady() && reads.empty());
    Port completed; completed.gxLease = completed.gxActive = completed.rawInFlight = true;
    assert(completed.gpuIdle() && !completed.rawInFlight);
    Port pendingDenied; pendingDenied.gxLease = true; pendingDenied.rawInFlight = true;
    reads.clear(); writes.clear();
    assert(pendingDenied.read(0x8b5) == UINT32_MAX);
    pendingDenied.write(0x816, 0);
    assert(writes.empty());
    for (const auto &access : reads) {
        const unsigned word = access.window == 1 ? (access.offset + 0x37000) / 4 : access.offset / 4;
        assert(!gpuRegisterNeedsLease(word));
    }
    Port denied;
    reads.clear(); writes.clear();
    assert(denied.read(0x8b5) == UINT32_MAX);
    denied.write(0xf803, 0);
    assert(reads.empty() && writes.empty() && denied.accessDenied == 0xf804);
    for (uint32_t power : {0U, 1U, 2U, 3U, UINT32_MAX}) {
        Port changed; changed.gxLease = true; changed.gxActive = true;
        changed.gmu.values[0x1f7e8 * 4 - 0x37000] = power;
        changed.gmu.values[0x23b10 * 4 - 0x37000] = power == 0 ? 1 : 0;
        FairladyGpuExecReport failure = {}; failure.phase = 31;
        reads.clear();
        changed.captureGpu(failure);
        assert(!failure.gxDiagnosticValid && !changed.gxLease);
        for (const auto &access : reads) {
            if (access.window == 2) continue;
            const unsigned word = access.window == 1 ? (access.offset + 0x37000) / 4 : access.offset / 4;
            assert(!gpuRegisterNeedsLease(word));
        }
    }
    Port reset; reset.gxLease = true; reset.gxActive = true;
    reset.gmu.values[gmuBootReset * 4 - 0x37000] = 1;
    FairladyGpuExecReport afterReset = {}; afterReset.phase = 31;
    reads.clear();
    reset.captureGpu(afterReset);
    assert(!afterReset.gxDiagnosticValid && !reset.gxLease);
    for (const auto &access : reads) {
        if (access.window == 2) continue;
        const unsigned word = access.window == 1 ? (access.offset + 0x37000) / 4 : access.offset / 4;
        assert(!gpuRegisterNeedsLease(word));
    }
    Port fault; fault.gxLease = fault.gxActive = fault.rawInFlight = true;
    FairladyGpuExecReport faultReport = {}; faultReport.phase = 26; fault.activeExec = &faultReport;
    smmu.values[0x22058] = 0x40000408;
    smmu.values[0x22060] = 0xf0001000; smmu.values[0x22064] = 0;
    smmu.values[0x22068] = 0x10; smmu.values[0x1408] = 2;
    assert(Port::sampleRawFault(fault, fault.boot) == 119);
    assert(faultReport.fault.bank == 2 && faultReport.fault.far == 0xf0001000 && faultReport.fault.held);
    reads.clear(); writes.clear();
    fault.captureGpu(faultReport);
    assert(reads.empty() && writes.empty() && faultReport.rawPending && faultReport.gmuReset == UINT32_MAX);
    assert(!fault.gxLease && !fault.gxActive);
    smmu.values[0x22058] = 0x400;
    Port cm3; cm3.rawInFlight = cm3.gxLease = cm3.gxActive = true;
    FairladyGpuExecReport cm3Report = {}; cm3Report.phase = 26; cm3.activeExec = &cm3Report;
    cm3.gmu.values[0x1f992 * 4 - 0x37000] = 1U << 15;
    reads.clear(); writes.clear();
    const unsigned publications = faultPublications;
    assert(Port::sampleRawFault(cm3, cm3.boot) == 120);
    assert(cm3Report.asyncFault.kind == 1 && faultPublications == publications + 1);
    for (const auto &access : reads) assert(access.window == 1);
    reads.clear();
    assert(Port::sampleRawFault(cm3, cm3.boot) == 120 && reads.empty());
    assert(faultPublications == publications + 1);
    cm3.captureGpu(cm3Report);
    assert(reads.empty() && writes.empty() && cm3Report.rawPending && cm3Report.gmuReset == UINT32_MAX);
    assert(!cm3.gxActive && !cm3.gxLease);
    Port timeout; timeout.rawInFlight = timeout.gxLease = true;
    FairladyGpuExecReport timeoutReport = {}; timeoutReport.phase = 26;
    reads.clear(); writes.clear();
    timeout.captureGpu(timeoutReport);
    assert(reads.empty() && writes.empty() && timeoutReport.gmuReset == UINT32_MAX);
    printf("PASS: actual adapter all206 configuration writes, GMEM protect, window boundaries, GX states, FSR format; old905c false gate and %u dropped writes reproduced\n", dropped);
}
'''
    file = target / 'actual-adapter.cpp'
    file.write_text(fixture)
    binary = target / 'actual-adapter'
    command = ['clang++', '-std=c++17', '-g', '-fsanitize=address,undefined',
               '-Wall', '-Wextra', '-Werror', '-I' + str(CURRENT / 'analysis/fixture'), '-I' + str(PATCHES),
               '-I' + str(DEVICE / 'patches/run163'), '-I' + str(DEVICE / 'patches/run160'),
               '-I' + str(DEVICE / 'out/current/run168/build/fairlady/gpu'), str(file), '-o', str(binary)]
    subprocess.run(command, check=True)
    result = subprocess.check_output([str(binary)], text=True)
    print(result, end='')
    report = dict(actual_production_methods_compiled=True, gpu_register_writes=206,
                  gx_power_register_word=0x1f7e8, gx_status_uses_off_bits=True,
                  legacy_bcr_gate_false_rejection_reproduced=True,
                  legacy_high_gpu_writes_dropped_reproduced=True,
                  gmem_security_protect_write_reaches_mmio=True, oob_lease_and_fence_required_for_gx=True,
                  early_failure_and_lost_power_capture_never_reads_gx=True,
                  gmem_protect_and_both_aperture_readback_failures_refused=True,
                  raw_pending_busy_poll_and_capture_never_read_gx=True,
                  actual_raw_queue_publish_doorbell_notify_ack_order_exercised=True,
                  trusted_window_four_register_mutations_refused_and_pending_no_reads=True,
                  format_only_fsr_does_not_validate_far=True,
                  raw_notification_and_first_fault_capture_tested=True, raw_pending_capture_performs_no_mmio_or_reset=True,
                  cm3_fault_captured_before_smmu_and_gx=True, first_fault_publication_once=True,
                  asan_ubsan_passed=True, output=result.strip(),
                  fixture_sha256=hashlib.sha256(fixture.encode()).hexdigest(),
                  hardware_tested=False)
    (CURRENT / 'analysis/gpu-adapter-test.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    main()
