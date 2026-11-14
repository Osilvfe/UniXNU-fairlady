import hashlib
import json
from pathlib import Path
import struct


DEVICE = Path(__file__).resolve().parents[2]


def main():
    path = DEVICE / 'out/inputs/gpu-firmware/21H461/gen80200_gmu.bin'
    image = path.read_bytes()
    offset = 0
    tcm = None
    while offset < len(image):
        address, size, kind, value = struct.unpack_from('<4I', image, offset)
        offset += 16
        assert size <= len(image) - offset
        if address == 0 and kind == 0xefbeadde:
            assert tcm is None
            tcm = image[offset:offset + size]
        offset += size
    assert tcm is not None and len(tcm) == 0x1fc
    assert struct.unpack_from('<4I', tcm) == (0x10007f80, 0x105, 0x145, 0x159)
    assert tcm[0x104:0x112] == bytes.fromhex('094801684fea012101f101010160')
    assert struct.unpack_from('<I', tcm, 0x12c)[0] == 0x10007fdc
    assert tcm[0x88:0x92] == bytes.fromhex('1421206801eb00202060')
    assert tcm[0xbc:0xc6] == bytes.fromhex('2068152101eb00202060')
    assert tcm[0xee:0xf8] == bytes.fromhex('1621206801eb00202060')
    assert struct.unpack_from('<I', tcm, 0x154)[0] == 0x10007fdc
    assert struct.unpack_from('<I', tcm, 0x168)[0] == 0x10007fdc
    report = dict(firmware_path=str(path.relative_to(DEVICE)),
        firmware_sha256=hashlib.sha256(image).hexdigest(), itcm_payload_bytes=len(tcm),
        vector_sp=0x10007f80, vector_reset=0x105, vector_nmi=0x145, vector_hardfault=0x159,
        mark_gmu_address=0x10007fdc, mark_host_word=0x1c400 + 0xff7,
        mark_initial_value=0xffffffff, mark_update='old << 8 | stage, low byte is latest',
        mark_stages={'0x01': 'reset entry', '0x14': 'first bootstrap cache operation',
                     '0x15': 'second bootstrap cache operation', '0x16': 'bootstrap cache operations completed',
                     '0x03': 'NMI handler', '0x04': 'HardFault handler'},
        exact_thumb_instruction_bytes_checked=True, firmware_modified=False,
        hardware_execution_proven=False)
    target = DEVICE / 'out/current/run139/analysis/firmware-bootstrap.json'
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
