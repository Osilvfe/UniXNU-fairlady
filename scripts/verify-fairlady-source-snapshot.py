import hashlib
import json
from pathlib import Path
import runpy
import subprocess

from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM, UC_HOOK_CODE
from unicorn import arm64_const

from fairlady_layout import resolve_path


def verify(device, output, analysis, base):
    helper = runpy.run_path(str(device / 'drivers/BootProgress/Test/early-alignment.py'))
    raw = (output / 'kernel/kernel.macho').read_bytes()
    segments, symbols = helper['macho'](raw)
    machine = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    for address, size, offset, length in segments:
        if size:
            machine.mem_map(address, (size + 4095) & ~4095)
            machine.mem_write(address, raw[offset:offset + length])
    stack = 0x80000000
    machine.mem_map(stack, 0x10000)
    stop = stack + 0xf000
    current = {}

    def observe(emulator, address, size, context):
        if address == stop:
            emulator.emu_stop()
            return
        if address == symbols['_PE_parse_boot_argn']:
            pointer = emulator.reg_read(arm64_const.UC_ARM64_REG_X1)
            emulator.mem_write(pointer, current['mode'].to_bytes(4, 'little'))
            emulator.reg_write(arm64_const.UC_ARM64_REG_X0, 1)
            emulator.reg_write(arm64_const.UC_ARM64_REG_PC, emulator.reg_read(arm64_const.UC_ARM64_REG_X30))
            return
        assert current['start'] <= address < current['end'], f'unexpected transport call: {address:#x}'

    machine.hook_add(UC_HOOK_CODE, observe)
    cached, = [value for name, value in symbols.items() if name.endswith('storeModeEvE6cached')]
    names = ('_native_ufs_store_write', '_native_ufs_store_sync', '_native_ufs_log_write',
             '_native_ufs_log_sync', '_native_ufs_export_write', '_native_ufs_export_blocks', '_native_ufs_log_open')
    for name in names:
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
    for record_name, field in (('source-build.json', 'source_sha256'), ('reused-link-inputs.json', None)):
        record = json.loads((analysis / record_name).read_text())
        for name, expected in (record[field] if field else record).items():
            with resolve_path(name).open('rb') as stream:
                assert hashlib.file_digest(stream, 'sha256').hexdigest() == expected, name
    patch = device / 'patches/archive/run88/read-only-store.patch'
    subprocess.run(['git', 'apply', '--recount', '--reverse', '--check',
                    '--directory=' + str((output / 'ufs-source').relative_to(device)), str(patch)],
                   cwd=device, check=True)
    old = base / 'build/native-ufs/libNativeUfs.a'
    new = output / 'native-ufs/libNativeUfs.a'
    abi = runpy.run_path(str(device / 'out/linux-controller/scripts/build-arm-platform.py'))
    assert abi['vtable_methods'](old.with_name('NativeUfs.o'), '__ZTV14NativeUfsBlock', 190) == abi['vtable_methods'](
        output / 'native-ufs/NativeUfs.o', '__ZTV14NativeUfsBlock', 190)
    members = subprocess.check_output(['llvm-ar', 't', str(new)], text=True).splitlines()
    assert len(members) == len(set(members)) == 2
    for member in members:
        before = subprocess.check_output(['llvm-ar', 'p', str(old), member])
        after = subprocess.check_output(['llvm-ar', 'p', str(new), member])
        assert (before != after) if member == 'NativeUfs.o' else (before == after)
    for name in ('_native_verified_block_root_authorized', '_native_verified_block_manifest_sha384',
                 '_native_verified_block_volume_device', '_fairlady_store_probe_run', '_fairlady_store_probe_readonly_build'):
        assert name in symbols
    imports = subprocess.check_output(['llvm-nm', '-u', str(output / 'boot-progress/BootProgress.o')], text=True)
    assert not any(name in imports for name in ('_memset', '_memcpy', '_bzero', 'stack_chk', 'chkstk'))
    before = json.loads(resolve_path('out/run87-prelink/kernel.prelinked.json').read_text())
    after = json.loads(resolve_path('out/run92-prelink/kernel.prelinked.json').read_text())
    for name in ('components', 'early_security_initializers', 'original_executable_sha256'):
        assert before[name] == after[name]
    report = dict(actual_linked_arm64_write_and_sync_refusals_executed=True, mode_controls=[0, 1, 2, 99],
                  no_transport_calls_from_write_exports=True, source_and_reused_input_hashes_match=True,
                  source_patch_reverse_check=True, original_storage_bindings_unchanged=True,
                  unchanged_28_prelinked_components=True, original_storage_vtable_slots_unchanged=190,
                  no_early_console_runtime_helpers=True, relocated_inputs_verified=True, hardware_tested=False)
    (analysis / 'source-validation.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))
