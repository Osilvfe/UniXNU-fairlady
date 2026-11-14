import hashlib
import json
from pathlib import Path
import runpy
import subprocess

from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM, UC_HOOK_CODE
from unicorn import arm64_const


DEVICE = Path(__file__).resolve().parents[2]
ANALYSIS = DEVICE / 'out/run90-analysis'
OUTPUT = DEVICE / 'out/run90-build/fairlady'
digest = lambda path: hashlib.sha256(path.read_bytes()).hexdigest()
build = json.loads((ANALYSIS / 'source-build.json').read_text())
for phase in ('ufs', 'ram', 'console', 'kern-exec'):
    arguments = json.loads((ANALYSIS / (phase + '-compile-command.json')).read_text())
    assert '-DXNU_FAIRLADY_PERSIST_DATA=1' in arguments
    assert not any(value in arguments for value in ('-DXNU_FAIRLADY_STORE_PROBE=1', '-DXNU_FAIRLADY_STORE_SCAN=1'))
for name, expected in build['source_sha256'].items():
    assert digest(DEVICE / name) == expected, name
for name, expected in json.loads((ANALYSIS / 'reused-link-inputs.json').read_text()).items():
    assert digest(Path(name)) == expected, name
for source, patch in (('ufs-source', 'ufs-persistent.patch'), ('ram-source', 'ram-dense-persistent.patch'),
                      ('xnu-source/bsd/kern', 'kern-exec-persistent.patch')):
    subprocess.run(['git', 'apply', '--recount', '--reverse', '--check',
                    '--directory=' + str((OUTPUT / source).relative_to(DEVICE)),
                    'patches/run90/' + patch], cwd=DEVICE, check=True)
abi = runpy.run_path(str(DEVICE / 'out/linux-controller/scripts/build-arm-platform.py'))
for name, runtime in (('native-ufs', 'NativeUfs'), ('ram-block', 'NativeRamBlock')):
    old = DEVICE / 'out/run69-build/fairlady/tree/build' / name
    new = OUTPUT / name
    vtable = '__ZTV14NativeUfsBlock' if name == 'native-ufs' else '__ZTV14NativeRamBlock'
    assert abi['vtable_methods'](old / (runtime + '.o'), vtable, 190) == abi['vtable_methods'](
        new / (runtime + '.o'), vtable, 190)
    archive = 'libNativeUfs.a' if name == 'native-ufs' else 'libRamBlock.a'
    members = subprocess.check_output(['llvm-ar', 't', str(new / archive)], text=True).splitlines()
    assert members == subprocess.check_output(['llvm-ar', 't', str(old / archive)], text=True).splitlines()
    assert len(members) == len(set(members))
    for member in members:
        if member == runtime + '.o': continue
        assert subprocess.check_output(['llvm-ar', 'p', str(old / archive), member]) == subprocess.check_output(
            ['llvm-ar', 'p', str(new / archive), member])
imports = subprocess.check_output(['llvm-nm', '-u', str(OUTPUT / 'boot-progress/BootProgress.o')], text=True)
assert not any(name in imports for name in ('_memset', '_memcpy', '_bzero', 'stack_chk', 'chkstk'))
before = json.loads((DEVICE / 'out/run89-prelink/kernel.prelinked.json').read_text())
after = json.loads((DEVICE / 'out/run90-prelink/kernel.prelinked.json').read_text())
for name in ('components', 'early_security_initializers', 'original_executable_sha256'):
    assert before[name] == after[name]
helper = runpy.run_path(str(DEVICE / 'drivers/BootProgress/Test/early-alignment.py'))
raw = (OUTPUT / 'kernel/kernel.macho').read_bytes()
segments, symbols = helper['macho'](raw)
for name in ('_native_verified_block_root_authorized', '_native_verified_block_manifest_sha384',
             '_native_fairlady_store_enable', '_fairlady_persistent_data_build',
             '_native_owner_persistent_init', '_native_owner_persistent_error'):
    assert name in symbols
assert '_fairlady_store_probe_run' not in symbols
machine = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
for address, size, offset, length in segments:
    if size:
        machine.mem_map(address, (size + 4095) & ~4095)
        machine.mem_write(address, raw[offset:offset + length])
stack, stop = 0x80000000, 0x8000f000
machine.mem_map(stack, 0x10000)
current = {}


def observe(emulator, address, size, context):
    if address == stop:
        emulator.emu_stop()
    elif address == symbols['_PE_parse_boot_argn']:
        pointer = emulator.reg_read(arm64_const.UC_ARM64_REG_X1)
        emulator.mem_write(pointer, current['mode'].to_bytes(4, 'little'))
        emulator.reg_write(arm64_const.UC_ARM64_REG_X0, 1)
        emulator.reg_write(arm64_const.UC_ARM64_REG_PC, emulator.reg_read(arm64_const.UC_ARM64_REG_X30))
    else:
        assert current['start'] <= address < current['end'], f'unexpected transport/helper call: {address:#x}'


machine.hook_add(UC_HOOK_CODE, observe)
cached, = [value for name, value in symbols.items() if name.endswith('storeModeEvE6cached')]
for name in ('_native_ufs_store_write', '_native_ufs_store_sync', '_native_ufs_log_write',
             '_native_ufs_log_sync', '_native_ufs_export_write', '_native_ufs_export_blocks', '_native_ufs_log_open',
             '_native_fairlady_store_enable'):
    start = symbols[name]
    end = min(value for value in symbols.values() if value > start)
    for mode in (0, 1, 2, 99):
        machine.mem_write(cached, b'\xff' * 4)
        current.update(start=start, end=end, mode=mode)
        for register in range(8):
            machine.reg_write(getattr(arm64_const, f'UC_ARM64_REG_X{register}'), 0)
        machine.reg_write(arm64_const.UC_ARM64_REG_SP, stack + 0xe000)
        machine.reg_write(arm64_const.UC_ARM64_REG_X30, stop)
        machine.emu_start(start, stop, count=1000)
        assert machine.reg_read(arm64_const.UC_ARM64_REG_PC) == stop
        assert machine.reg_read(arm64_const.UC_ARM64_REG_X0) == 0
report = dict(source_and_reused_input_hashes_match=True, three_source_patches_reverse_check=True,
              both_190_slot_storage_vtables_and_bindings_unchanged=True, unchanged_28_prelinked_components=True,
              no_early_console_runtime_helpers=True, actual_arm64_pre_enable_refusals=True,
              no_transport_calls_before_enable=True, modes=[0, 1, 2, 99], hardware_tested=False)
(ANALYSIS / 'source-validation.json').write_text(json.dumps(report, indent=2) + '\n')
print('Run90 source/ABI/ARM64 pre-enable gate verification passed')
