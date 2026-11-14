#!/usr/bin/env python3
"""Apple Device Tree (ADT) generator for OnePlus 15T (fairlady, SM8850).

Generates the Apple Device Tree binary format required by DarwinBoot and XNU.
"""
import argparse
import os
import struct
import zlib
from pathlib import Path

# SM8850 (Kaanapali) GICv3 & Timer
GIC_BASE = 0x17000000
GIC_SIZE = 0x10000
GICR_BASE = 0x17080000
GICR_SIZE = 0x200000
GICR_STRIDE = 0x40000
TIMEBASE = 19200000


def node(name, properties=(), children=()):
    properties = [('name', name.encode() + b'\0'), *properties]
    data = struct.pack('<II', len(properties), len(children))
    for key, value in properties:
        if len(key.encode()) > 31:
            raise ValueError('ADT property name exceeds 31 bytes')
        data += struct.pack('<32sI', key.encode(), len(value)) + value + bytes(-len(value) % 4)
    return data + b''.join(children)


def empty_nvram_proxy():
    def header(name, size):
        raw = bytearray(struct.pack('<BBH12s', 0x70, 0, size // 16, name))
        checksum = sum(raw)
        while checksum > 255:
            checksum = (checksum & 255) + (checksum >> 8)
        raw[1] = checksum
        return raw

    bank = bytearray(8192)
    bank[:16] = header(b'nvram', 32)
    bank[32:48] = header(b'common', 2064)
    bank[2096:2112] = header(b'free', len(bank) - 2096)
    struct.pack_into('<I', bank, 16, zlib.adler32(bank[20:]))
    return [
        ('nvram-bank-size', struct.pack('<I', len(bank))),
        ('nvram-bank-count', struct.pack('<I', 1)),
        ('nvram-current-bank', bytes(4)),
        ('nvram-proxy-data', bank),
    ]


def platform_identity_properties(chip_id, unique_chip_id):
    if chip_id is None and unique_chip_id is None:
        return []
    if type(chip_id) is not int or not 0 < chip_id < 1 << 32:
        raise ValueError('Platform chip ID must be a nonzero 32-bit integer')
    if type(unique_chip_id) is not int or not 0 < unique_chip_id < 1 << 64:
        raise ValueError('Platform identity seed must be a nonzero 64-bit integer')
    return [('chip-id', struct.pack('<I', chip_id)),
            ('unique-chip-id', struct.pack('<Q', unique_chip_id))]


def make_tree(memory_size, random_seed, ramdisk=False, packed_ramdisk=False, trust_cache=False, root_match_uuid=None, iphone_identity=False, ephemeral_data=False, legacy_iphone_identity=False, chip_id=None, unique_chip_id=None):
    if len(random_seed) != 64:
        raise ValueError('Random seed must be 64 bytes')
    if ephemeral_data and not (ramdisk or packed_ramdisk):
        raise ValueError('Ephemeral Data requires an actual RAM disk input')
    software_identity = iphone_identity and not legacy_iphone_identity
    identity_props = platform_identity_properties(chip_id, unique_chip_id)
    memory_map_props = []
    if ramdisk:
        memory_map_props.append(('RAMDisk', bytes(16)))
    elif packed_ramdisk:
        memory_map_props.append(('PackedRAMDisk', bytes(16)))
    if trust_cache:
        memory_map_props.append(('TrustCache', bytes(16)))

    manifest_props = [
        ('BORD', struct.pack('<I', 25821)),
        ('CHIP', struct.pack('<I', chip_id if identity_props else 0x8850)),
        ('ECID', struct.pack('<Q', unique_chip_id if identity_props else 0x1570000000000001)),
        ('CPRO', struct.pack('<I', 1)),
        ('CSEC', struct.pack('<I', 1)),
        ('EPRO', struct.pack('<I', 1)),
        ('ESEC', struct.pack('<I', 1)),
        ('SDOM', struct.pack('<I', 1)),
        ('snon', bytes(32)),
        ('BNCH', bytes(48)),
    ]

    chosen_props = [
        ('random-seed', random_seed),
        *identity_props,
        *empty_nvram_proxy(),
        ('dram-base', bytes(8)),
        ('dram-size', bytes(8)),
        ('darwinboot-memory-size', struct.pack('<Q', memory_size)),
        ('crypto-hash-method', b'sha2-384\0'),
        ('boot-args', b'amfi_get_out_of_my_way=1 amfi_allow_any_signature=1 cs_enforcement_disable=1 cs_integrity_skip=1 -v\0'),
        ('amfi-only-platform-code', struct.pack('<I', 1)),
        ('amfi-allows-trust-cache-load', struct.pack('<I', 1)),
    ]
    if iphone_identity:
        chosen_props.extend([
            ('certificate-production-status', struct.pack('<I', 0)),
            ('effective-production-status-ap', struct.pack('<I', 0)),
            ('certificate-security-mode', struct.pack('<I', 1)),
            ('effective-security-mode-sep', struct.pack('<I', 1)),
        ])
    if software_identity:
        chosen_props.append(('display-scale', struct.pack('<I', 3)))
    if ephemeral_data:
        chosen_props.append(('ephemeral-storage', struct.pack('<I', 1)))
    if root_match_uuid:
        xml = ('<dict><key>IOProviderClass</key><string>IOMedia</string>'
               '<key>IOPropertyMatch</key><dict><key>UUID</key><string>' +
               str(root_match_uuid).upper() + '</string></dict></dict>\0')
        chosen_props.append(('root-matching', xml.encode()))

    product_props = [
        ('product-name', b'iPhone X\0' if software_identity else b'OnePlus 15T\0'),
        ('model', b'PLZ110\0'),
        ('board-id', struct.pack('<I', 25821)),
        ('artwork-device-idiom', b'phone\0'),
    ]
    if software_identity:
        product_props.extend([
            ('product-description', b'iPhone X\0'),
            ('artwork-device-subtype', struct.pack('<I', 2436)),
            ('artwork-scale-factor', struct.pack('<I', 3)),
            ('thin-bezel', struct.pack('<I', 1)),
        ])

    return node('device-tree', [
        ('model', b'iPhone10,3\0' if software_identity else b'OnePlus 15T\0'),
        ('compatible', b'oneplus,fairlady\0qcom,sm8850\0'),
    ] + ([('target-type', b'D22\0')] if software_identity else []), [
        node('chosen', chosen_props, [
            node('memory-map', memory_map_props),
            node('manifest-properties', manifest_props),
            node('asmb'),
            node('boot-object-manifests'),
            node('secure-boot-hashes'),
        ]),
        node('cpus', children=[
            node('cpu0', [
                ('state', b'running\0'),
                ('reg', bytes(4)),
                ('device_type', b'cpu\0'),
                ('compatible', b'arm,armv8\0'),
                ('timebase-frequency', struct.pack('<I', TIMEBASE)),
            ]),
        ]),
        node('arm-io', [
            ('device_type', b'arm-io\0'),
            ('#address-cells', struct.pack('<I', 2)),
            ('#size-cells', struct.pack('<I', 2)),
            ('ranges', struct.pack('<QQQ', 0, GIC_BASE, GICR_BASE + GICR_SIZE - GIC_BASE)),
        ], [
            node('intc', [
                ('compatible', b'arm,gic-v3\0'),
                ('reg', struct.pack('<4Q', 0, GIC_SIZE, GICR_BASE - GIC_BASE, GICR_SIZE)),
                ('redistributor-stride', struct.pack('<Q', GICR_STRIDE)),
                ('interrupt-controller', b'master\0'),
            ]),
            node('timer', [
                ('device_type', b'timer\0'),
                ('reg', struct.pack('<2Q', 0, 0x1000)),
                ('timebase-frequency', struct.pack('<I', TIMEBASE)),
            ]),
        ]),
        node('defaults', [
            ('sleep-disabled', struct.pack('<I', 1)),
        ]),
        node('options'),
        node('product', product_props),
    ] + ([node('buttons', [
        ('compatible', b'buttons\0'),
        ('device_type', b'buttons\0'),
        ('button-names', b'hold\0voldown\0volup\0'),
        ('home-button-type', struct.pack('<I', 2)),
    ])] if software_identity else []))


def chosen_properties(data):
    result = {}

    def parse(position, parent, depth):
        if depth > 16 or position + 8 > len(data):
            raise ValueError('Truncated or excessively nested ADT')
        count, children = struct.unpack_from('<II', data, position)
        position += 8
        properties = {}
        for _ in range(count):
            if position + 36 > len(data):
                raise ValueError('Truncated ADT property')
            raw_name, size = struct.unpack_from('<32sI', data, position)
            name = raw_name.rstrip(b'\0').decode('ascii')
            position += 36
            if name in properties or position + size > len(data):
                raise ValueError('Invalid ADT property')
            properties[name] = data[position:position + size]
            position += (size + 3) & ~3
        path = parent + '/' + properties.get('name', b'').rstrip(b'\0').decode('ascii')
        if path == '/device-tree/chosen':
            result.update(properties)
        for _ in range(children):
            position = parse(position, path, depth + 1)
        return position

    if parse(0, '', 0) != len(data) or not result:
        raise ValueError('Incomplete ADT or missing chosen node')
    return result


def resize_owned_memory(data, memory_size, root_match_uuid, ram_data=False):
    if not 0x10000000 <= memory_size <= 0x200000000 or memory_size & 0x1fffff:
        raise ValueError('Owned window must satisfy the existing loader bounds and 2 MiB alignment')
    chosen = chosen_properties(data)
    current, = struct.unpack('<Q', chosen['darwinboot-memory-size'])
    sources = [make_tree(current, chosen['random-seed'], trust_cache=True,
                         root_match_uuid=root_match_uuid, iphone_identity=True,
                         legacy_iphone_identity=legacy) for legacy in (False, True)]
    if data not in sources:
        raise ValueError('ADT differs from the exact source-generated verified-root profile')
    updated = make_tree(memory_size, chosen['random-seed'], trust_cache=True,
                        root_match_uuid=root_match_uuid, iphone_identity=True,
                        ramdisk=ram_data, ephemeral_data=ram_data)
    return updated, current


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--dram-size', type=lambda s: int(s, 0), default=0x20000000)
    parser.add_argument('--owned-memory-size', type=lambda s: int(s, 0), default=0x20000000)
    parser.add_argument('--cpu-regs', default='0')
    parser.add_argument('--ramdisk', action='store_true')
    parser.add_argument('--data-ramdisk', action='store_true', dest='ramdisk')
    parser.add_argument('--packed-data-ramdisk', action='store_true')
    parser.add_argument('--trust-cache', action='store_true')
    parser.add_argument('--chip-id', type=lambda value: int(value, 16), default=None)
    parser.add_argument('--root-match-volume-uuid', default=None)
    parser.add_argument('--unique-chip-id', type=lambda value: int(value, 16), default=None)
    parser.add_argument('--ipad-identity', action='store_true')
    parser.add_argument('--iphone-identity', action='store_true', default=True)
    parser.add_argument('--psci-method', default=None)
    args = parser.parse_args()

    data = make_tree(
        args.owned_memory_size,
        os.urandom(64),
        ramdisk=args.ramdisk,
        packed_ramdisk=args.packed_data_ramdisk,
        ephemeral_data=args.ramdisk or args.packed_data_ramdisk,
        trust_cache=args.trust_cache,
        root_match_uuid=args.root_match_volume_uuid,
        iphone_identity=args.iphone_identity,
        chip_id=args.chip_id,
        unique_chip_id=args.unique_chip_id,
    )
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(data)
    ramdisk_desc = " [RAMDisk]" if args.ramdisk else (" [PackedRAMDisk]" if args.packed_data_ramdisk else "")
    print(f'fairlady ADT: {len(data)} bytes, cpu0, GICv3 (0x{GIC_BASE:08x}), {TIMEBASE} Hz{ramdisk_desc}')


if __name__ == '__main__':
    main()
