import hashlib
import json
from pathlib import Path
import runpy
import sys

from capstone import Cs, CS_ARCH_ARM64, CS_MODE_ARM


DEVICE = Path(__file__).resolve().parents[2]
cache = runpy.run_path(str(DEVICE / 'out/run79-analysis/cache-extra.py'))
assert cache['read'](0x180000058, 16).hex() == '8f970452c9e33e88b114feb1864bc9e0'
engine = Cs(CS_ARCH_ARM64, CS_MODE_ARM)


def instruction(address, expected):
    decoded, = list(engine.disasm(cache['read'](address, 4), address))
    assert (decoded.mnemonic, decoded.op_str) == expected, (hex(address), decoded.mnemonic, decoded.op_str)


instruction(0x1af22354c, ('mov', 'w1, #5'))
instruction(0x1af223550, ('mov', 'w3, #0x46c'))
instruction(0x1af227c90, ('mov', 'w8, #1'))
instruction(0x1af227cb8, ('mov', 'w1, #0x4a'))
instruction(0x1af227cbc, ('mov', 'w3, #1'))
instruction(0x1af227cb4, ('add', 'x7, sp, #0x1c'))
names = dict(cache['exports']('IOKit.framework/Versions/A/IOKit'))
assert names[0x18e5526a4] == '_IOConnectCallStructMethod'
assert names[0x18e5526e4] == '_IOConnectCallMethod'
sys.path.insert(0, str(DEVICE / 'out/linux-controller/kits/XnuPrelink'))
from native_prelink import backed_offset, macho
raw = (DEVICE / 'out/run82-prelink/kernel.prelinked.macho').read_bytes()
image = macho(raw)
checked = {}
for address, expected in (
    (0xfffffff00578f2c0, ('ldr', 'w8, [x8, #0x98]')),
    (0xfffffff00578fc4c, ('add', 'x8, x8, #0x9c')),
    (0xfffffff00578fadc, ('add', 'x12, x10, #0xac')),
    (0xfffffff00578fafc, ('add', 'x10, x10, #0xec')),
    (0xfffffff00578fb3c, ('add', 'x11, x10, #0x10c')),
    (0xfffffff00578f510, ('ldr', 'w9, [x9, #0x14c]')),
    (0xfffffff005790990, ('ldr', 'w10, [x8, #0x150]')),
    (0xfffffff00578f5a0, ('ldr', 'w8, [x8, #0x154]')),
):
    offset = backed_offset(image['segments'], address, 4, len(raw))
    decoded, = list(engine.disasm(raw[offset:offset + 4], address))
    assert (decoded.mnemonic, decoded.op_str) == expected
    checked[hex(address)] = ' '.join(expected)
report = {
    'cache_uuid': '8f970452c9e33e88b114feb1864bc9e0',
    'ios16_swap_size': '0x46c', 'ios16_frame_info_scalar_output_count': 1,
    'original_native_field_loads': checked,
    'mapped_fields': ['swap ID', 'four IOSurface IDs', 'four source rectangles',
                      'four enabled values', 'four destination rectangles', 'set/clear masks', 'background color'],
    'unmapped_timestamps_and_all_other_nonzero_fields_refused': True,
    'prelinked_sha256': hashlib.sha256(raw).hexdigest(), 'hardware_tested': False,
}
(DEVICE / 'out/run82-analysis/wire-abi-audit.json').write_text(json.dumps(report, indent=2) + '\n')
print(json.dumps(report, indent=2))
