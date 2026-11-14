import hashlib
import json
from pathlib import Path
import struct
import sys

from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM, UC_HOOK_CODE
from unicorn import arm64_const


DEVICE = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(DEVICE / 'out/linux-controller/kits/XnuPrelink'))
from native_prelink import backed_offset, exports, macho


path = DEVICE / 'out/current/run103/prelink/kernel.prelinked.macho'
raw = path.read_bytes()
image = macho(raw)


def read(address, size):
    offset = backed_offset(image['segments'], address, size, len(raw))
    return raw[offset:offset + size]


vtable = struct.unpack('<Q', read(0xfffffff005f33de8, 8))[0]
generic = struct.unpack('<Q', read(vtable + 0x550, 8))[0]
assert '__ZN12IOUserClient14externalMethodEjP25IOExternalMethodArgumentsP24IOExternalMethodDispatchP8OSObjectPv' in exports(raw, image)[generic]
assert struct.unpack('<Q4I', read(0xfffffff005f354c0 + 5 * 24, 24))[1:] == (0, 0x508, 0, 0)
assert struct.unpack('<Q4I', read(0xfffffff005f354c0 + 74 * 24, 24))[1:] == (1, 0, 2, 64)


def execute(selector, input_size=0, output_count=0):
    machine = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    for segment in image['segments']:
        if segment['size']:
            machine.mem_map(segment['va'], (segment['size'] + 4095) & ~4095)
            machine.mem_write(segment['va'], raw[segment['fileoff']:segment['fileoff'] + segment['filesize']])
    arena, stack, stop = 0x50000000, 0x60000000, 0x70000000
    machine.mem_map(arena, 0x10000)
    machine.mem_map(stack, 0x10000)
    machine.mem_map(stop, 4096)
    client, provider, table, arguments = arena, arena + 0x1000, arena + 0x2000, arena + 0x3000
    incoming, scalar, key = arena + 0x4000, arena + 0x5000, arena + 0x6000
    machine.mem_write(client + 0xd8, struct.pack('<Q', provider))
    machine.mem_write(provider, struct.pack('<Q', table))
    machine.mem_write(table + 182 * 8, struct.pack('<Q', 0xfffffff00579fb3c))
    machine.mem_write(table + 178 * 8, struct.pack('<Q', stop + 0x100))
    machine.mem_write(table + 213 * 8, struct.pack('<Q', stop + 0x200))
    request = bytearray(0x508)
    struct.pack_into('<I', request, 0x98, 7)
    struct.pack_into('<I', request, 0x9c, 19)
    struct.pack_into('<I', request, 0x14c, 1)
    machine.mem_write(incoming, bytes(request))
    fields = bytearray(256)
    struct.pack_into('<I', fields, 4, selector)
    struct.pack_into('<QI', fields, 32, scalar, 1 if selector == 74 else 0)
    struct.pack_into('<QI', fields, 48, incoming, input_size)
    struct.pack_into('<QI', fields, 72, scalar + 16, output_count)
    struct.pack_into('<QI', fields, 88, key, 64 if selector == 74 else 0)
    machine.mem_write(arguments, bytes(fields))
    machine.reg_write(arm64_const.UC_ARM64_REG_SP, stack + 0xf000)
    machine.reg_write(arm64_const.UC_ARM64_REG_X0, client)
    machine.reg_write(arm64_const.UC_ARM64_REG_X1, selector)
    machine.reg_write(arm64_const.UC_ARM64_REG_X2, arguments)
    machine.reg_write(arm64_const.UC_ARM64_REG_LR, stop)
    machine.reg_write(arm64_const.UC_ARM64_REG_CPACR_EL1, 3 << 20)
    observed = []

    def code(current, address, size, context):
        if address == stop + 0x100:
            pointer = current.reg_read(arm64_const.UC_ARM64_REG_X1)
            submitted = bytes(current.mem_read(pointer, 0x508))
            assert struct.unpack_from('<I', submitted, 0x98)[0] == 7
            assert struct.unpack_from('<I', submitted, 0x9c)[0] == 19
            assert struct.unpack_from('<I', submitted, 0x14c)[0] == 1
            observed.append('original_swap_provider_reached')
            current.reg_write(arm64_const.UC_ARM64_REG_X0, 0xe00002d5)
            current.reg_write(arm64_const.UC_ARM64_REG_PC, current.reg_read(arm64_const.UC_ARM64_REG_LR))
        elif address == stop + 0x200:
            for register in (arm64_const.UC_ARM64_REG_X2, arm64_const.UC_ARM64_REG_X4):
                current.mem_write(current.reg_read(register), bytes(4))
            current.mem_write(current.reg_read(arm64_const.UC_ARM64_REG_X3), bytes(64))
            observed.append('original_frame_info_provider_reached')
            current.reg_write(arm64_const.UC_ARM64_REG_X0, 0xe00002c7)
            current.reg_write(arm64_const.UC_ARM64_REG_PC, current.reg_read(arm64_const.UC_ARM64_REG_LR))

    machine.hook_add(UC_HOOK_CODE, code)
    machine.emu_start(0xfffffff005778d40, stop, count=100000)
    assert machine.reg_read(arm64_const.UC_ARM64_REG_PC) == stop
    return {'result': hex(machine.reg_read(arm64_const.UC_ARM64_REG_X0) & 0xffffffff), 'observed': observed}


cases = {
    'ios16_swap_unadapted': execute(5, 0x46c),
    'ios17_swap_shape': execute(5, 0x508),
    'ios16_frame_info_unadapted': execute(74, output_count=1),
    'ios17_frame_info_shape': execute(74, output_count=2),
}
assert cases['ios16_swap_unadapted'] == {'result': '0xe00002c2', 'observed': []}
assert cases['ios17_swap_shape'] == {'result': '0xe00002d5', 'observed': ['original_swap_provider_reached']}
assert cases['ios16_frame_info_unadapted'] == {'result': '0xe00002c2', 'observed': []}
assert cases['ios17_frame_info_shape'] == {'result': '0xe00002c7', 'observed': ['original_frame_info_provider_reached']}
report = {
    'prelinked_sha256': hashlib.sha256(raw).hexdigest(), 'cases': cases,
    'original_mobile_graphics_instructions_executed': True, 'linked_source_generic_dispatch_executed': True,
    'provider_callbacks_stubbed_not_hardware': True, 'hardware_tested': False,
}
(DEVICE / 'out/current/run103/analysis/original-dispatch.json').write_text(json.dumps(report, indent=2) + '\n')
print(json.dumps(report, indent=2))
