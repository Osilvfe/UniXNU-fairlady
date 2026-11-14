import hashlib
import json
from pathlib import Path
import struct

DEVICE = Path(__file__).resolve().parents[2]
ANALYSIS = DEVICE / 'out/current/run157/analysis'


def main():
    path = DEVICE / 'out/inputs/gpu-firmware/21H461/gen80200_gmu.bin'
    image = path.read_bytes()
    assert hashlib.sha256(image).hexdigest() == '259c6a9f3b59333da4d99a966dc313853b571989b35022464ceb38e9aaef4e8c'
    offset = 0
    code = None
    while offset < len(image):
        address, size, kind, value = struct.unpack_from('<4I', image, offset)
        offset += 16
        assert size <= len(image) - offset
        if address == 0x4000 and size == 0x1ba88:
            assert code is None
            code = image[offset:offset + size]
        offset += size
    assert code is not None
    expected = {
        0x9458: '00f058f800281cd1',
        0x9558: '41f20700cde900080521012322460846cdf80880f7f79af904900498f8b140f20710',
        0x95b6: '394a02210a320020f8f799fc374a40f22e21022003f0ddfe0220eee7',
    }
    for address, value in expected.items():
        raw = bytes.fromhex(value)
        assert code[address - 0x4000:address - 0x4000 + len(raw)] == raw
    report = dict(firmware_sha256=hashlib.sha256(image).hexdigest(),
        static_thumb_bytes_checked={hex(address): value for address, value in expected.items()},
        setup_entry='0x942c', preempt_record_helper='0x950c',
        secure_request='0x9558 MOVW r0,1007; kind5; BL allocator at956c',
        allocation_null_branch='0x9574 CBZ ->95b6 ->95ce MOVS r0,2',
        secure_allocation_failure_is_fatal_in_setup=True,
        caller_tests_nonzero_and_returns_error=True,
        zero_handle_reply_not_used=True, secure_flag_not_stripped=True,
        aqe_disable_will_avoid_request_hardware_verified=False,
        gmu_feature29_zero_ack_and_nonsecure_start_must_be_hardware_verified=True,
        firmware_modified=False, rom_allocator_not_disassembled=True,
        crash_pc_determined=False, phone_operated=False, hardware_tested=False)
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    (ANALYSIS / 'firmware-secure-audit.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))
    return report


if __name__ == '__main__':
    main()
