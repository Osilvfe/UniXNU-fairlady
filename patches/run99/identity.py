import hashlib
from pathlib import Path
import runpy
import struct
import uuid


DEVICE = Path(__file__).resolve().parents[2]
CHIP_ID = 0x8850
IDENTITY_SEED = 0x1570000000000001


def platform_uuid(chip_id, identity_seed):
    namespace = uuid.UUID('a6dd4ccb-b5e8-4af5-acdd-b6dc6a0542b8')
    digest = bytearray(hashlib.sha1(namespace.bytes + struct.pack('<QI', identity_seed, chip_id)).digest()[:16])
    digest[6] = digest[6] & 15 | 0x50
    digest[8] = digest[8] & 63 | 0x80
    return str(uuid.UUID(bytes=bytes(digest)))


def qualify(before, after):
    helper = runpy.run_path(str(DEVICE / 'patches/run92/build-image.py'))
    original = helper['decode_tree'](before)
    current = helper['decode_tree'](after)
    chosen = next(node for node in current[1] if dict(node[0])['name'] == b'chosen\0')
    previous = next(node for node in original[1] if dict(node[0])['name'] == b'chosen\0')
    previous_properties = dict(previous[0])
    assert 'chip-id' not in previous_properties and 'unique-chip-id' not in previous_properties
    properties = dict(chosen[0])
    assert properties['chip-id'] == struct.pack('<I', CHIP_ID)
    assert properties['unique-chip-id'] == struct.pack('<Q', IDENTITY_SEED)
    manifest = dict(next(node for node in chosen[1] if dict(node[0])['name'] == b'manifest-properties\0')[0])
    assert manifest['CHIP'] == properties['chip-id'] and manifest['ECID'] == properties['unique-chip-id']
    chosen[0] = [(name, value) for name, value in chosen[0] if name not in ('chip-id', 'unique-chip-id')]
    assert current == original
    assert hashlib.sha256(before).digest() != hashlib.sha256(after).digest()
    return dict(previous_chip_and_unique_id_absent=True, chosen_lengths_verified=[4, 8],
                unchanged_except_two_chosen_properties=True, existing_manifest_identity_retained=True,
                chip_id_hex=hex(CHIP_ID), identity_seed_hex=hex(IDENTITY_SEED),
                seed_is_development_not_measured_hardware=True,
                expected_native_platform_uuid=platform_uuid(CHIP_ID, IDENTITY_SEED),
                before_adt_sha256=hashlib.sha256(before).hexdigest(),
                after_adt_sha256=hashlib.sha256(after).hexdigest(), hardware_tested=False)
