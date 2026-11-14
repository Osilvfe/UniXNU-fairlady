import hashlib
import json
from pathlib import Path
import runpy


DEVICE = Path(__file__).resolve().parents[2]
ANALYSIS = DEVICE / 'out/run79-analysis'
helper = runpy.run_path(str(ANALYSIS / 'disassemble.py'))
cache = helper['cache']
assert cache['main'][88:104].hex() == '8f970452c9e33e88b114feb1864bc9e0'
expected = {
    0x1c4c3cc78: ('ldr', 'x19, [x20]'),
    0x1d1bee00c: ('stp', 'x20, x19, [sp, #0x30]'),
    0x1d1bee014: ('add', 'x29, sp, #0x40'),
    0x1d1bef2b0: ('mov', 'x0, x19'),
    0x1d1bef2b8: ('bl', '#0x1d1bec288'),
    0x1d1bec290: ('stp', 'x20, x19, [sp, #0x20]'),
    0x1d1bec298: ('add', 'x29, sp, #0x30'),
    0x1d1beff10: ('mov', 'x19, x2'),
    0x1d1beff18: ('mov', 'x20, x0'),
    0x1d1bf0004: ('bl', '#0x1d1bec288'),
    0x1d1bee3a4: ('ldr', 'x0, [x19, #0x90]'),
    0x18db72e88: ('ldr', 'x8, [x0, #0x48]'),
    0x18db3d9e4: ('ldr', 'x8, [x0, #0x48]'),
    0x1d1bee6bc: ('add', 'x8, x0, #0x58'),
    0x1d1bee6c8: ('ldr', 'x0, [x8, #8]'),
    0x1d1bee190: ('ldr', 'w8, [x8]'),
    0x1800bd354: ('and', 'x0, x8, #0xffffffff8'),
}
instructions = []
for address, wanted in expected.items():
    instruction, = list(helper['engine'].disasm(cache['read'](address, 4), address))
    assert (instruction.mnemonic, instruction.op_str) == wanted, (hex(address), instruction)
    instructions.append({'address': hex(address), 'bytes': instruction.bytes.hex(),
                         'instruction': ' '.join(wanted)})
assert helper['target'](0x1c4c53d5c) == '_xpc_connection_send_message_with_reply_sync'
assert cache['pointer'](0x1daca13b0) == 0x1dab5f3a0
assert dict(cache['exports']('libxpc.dylib'))[0x1dab5f3a0] == '__xpc_error_connection_invalid'
report = {'cache_uuid': cache['main'][88:104].hex(), 'instructions': instructions,
          'mcm_error_51_is_original_connection_invalid': True,
          'active_frame_slots_statically_checked': True, 'hardware_tested': False}
(ANALYSIS / 'xpc-cache-abi.json').write_text(json.dumps(report, indent=2) + '\n')
print('PASS: exact 20H392 public error export, active-frame save slots, original label/reason accessors and UUID')
