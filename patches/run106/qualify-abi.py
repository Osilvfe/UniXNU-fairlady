import json
from pathlib import Path
import runpy
import struct

from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM, UC_HOOK_CODE
from unicorn import arm64_const


DEVICE = Path(__file__).resolve().parents[2]
ANALYSIS = DEVICE / 'out/current/run106/analysis'
CACHE = DEVICE / 'out/current/run93/analysis/cache-21H461'
helper = runpy.run_path(str(DEVICE / 'patches/run93/analyze-hardware.py'))
main = (CACHE / 'dyld_shared_cache_arm64').read_bytes()
inputs = {'main': helper['qualify'](main, 'dyld_shared_cache_arm64')}
array, count = struct.unpack_from('<II', main, 392)
uuids = {}
for index in range(count):
    uuid, _, suffix = struct.unpack_from('<16sQ32s', main, array + index * 56)
    uuids[suffix.rstrip(b'\0').decode()] = uuid.hex()
records = []
functions = (
    ('.05', '_aks_get_lock_state', 0x18fe4610c, 7, 0x18fe45aec, 0x19488bc24),
    ('.11', '_aks_get_device_state', 0x1a330b390, 17, 0x1a33036b0, 0x1a679d480),
    ('.11', '_aks_get_extended_device_state', 0x1a330b4c0, 35, 0x1a33036b0, 0x1a679d480))
for suffix in ('.05', '.11'):
    name = 'dyld_shared_cache_arm64' + suffix
    raw = (ANALYSIS / 'native17/System/Library/Caches/com.apple.dyld' / name).read_bytes()
    helper['EXPECTED'][name] = (uuids[suffix], None)
    inputs[name] = helper['qualify'](raw, name)
    mapping, _ = struct.unpack_from('<II', raw, 16)
    start, size, file_offset = struct.unpack_from('<3Q', raw, mapping)
    for selected_suffix, symbol, entry, selector, connection, dispatch in functions:
        if suffix != selected_suffix:
            continue
        for connected in (False, True):
            machine = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
            code_start = entry & ~4095
            machine.mem_map(code_start, 8192)
            machine.mem_write(code_start, raw[file_offset + code_start - start:file_offset + code_start - start + 8192])
            stack = 0x80000000
            machine.mem_map(stack, 0x20000)
            stop = stack + 0x1f000
            canary = 0x1eb62b000
            machine.mem_map(canary, 4096)
            machine.mem_write(canary + 0xf98, struct.pack('<Q', canary + 0x800))
            for page in {connection & ~4095, dispatch & ~4095, 0x1a679d9b4 & ~4095}:
                if not code_start <= page < code_start + 8192:
                    machine.mem_map(page, 4096)
            machine.reg_write(arm64_const.UC_ARM64_REG_SP, stack + 0x1e000)
            machine.reg_write(arm64_const.UC_ARM64_REG_X30, stop)
            machine.reg_write(arm64_const.UC_ARM64_REG_X1, stack + 0x100)
            observed = []

            def register(number):
                return machine.reg_read(getattr(arm64_const, 'UC_ARM64_REG_X' + str(number)))

            def observe(emulator, address, length, context):
                if address == stop:
                    emulator.emu_stop()
                elif address == 0x1a330b3bc:
                    emulator.reg_write(arm64_const.UC_ARM64_REG_PC, address + 4)
                elif address in (connection, dispatch, 0x1a679d9b4):
                    result = 0
                    if address == connection:
                        result = 19 if connected else 0
                    elif address == dispatch:
                        assert register(1) == selector and register(3) == 1
                        if selector == 7:
                            assert struct.unpack('<I', emulator.mem_read(register(7), 4))[0] == 1
                            emulator.mem_write(register(6), struct.pack('<Q', 4))
                        else:
                            assert register(6) == register(7) == 0
                            pointer, size_pointer = struct.unpack(
                                '<QQ', emulator.mem_read(emulator.reg_read(arm64_const.UC_ARM64_REG_SP), 16))
                            assert pointer and struct.unpack('<Q', emulator.mem_read(size_pointer, 8))[0] == 4096
                            result = 0xe00002c7
                        observed.append(selector)
                    emulator.reg_write(arm64_const.UC_ARM64_REG_X0, result)
                    emulator.reg_write(arm64_const.UC_ARM64_REG_PC, register(30))

            machine.hook_add(UC_HOOK_CODE, observe)
            machine.emu_start(entry, stop, count=1000)
            assert machine.reg_read(arm64_const.UC_ARM64_REG_PC) == stop
            result = register(0) & 0xffffffff
            expected = (0 if selector == 7 else 0xe00002c7) if connected else 0xe00002bc
            assert result == expected and observed == ([selector] if connected else [])
            records.append(dict(symbol=symbol, address=hex(entry), selector=selector,
                                connected_fixture=connected, returned_hex=hex(result), actual_arm64_executed=True))
report = dict(build='21H461', original_cache_pages_verified=True, inputs=inputs, wrappers=records,
              query_selectors_and_argument_shapes_match=True, absent_connection_is_error_not_no_passcode=True,
              original_code_unmodified=True, upper_ui_root_cause_proven=False, hardware_tested=False)
(ANALYSIS / 'native17-aks-abi.json').write_text(json.dumps(report, indent=2) + '\n')
print('PASS: original 21H461 ARM64 queries 7/17/35, scalar/structure layouts and missing-connection errors')
