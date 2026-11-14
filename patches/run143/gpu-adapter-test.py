import hashlib
import json
from pathlib import Path
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
CURRENT = DEVICE / 'out/current/run143'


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
    memory = (PATCHES / 'GmuMemory.cpp').read_text()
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
struct Access {
    unsigned window, offset, value;
    bool operator==(const Access &other) const {
        return window == other.window && offset == other.offset && value == other.value;
    }
};
static std::vector<Access> writes;
struct Window {
    unsigned kind = 0;
    std::map<unsigned, uint32_t> values;
    uint32_t read(unsigned offset) { return values[offset]; }
    uint32_t read32(unsigned offset) { return read(offset); }
    void write(unsigned offset, uint32_t value) {
        writes.push_back({kind, offset, value});
        values[offset] = value;
    }
};
static Window smmu;
'''
    fixture += method(memory, 'bool FairladyGpuMemoryFault(') + '\n'
    fixture += '''
struct Port {
    Window gmu, gpu;
    FairladyGpuBootMemory gpuMemory = {};
    FairladyGmuBootReport boot = {};
    FairladyGmuBootReport *activeBoot = &boot;
    bool gxActive = false;
    Port() {
        gmu.kind = 1;
        gpuMemory.translation.attached = 1;
        gpuMemory.translation.context = 0x33000;
        gmu.values[0x1f81c * 4 - 0x37000] = 0x100;
    }
'''
    for marker in ('uint32_t gxPower()', 'bool gpuHealth()', 'bool configureGpu(',
                   'void finishGpuSecurity()', 'uint32_t read(unsigned word)', 'void write(unsigned word'):
        fixture += method(implementation, marker) + '\n'
    fixture += '};\nstruct LegacyPort { Window gmu, gpu, clocks;\n'
    for marker in ('uint32_t gxPower()', 'void write(unsigned word'):
        fixture += method(legacy, marker) + '\n'
    fixture += r'''
};
static Access expected(unsigned word, unsigned value) {
    return word >= 0xdc00 ? Access{1, word * 4 - 0x37000, value} : Access{0, word * 4, value};
}
int main() {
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
    assert(actual.configureGpu(status));
    std::vector<Access> expectedWrites;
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
    assert(sizeof(fairladyGpuRegisters) / sizeof(fairladyGpuRegisters[0]) == 191);
    writes.clear();
    actual.finishGpuSecurity();
    assert(writes == std::vector<Access>({
        expected(0x81c, 1U << 12), expected(fairladyGpuGmemProtect, 0x12000000), expected(0x81c, 0)}));
    writes.clear();
    for (const auto &operation : fairladyGpuRegisters) legacy.write(operation.word, operation.value);
    assert(writes.size() + dropped == 191);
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
    printf("PASS: actual adapter all191 configuration writes, GMEM protect, window boundaries, GX states, FSR format; old905c false gate and %u dropped writes reproduced\n", dropped);
}
'''
    file = target / 'actual-adapter.cpp'
    file.write_text(fixture)
    binary = target / 'actual-adapter'
    command = ['clang++', '-std=c++17', '-g', '-fsanitize=address,undefined',
               '-Wall', '-Wextra', '-Werror', '-I' + str(PATCHES),
               '-I' + str(CURRENT / 'build/fairlady/gpu'), str(file), '-o', str(binary)]
    subprocess.run(command, check=True)
    result = subprocess.check_output([str(binary)], text=True)
    print(result, end='')
    report = dict(actual_production_methods_compiled=True, gpu_register_writes=191,
                  gx_power_register_word=0x1f7e8, gx_status_uses_off_bits=True,
                  legacy_bcr_gate_false_rejection_reproduced=True,
                  legacy_high_gpu_writes_dropped_reproduced=True,
                  gmem_security_protect_write_reaches_mmio=True,
                  format_only_fsr_does_not_validate_far=True,
                  asan_ubsan_passed=True, output=result.strip(),
                  fixture_sha256=hashlib.sha256(fixture.encode()).hexdigest(),
                  hardware_tested=False)
    (CURRENT / 'analysis/gpu-adapter-test.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    main()
