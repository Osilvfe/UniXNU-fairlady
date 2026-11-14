import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
CURRENT = DEVICE / 'out/current/run156'
ANALYSIS = CURRENT / 'analysis'


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main(preflight=False):
    os.environ.update(json.loads((DEVICE / 'out/build-support/run92/environment.json').read_text()))
    directory = ANALYSIS / 'nc-memory-assembly'
    directory.mkdir(parents=True, exist_ok=True)
    recipe = ANALYSIS / 'gmu-memory-compile-command.json'
    if preflight:
        recipe = DEVICE / 'out/current/run133/analysis/gmu-memory-compile-command.json'
    arguments = json.loads(recipe.read_text())
    working = DEVICE / 'out/build-support/xnu-sdk/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/iokit/DEVELOPMENT'
    fixture = directory / 'nc-access.cpp'
    fixture.write_text('#include "' + str(PATCHES / 'GmuHfiPrepare.h') + '"\n' + '''
extern "C" bool nc_zero(void *buffer, size_t bytes) { return gmuZeroHostMemory(buffer, bytes); }
extern "C" bool nc_copy(void *buffer, const uint8_t *source, size_t bytes) { return gmuCopyHostMemory(buffer, source, bytes); }
extern "C" bool nc_hfi(void *buffer, size_t bytes, uint32_t address) { return gmuInitializeHfi(buffer, bytes, address); }
extern "C" bool nc_boot(uint8_t *buffer, size_t bytes, const FairladyGmuHfiLayout &layout) { return gmuInitializeBootMemory(buffer, bytes, layout); }
extern "C" bool nc_ddr(const uint8_t *image, size_t bytes, const FairladyGmuMemoryPlan &plan, uint8_t *arena, size_t capacity) { return gmuCopyDdr(image, bytes, plan, arena, capacity); }
''')

    def compile_source(source, output, llvm=False):
        command = list(arguments)
        command[command.index('-xc++') + 1] = str(source)
        command[command.index('-o') + 1] = str(output)
        if llvm:
            command.remove('-c')
            command += ['-S', '-emit-llvm']
        subprocess.run(command, cwd=working, check=True)

    object_file = directory / 'nc-access.o'
    fixture_ir = directory / 'nc-access.ll'
    compile_source(fixture, object_file)
    compile_source(fixture, fixture_ir, True)
    disassembly = subprocess.check_output(['llvm-objdump', '--macho', '--disassemble', str(object_file)], text=True)
    (directory / 'nc-access-disassembly.txt').write_text(disassembly)
    ir = fixture_ir.read_text()
    bulk = r'\b(?:bzero|memset|memcpy|memcmp|memmove)\b|llvm\.(?:memcpy|memset|memmove)'
    assert not re.search(bulk, ir), 'NC helpers compiled to a generic bulk operation'
    assert not re.search(r'\bdc\s+zva\b', disassembly, re.I)
    widths = re.findall(r'(?:load|store) volatile i(\d+)\b', ir)
    assert widths and set(widths) == {'32'}, set(widths)
    assert re.search(r'load volatile i32', ir) and re.search(r'store volatile i32', ir)
    assert not re.search(r'(?:load|store) volatile <', ir)
    assert not re.search(r'\b(?:q|v)\d+\b', disassembly), 'Unexpected SIMD register in NC helper fixture'

    actual_source = PATCHES / 'GmuMemory.cpp' if preflight else CURRENT / 'build/fairlady/gpu/GmuMemory.cpp'
    actual_ir = directory / 'actual-memory.ll'
    compile_source(actual_source, actual_ir, True)
    actual = actual_ir.read_text()
    bodies = dict(re.findall(r'^define [^\n]*@([^\s(]+)[^\n]*\{\n(.*?)^\}', actual, re.M | re.S))
    checked = []
    for name in ('gmuInitializeHfi', 'gmuInitializeBootMemory'):
        matches = [body for symbol, body in bodies.items() if name in symbol]
        assert matches, name
        for body in matches:
            assert not re.search(bulk, body), name
            assert 'store volatile i32' in body, name
        checked.append(name)
    assert 'load volatile i32' in actual and 'store volatile i32' in actual
    for name in ('GmuHostMemory.h', 'GmuMemoryPlan.h', 'GmuHfiPrepare.h'):
        assert not re.search(r'\b(?:__builtin_)?(?:memcpy|memset|memcmp|bzero)\s*\(', (PATCHES / name).read_text()), name

    old_kernel = DEVICE / 'out/current/run133/build/fairlady/kernel/kernel.macho'
    abort = subprocess.check_output(['llvm-objdump', '--disassemble',
        '--start-address=0xfffffff00c0e6360', '--stop-address=0xfffffff00c0e63e0', str(old_kernel)], text=True)
    caller = subprocess.check_output(['llvm-objdump', '--disassemble',
        '--start-address=0xfffffff00c0cb550', '--stop-address=0xfffffff00c0cb568', str(old_kernel)], text=True)
    assert re.search(r'fffffff00c0e63a4:.*\bdc\s+zva,\s*x3', abort)
    assert re.search(r'fffffff00c0cb55c:.*\bbl\s+.*<_bzero>', caller)
    (directory / 'run133-panic-disassembly.txt').write_text(abort + '\n' + caller)
    actual_object_sha256 = None
    if not preflight:
        actual_object = CURRENT / 'build/fairlady/gpu/GmuMemory.o'
        machine = subprocess.check_output(['llvm-objdump', '--disassemble', str(actual_object)], text=True)
        assert not re.search(r'\bdc\s+zva\b', machine, re.I)
        (directory / 'actual-memory-disassembly.txt').write_text(machine)
        actual_object_sha256 = digest(actual_object)
    report = dict(run133_pc='fffffff00c0e63a4', run133_instruction='dc zva, x3',
        run133_lr='fffffff00c0cb560', run133_caller='allocate -> bzero',
        run133_arena_bytes=0xa7000, run133_exact_abort_instruction_confirmed=True,
        target='arm64-apple-ios17.0', production_compile_flags_used=True,
        fixture_volatile_access_widths=sorted(set(widths)),
        nc_helpers_generic_bulk_calls=False, nc_helpers_dc_zva=False, nc_helpers_simd_registers=False,
        actual_memory_ir_checked_functions=checked, actual_memory_ir_sha256=digest(actual_ir),
        actual_memory_object_sha256=actual_object_sha256,
        fixture_object_sha256=digest(object_file), fixture_ir_sha256=digest(fixture_ir),
        allocator_uncached_branch_host_test_required=True, preflight=preflight, hardware_tested=False)
    target = ANALYSIS / ('nc-memory-preflight.json' if preflight else 'nc-memory-assembly.json')
    target.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main(preflight='--preflight' in sys.argv)
