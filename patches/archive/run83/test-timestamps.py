import ctypes
import hashlib
import json
from pathlib import Path
import runpy
import struct
import subprocess
import sys
import tempfile

from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM, UC_HOOK_CODE
from unicorn import arm64_const


DEVICE = Path(__file__).resolve().parents[2]
cache = runpy.run_path(str(DEVICE / 'out/run79-analysis/cache-extra.py'))
assert cache['read'](0x180000058, 16).hex() == '8f970452c9e33e88b114feb1864bc9e0'
sys.path.insert(0, str(DEVICE / 'out/linux-controller/kits/XnuPrelink'))
from native_prelink import backed_offset, macho
raw = (DEVICE / 'out/run83-prelink/kernel.prelinked.macho').read_bytes()
image = macho(raw)
values = [0, 0x869965bf, 0x123456789a, 0x1234567800000000, 5, 6, 7]


def user_setter(continuous_input):
    machine = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    for address, size in ((0x1af223000, 8192), (0x1af22d000, 4096)):
        machine.mem_map(address, size)
        machine.mem_write(address, cache['read'](address, size))
    machine.mem_map(0x1afb97000, 4096)
    arena, stack, stop = 0x50000000, 0x60000000, 0x70000000
    machine.mem_map(arena, 0x10000)
    machine.mem_map(stack, 4096)
    machine.mem_map(stop, 4096)
    types, timestamps = arena + 0x2000, arena + 0x3000
    machine.mem_write(arena + 0x928, struct.pack('<Q', 0x1af223864))
    machine.mem_write(arena + 0x664, struct.pack('<I', continuous_input))
    machine.mem_write(types, struct.pack('<7I', *range(1, 8)))
    machine.mem_write(timestamps, struct.pack('<7Q', *values))
    machine.reg_write(arm64_const.UC_ARM64_REG_X0, arena)
    machine.reg_write(arm64_const.UC_ARM64_REG_X1, types)
    machine.reg_write(arm64_const.UC_ARM64_REG_X2, timestamps)
    machine.reg_write(arm64_const.UC_ARM64_REG_X3, 7)
    machine.reg_write(arm64_const.UC_ARM64_REG_SP, stack + 0xf00)
    machine.reg_write(arm64_const.UC_ARM64_REG_LR, stop)
    calls = []

    def code(current, address, size, context):
        if address in (0x1af22d730, 0x1af22d73c):
            current.reg_write(arm64_const.UC_ARM64_REG_X0, 0)
        elif address == 0x1afb976d8:
            calls.append('continuous')
            current.reg_write(arm64_const.UC_ARM64_REG_X0, 1000000)
        elif address == 0x1afb976cc:
            calls.append('absolute')
            current.reg_write(arm64_const.UC_ARM64_REG_X0, 900000)
        else:
            return
        current.reg_write(arm64_const.UC_ARM64_REG_PC, current.reg_read(arm64_const.UC_ARM64_REG_LR))

    machine.hook_add(UC_HOOK_CODE, code)
    machine.emu_start(0x1af223fc4, stop, count=10000)
    assert machine.reg_read(arm64_const.UC_ARM64_REG_PC) == stop
    assert machine.reg_read(arm64_const.UC_ARM64_REG_X0) == 0
    request = bytes(machine.mem_read(arena + 0x18, 0x46c))
    expected = [value + (100000 if value and not continuous_input else 0) for value in values]
    assert list(struct.unpack('<7Q', request[:0x38])) == expected
    assert calls == ([] if continuous_input else ['continuous', 'absolute'] * 6)
    assert request[0x38:0x50] == bytes(0x18)
    return request, expected


def kernel_consumer(request, expected):
    machine = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    code_address = 0xfffffff00578f000
    offset = backed_offset(image['segments'], code_address, 4096, len(raw))
    machine.mem_map(code_address, 4096)
    machine.mem_write(code_address, raw[offset:offset + 4096])
    arena, stack = 0x50000000, 0x60000000
    machine.mem_map(arena, 0x10000)
    machine.mem_map(stack, 4096)
    context, incoming, state = arena, arena + 0x1000, arena + 0x2000
    machine.mem_write(context, struct.pack('<Q', state))
    machine.mem_write(context + 0x38, struct.pack('<Q', incoming))
    machine.mem_write(incoming, request)
    machine.mem_write(stack + 0x90, struct.pack('<Q', context))
    machine.mem_write(stack + 0xc0, struct.pack('<Q', arena + 0x4000))
    sentinel = 0x1122334455667788
    machine.mem_write(state + 0x2d8, struct.pack('<Q', sentinel))
    machine.reg_write(arm64_const.UC_ARM64_REG_SP, stack)
    machine.emu_start(0xfffffff00578f744, 0xfffffff00578f7bc, count=100)
    assert machine.reg_read(arm64_const.UC_ARM64_REG_PC) == 0xfffffff00578f7bc
    offsets = (0x2d0, 0x2e0, 0x2e8, 0x2f0, 0x2f8, 0x300, 0x308)
    observed = [struct.unpack('<Q', machine.mem_read(state + offset, 8))[0] for offset in offsets]
    assert observed == expected
    assert struct.unpack('<Q', machine.mem_read(state + 0x2d8, 8))[0] == sentinel
    return observed


fixture = '''#include "Ios16DisplayWire.h"
int translate(const void *input, size_t input_size, void *output, size_t output_size, uint32_t *unmapped)
{ return fairlady_swap16_translate(input, input_size, output, output_size, unmapped); }
'''
cases = []
with tempfile.TemporaryDirectory(prefix='fairlady-timestamp-') as temporary:
    library = Path(temporary) / 'wire.so'
    subprocess.run(['clang', '-x', 'c', '-std=c17', '-shared', '-fPIC', '-Wall', '-Wextra', '-Werror',
                    '-I', str(DEVICE / 'drivers/Display'), '-', '-o', str(library)], input=fixture, text=True, check=True)
    wire = ctypes.CDLL(str(library))
    wire.translate.argtypes = (ctypes.c_void_p, ctypes.c_size_t, ctypes.c_void_p, ctypes.c_size_t,
                              ctypes.POINTER(ctypes.c_uint32))
    wire.translate.restype = ctypes.c_int
    for continuous_input in (0, 1):
        request, expected = user_setter(continuous_input)
        incoming = ctypes.create_string_buffer(request, len(request))
        outgoing = ctypes.create_string_buffer(0x508)
        unmapped = ctypes.c_uint32(0)
        assert wire.translate(incoming, len(request), outgoing, 0x508, ctypes.byref(unmapped)) == 0
        assert unmapped.value == 0xffffffff
        assert outgoing.raw[:0x38] == request[:0x38]
        assert outgoing.raw[0x38:0x98] == bytes(0x60)
        observed = kernel_consumer(outgoing.raw, expected)
        cases.append({'continuous_input': continuous_input, 'original_setter_values': [hex(value) for value in expected],
                      'original_kernel_values': [hex(value) for value in observed]})
report = {
    'cache_uuid': '8f970452c9e33e88b114feb1864bc9e0', 'prelinked_sha256': hashlib.sha256(raw).hexdigest(),
    'original_userspace_setter_and_ingest_instructions_executed': True,
    'actual_source_translator_executed': True, 'original_kernel_timestamp_stores_executed': True,
    'no_second_clock_conversion_or_32bit_truncation': True, 'zero_and_kernel_owned_timestamp_retained': True,
    'clock_and_mutex_calls_stubbed_not_hardware': True, 'cases': cases, 'hardware_tested': False,
}
(DEVICE / 'out/run83-analysis/timestamp-validation.json').write_text(json.dumps(report, indent=2) + '\n')
print(json.dumps(report, indent=2))
