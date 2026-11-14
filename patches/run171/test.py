import hashlib
import json
import os
from pathlib import Path
import re
import runpy
import subprocess

from unicorn import Uc, UC_ARCH_ARM64, UC_HOOK_CODE, UC_HOOK_MEM_WRITE, UC_MODE_ARM
from unicorn.arm64_const import UC_ARM64_REG_LR, UC_ARM64_REG_PC, UC_ARM64_REG_SP, UC_ARM64_REG_X0, UC_ARM64_REG_X1


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
ANALYSIS = DEVICE / 'out/current/run171/analysis'
PREVIOUS = DEVICE / 'out/current/run170'


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def run(arguments):
    result = subprocess.run(arguments, capture_output=True, text=True, timeout=120)
    if result.returncode:
        print(result.stdout + result.stderr)
        result.check_returncode()
    return dict(command=arguments, stdout=result.stdout, stderr=result.stderr)


def instructions():
    method = runpy.run_path(str(DEVICE / 'patches/run169/gpu-adapter-test.py'))['method']
    window = method((PATCHES / 'GmuMemory.cpp').read_text(), 'struct SmmuWindow')
    source = ANALYSIS / 'mmio-instructions.cpp'
    source.write_text('''#include "GpuSecurePlatform.h"
struct Window {
    uintptr_t base;
    uint32_t read32(size_t) { return 0; }
    uint64_t read64(size_t) { return 0; }
};
''' + window + ''';
extern "C" void zero32(uintptr_t address) { gpuMmioWrite32(address, 0); }
extern "C" void zero64(uintptr_t address) { gpuMmioWrite64(address, 0); }
extern "C" void write32(uintptr_t address, uint32_t value) { gpuMmioWrite32(address, value); }
extern "C" void write64(uintptr_t address, uint64_t value) { gpuMmioWrite64(address, value); }
extern "C" void secure32(uintptr_t address) { secureWrite32(address, 0); }
extern "C" void secure64(uintptr_t address) { secureWrite64(address, 0); }
extern "C" void context32(uintptr_t address) { SmmuWindow port = {}; port.base = address; port.write32(0x618, 0); }
extern "C" void context64(uintptr_t address) { SmmuWindow port = {}; port.base = address; port.write64(0x28, 0); }
extern "C" void tbu32(uintptr_t address) { SmmuWindow port = {}; port.tbu.base = address; port.tbuWrite32(0x410, 0); }
extern "C" void tbu64(uintptr_t address) { SmmuWindow port = {}; port.tbu.base = address; port.tbuWrite64(0x448, 0); }
extern "C" void old32(uintptr_t address) { *reinterpret_cast<volatile uint32_t *>(address) = 0; __asm__ volatile("dsb sy" ::: "memory"); }
extern "C" void old64(uintptr_t address) { *reinterpret_cast<volatile uint64_t *>(address) = 0; __asm__ volatile("dsb sy" ::: "memory"); }
''')
    checks, old_counterexamples = [], []
    for optimization in ('-O0', '-O2', '-Os'):
        target = source.with_suffix('.' + optimization[1:] + '.elf')
        run(['clang++', '--target=aarch64-none-elf', optimization, '-ffreestanding', '-nostdinc++', '-fno-stack-protector',
             '-I' + str(PATCHES), str(source), '-fuse-ld=lld', '-nostdlib',
             '-Wl,--image-base=0', '-Wl,-Ttext=0x10000', '-Wl,-e,zero32', '-o', str(target)])
        encoded = subprocess.check_output(['llvm-objdump', '-d', str(target)], text=True)
        target.with_suffix('.disassembly.txt').write_text(encoded)
        binary = target.with_suffix('.text.bin')
        run(['llvm-objcopy', '-O', 'binary', '--only-section=.text', str(target), str(binary)])
        symbols = {}
        for line in subprocess.check_output(['llvm-nm', '--defined-only', str(target)], text=True).splitlines():
            fields = line.split()
            if len(fields) == 3:
                symbols[fields[2]] = int(fields[0], 16)
        for name, width, values, offset in (
                ('zero32', 4, [0], 0), ('zero64', 8, [0], 0),
                ('write32', 4, [0, 1, 0xffffffff, 0x80000000], 0),
                ('write64', 8, [0, 1, 0xffffffffffffffff, 0x100000000, 0x123456789abcdef], 0),
                ('secure32', 4, [0], 0), ('secure64', 8, [0], 0),
                ('context32', 4, [0], 0x618), ('context64', 8, [0], 0x28),
                ('tbu32', 4, [0], 0x410), ('tbu64', 8, [0], 0x448),
                ('old32', 4, [0], 0), ('old64', 8, [0], 0)):
            for address in (0x3da0000, 0x10003da0000):
                for value in values:
                    machine = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
                    machine.mem_map(0x10000, 0x10000)
                    machine.mem_write(0x10000, binary.read_bytes())
                    machine.mem_map(0x30000, 0x1000)
                    machine.mem_map(0x40000, 0x10000)
                    machine.mem_map(address, 0x1000)
                    machine.reg_write(UC_ARM64_REG_SP, 0x4fff0)
                    machine.reg_write(UC_ARM64_REG_LR, 0x30000)
                    machine.reg_write(UC_ARM64_REG_X0, address)
                    machine.reg_write(UC_ARM64_REG_X1, value)
                    writes, barriers = [], []

                    def store(emulator, access, location, size, data, unused):
                        if address <= location < address + 0x1000:
                            instruction = int.from_bytes(emulator.mem_read(emulator.reg_read(UC_ARM64_REG_PC), 4), 'little')
                            writes.append((location, size, data & ((1 << (8 * size)) - 1), instruction & 31))

                    def instruction(emulator, location, size, unused):
                        if bytes(emulator.mem_read(location, 4)) == bytes.fromhex('9f3f03d5'):
                            barriers.append(location)

                    machine.hook_add(UC_HOOK_MEM_WRITE, store)
                    machine.hook_add(UC_HOOK_CODE, instruction)
                    machine.emu_start(symbols[name], 0x30000, count=500)
                    assert machine.reg_read(UC_ARM64_REG_PC) == 0x30000
                    assert len(writes) == len(barriers) == 1
                    assert writes[0][:3] == (address + offset, width, value)
                    register = writes[0][3]
                    if name.startswith('old'):
                        if optimization != '-O0':
                            assert register == 31
                            old_counterexamples.append(dict(optimization=optimization, function=name, register=register))
                    else:
                        assert register != 31, (optimization, name)
                        checks.append(dict(optimization=optimization, function=name, width=width,
                                           address=hex(address + offset), value=hex(value), register=register))
    vendor = DEVICE / 'patches/run161/reference/arm-smmu.c'
    assert 'using r31 (i.e. XZR/WZR) as the source register' in vendor.read_text()
    old_objects = {}
    for name in ('GmuMemory.o', 'GpuSecureMemory.o'):
        path = PREVIOUS / 'build/fairlady/gpu' / name
        encoded = subprocess.check_output(['llvm-objdump', '--macho', '-d', str(path)], text=True)
        assert re.search(r'str\s+wzr, \[x\d+, #0x618\]', encoded)
        assert re.search(r'str\s+xzr, \[x\d+, #0x448\]', encoded)
        (ANALYSIS / ('run170-' + name + '.disassembly.txt')).write_text(encoded)
        old_objects[name] = digest(path)
    return dict(actual_instruction_cases=len(checks), zero_source_register_counterexamples=len(old_counterexamples),
                cases=checks, previous_actual_objects_with_r31=old_objects,
                exact_values_width_addresses_and_dsb_verified=True,
                actual_smmu_window_and_secure_platform_exercised=True,
                reference_path=str(vendor.relative_to(DEVICE)), reference_sha256=digest(vendor),
                scope='Unicorn instruction execution against emulated RAM/MMIO, not hypervisor or GPU hardware')


def main():
    os.environ.setdefault('TMPDIR', str(DEVICE / 'out'))
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    tests = instructions()
    prior = json.loads((PREVIOUS / 'analysis/cp-tests.json').read_text())
    regressions = {}
    for name in ('actual_fault_probe', 'actual_transfer_observer', 'actual_async_fault_probe',
                 'actual_queue_work_regression', 'secure_start', 'zap_plan', 'cp_execution_sequence'):
        regressions[name] = run(prior[name]['command'])
    regressions['memory'] = run(prior['actual_memory_host_gate']['command'])
    regressions['adapter'] = run([str(DEVICE / 'out/current/run169/analysis/gpu-adapter/actual-adapter')])
    regressions['publication'] = run([str(PREVIOUS / 'analysis/publication-test')])
    secure = [run(entry['command']) for entry in prior['secure_regressions']]
    zap = [run(entry['command']) for entry in prior['zap_scenarios']]
    build = json.loads((PREVIOUS / 'analysis/source-build.json').read_text())
    for name, expected in build['source_sha256'].items():
        assert digest(DEVICE / name) == expected, name
    report = dict(mmio_instructions=tests, frozen_regressions=regressions,
                  secure_scenarios=secure, zap_scenarios=zap,
                  previous_source_hashes_verified=True, hardware_tested=False,
                  crash_root_cause_proven=False, gpu_execution_qualified=False)
    (ANALYSIS / 'cp-tests.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(dict(instruction_cases=tests['actual_instruction_cases'],
                          previous_object_r31_reproduced=True,
                          frozen_regressions=len(regressions) + len(secure) + len(zap),
                          hardware_tested=False)))
    return report


if __name__ == '__main__':
    main()
