import hashlib
import json
from pathlib import Path
import re
import struct
import sys

import unicorn
from unicorn.arm64_const import UC_ARM64_REG_X0, UC_ARM64_REG_X7, UC_ARM64_REG_X29, UC_ARM64_REG_X30, UC_ARM64_REG_SP


DEVICE = Path(__file__).resolve().parents[2]
ANALYSIS = DEVICE / 'out/current/run180/analysis'


def main():
    sys.path.insert(0, str(DEVICE / 'out/linux-controller/kits/XnuPrelink'))
    from native_prelink import macho, backed_offset
    original = DEVICE / 'out/ipsw/21H461/kernelcache.decompressed'
    raw = original.read_bytes()
    digest = hashlib.sha256(raw).hexdigest()
    assert digest == 'f18b4df865405f2a287b84977d7aca745e056d656d9fc9df1662970ce2969de7'
    segments = macho(raw)['segments']
    def read(address, count):
        offset = backed_offset(segments, address, count, len(raw))
        return raw[offset:offset + count]
    header = (DEVICE / 'out/build-support/xnu-sdk/.cache/xnu-work/security/mac_policy.h').read_text()
    fields = re.findall(r'\*\s*(mpo_\w+)\s*;', header.split('struct mac_policy_ops {', 1)[1].split('\n};', 1)[0])
    index = fields.index('mpo_vnode_check_exec')
    assert index == 258
    registration = read(0xfffffff005ab4e78, 12)
    assert tuple(struct.unpack('<3I', registration)) == (0xf0000009, 0x913a6129, 0xf9040909)
    entry = 0xfffffff005ab7e98
    code = read(entry, 40)
    expected = (0xa9bf7bfd, 0x910003fd, 0xb40000e7, 0xb94000e8, 0x32180508,
                0xb90000e8, 0x52800000, 0xa8c17bfd, 0xd65f03c0)
    assert struct.unpack('<9I', code[:36]) == expected
    results = []
    for flags in (0, 1, 2, 0x10000, 0xffffffff):
        machine = unicorn.Uc(unicorn.UC_ARCH_ARM64, unicorn.UC_MODE_ARM)
        machine.mem_map(0x10000, 4096)
        machine.mem_write(0x10000, code)
        machine.mem_map(0x20000, 0x3000)
        machine.mem_write(0x20000, struct.pack('<I', flags))
        machine.reg_write(UC_ARM64_REG_SP, 0x23000)
        machine.reg_write(UC_ARM64_REG_X0, 0xdead)
        machine.reg_write(UC_ARM64_REG_X7, 0x20000)
        machine.reg_write(UC_ARM64_REG_X29, 0x1234)
        machine.reg_write(UC_ARM64_REG_X30, 0x30000)
        machine.emu_start(0x10000, 0x30000, count=64)
        result = machine.reg_read(UC_ARM64_REG_X0)
        updated = struct.unpack('<I', machine.mem_read(0x20000, 4))[0]
        assert result == 0 and updated == flags | 0x300
        assert machine.reg_read(UC_ARM64_REG_SP) == 0x23000 and machine.reg_read(UC_ARM64_REG_X29) == 0x1234
        results.append(dict(input_flags=flags, output_flags=updated, result=result))
    config = 0xfffffff006f8b958
    ops = struct.unpack('<Q', read(config + 32, 8))[0]
    hook = struct.unpack('<Q', read(ops + index * 8, 8))[0]
    assert ops == 0xfffffff006f8b9b8 and hook == 0xfffffff006a0a348
    policy_name = struct.unpack('<Q', read(config, 8))[0]
    assert read(policy_name, 8) == b'Sandbox\0'
    report = dict(original_kernel_sha256=digest, mac_policy_exec_index=index,
        amfi_registration_address=0xfffffff005ab4e78, amfi_hook_address=entry,
        amfi_hook_sha256=hashlib.sha256(code).hexdigest(), actual_amfi_arm64_executed=True,
        external_calls_stubbed=False, amfi_returns_zero_for_actual_nonnull_flags_argument=True,
        flags_cases=results, sandbox_hook_address=hook,
        runtime_sandbox_trace_captured=False, device_policy_success_not_qualified=True)
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    (ANALYSIS / 'exec-policy-audit.json').write_text(json.dumps(report, indent=2) + '\n')
    print('exec policy: actual original AMFI ARM64 hook returns zero; Sandbox exec hook identified', flush=True)
    return report


if __name__ == '__main__':
    main()
