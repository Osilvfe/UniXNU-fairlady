import argparse
import hashlib
import json
from pathlib import Path
import struct


DEVICE = Path(__file__).resolve().parents[1]
FIRMWARE_SHA256 = '259c6a9f3b59333da4d99a966dc313853b571989b35022464ceb38e9aaef4e8c'
WINDOWS = {
    0x10a74: '2846f8f7b5f90446002ce5d10021312002f00efe',
    0x8de4: '10b501460888c0f307200322202808d8054bdb6b2bb9820003483c30fbf7faf90022104610bd',
    0x7930: '00f024f9',
    0x7b92: '05f13c00071d046895f83800002801d101f0a1f8c4f30722521e314638460ef0a8ff304602f0a5f90ef0e9fe01460020e8632046bde8f04105f075bb',
    0x8d48: 'cbf894910720cbf8c801dff88c90c9f81040c9f81450306a182124c8707e01eb8001541845eb0a05c9f82040c9f8245002f05effc9f80800d8f8e8020068c9f80000d8f8e8024068c9f804000124c9f85440',
    0x944e: '80692149016021490161',
}


def digest(raw):
    return hashlib.sha256(raw).hexdigest()


def code_segment(image):
    offset = 0
    code = None
    while offset < len(image):
        if len(image) - offset < 16:
            raise ValueError('Truncated GMU record header')
        address, size, _, _ = struct.unpack_from('<4I', image, offset)
        offset += 16
        if size > len(image) - offset:
            raise ValueError('Truncated GMU record payload')
        if address == 0x4000 and size:
            if code is not None or size != 0x1ba88:
                raise ValueError('Unexpected or duplicate GMU code record')
            code = image[offset:offset + size]
        offset += size
    if code is None:
        raise ValueError('Missing GMU code record')
    return code


def validate_windows(code):
    for address, expected in WINDOWS.items():
        raw = bytes.fromhex(expected)
        if code[address - 0x4000:address - 0x4000 + len(raw)] != raw:
            raise ValueError('Unexpected Thumb instructions at ' + hex(address))
    for address, expected in ((0x8de0, 0x44002000), (0x94d8, 0x241350d5),
                              (0x94dc, 0xdecafbad)):
        actual = struct.unpack_from('<I', code, address - 0x4000)[0]
        if actual != expected:
            raise ValueError('Unexpected literal at ' + hex(address))


def audit(image):
    if digest(image) != FIRMWARE_SHA256:
        raise ValueError('Firmware differs from the pinned unmodified gen80200 image')
    code = code_segment(image)
    validate_windows(code)
    return dict(
        firmware_sha256=FIRMWARE_SHA256,
        checked_thumb_windows={hex(address): raw for address, raw in WINDOWS.items()},
        raw_dispatch='0x10a74 -> 0x8de4 copies the bounded RAW request; event 0x31 is scheduled',
        event_dispatch='0x7930 calls 0x7b7c',
        first_raw_order=[
            '0x7b9a checks the already-started flag; 0x7ba2 calls 0x8ce8 only on first start',
            '0x8d80..0x8d90 loads the firmware-owned ring GPU address and programs CP_RB_BASE',
            '0x8d94 sets r4=1; 0x8d96 stores r4 to [0x44002000+0x54], CP_SQE_CNTL',
            '0x7bb0 calls 0x16b04 to copy the RAW payload into that ring',
            '0x7bb6 calls 0x9f04; 0x7bca branches to the reply helper',
        ],
        csw_smmu_record='0x944e..0x9456 initializes magic and ASID sentinel in the GMU mapping',
        host_must_not_duplicate_gmu_csw_initialization=True,
        firmware_sqe_enable_precedes_first_raw_pm4_copy=True,
        ordering_is_static_not_device_execution_evidence=True,
        last_host_checkpoint_is_not_fault_pc=True,
        irq_route_register_at_0x8d48='GMU writes offset 0x194; do not equate it with host INT_0_MASK offset 0x188',
        retained_unknowns=[
            'Whether the host doorbell store and DSB returned on Run165',
            'Whether firmware reached first SQE enable on Run165',
            'Actual CP instruction/DMA stream, VMID/XPU permissions and faulting address',
            'Whether any PM4 instruction, secure CSW access or PAS call executed',
        ],
        firmware_modified=False, phone_operated=False,
        crash_root_cause_proven=False, production_fix_found=False,
        new_boot_built=False, gpu_execution_qualified=False)


def main():
    parser = argparse.ArgumentParser(description='Read-only pinned GMU first-fetch ordering audit')
    parser.add_argument('--firmware', type=Path,
                        default=DEVICE / 'out/inputs/gpu-firmware/21H461/gen80200_gmu.bin')
    parser.add_argument('--output', type=Path)
    arguments = parser.parse_args()
    report = audit(arguments.firmware.read_bytes())
    encoded = json.dumps(report, indent=2) + '\n'
    if arguments.output:
        with arguments.output.open('x') as stream:
            stream.write(encoded)
    print(encoded, end='')


if __name__ == '__main__':
    main()
