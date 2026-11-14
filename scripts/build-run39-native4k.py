#!/usr/bin/env python3
"""Build a Run 39 image by changing only Run 36's embedded kernel bytes."""

import argparse
import gzip
import hashlib
import json
import struct
import zlib
from pathlib import Path


PAGE_SIZE = 4096
SHIM_SIZE = 160
FD_SIZE = 3 * 1024 * 1024
FAT_SIZE = 180 * 1024 * 1024
BASELINE_IMAGE_SHA256 = '8fc78049de1adce2b145ebfee318ce1839fb237b708216a40de38f82f89f03ea'
BASELINE_KERNEL_SHA256 = 'd9fcce62a646704eebcb245034fab6eccc304ef6e2641661c43e4033739828e9'
SHIM_SHA256 = 'd5f4fee511a81b3c69c232734119ad3484651dcdda94b224f337dbb3bd7505e8'
FD_SHA256 = 'a3d0dc3512330a134948cc1d69ad0fa30bc1acbdd804c0994901f03b31e1047b'
BASELINE_FAT_SHA256 = '7835ca68637f3a47c77a522f3b58f3d948163588d6b36e2003ac0e1d31cd5cdb'
DTB_SHA256 = '253694054ecc829efbf918552f3264f5da06fa991e41572ff0f5b8464400870b'
KERNEL_START_CLUSTER = 6


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def align(value, alignment=PAGE_SIZE):
    return (value + alignment - 1) & -alignment


def require_digest(data, expected, label):
    actual = sha256(data)
    if actual != expected:
        raise ValueError(f'{label} SHA256 {actual} is not the approved {expected}')
    return actual


def fat_kernel_span(fat, kernel_size):
    bytes_per_sector = struct.unpack_from('<H', fat, 11)[0]
    sectors_per_cluster = fat[13]
    reserved_sectors = struct.unpack_from('<H', fat, 14)[0]
    fat_count = fat[16]
    sectors_per_fat = struct.unpack_from('<I', fat, 36)[0]
    cluster_size = bytes_per_sector * sectors_per_cluster
    if (bytes_per_sector, sectors_per_cluster, reserved_sectors, fat_count,
            sectors_per_fat) != (512, 4, 32, 2, 718):
        raise ValueError('Run 36 FAT32 geometry changed')
    if kernel_size % cluster_size:
        raise ValueError('Run 36 kernel no longer occupies whole clusters')
    cluster_count = kernel_size // cluster_size
    fat_bytes = sectors_per_fat * bytes_per_sector
    first_fat = reserved_sectors * bytes_per_sector
    second_fat = first_fat + fat_bytes
    if fat[first_fat:first_fat + fat_bytes] != fat[second_fat:second_fat + fat_bytes]:
        raise ValueError('Run 36 FAT copies differ')
    for index in range(cluster_count):
        cluster = KERNEL_START_CLUSTER + index
        entry = struct.unpack_from('<I', fat, first_fat + cluster * 4)[0] & 0x0fffffff
        if index + 1 < cluster_count:
            if entry != cluster + 1:
                raise ValueError(f'Run 36 kernel cluster chain breaks at {cluster}')
        elif entry < 0x0ffffff8:
            raise ValueError('Run 36 kernel cluster chain is not terminated')
    data_start = (reserved_sectors + fat_count * sectors_per_fat) * bytes_per_sector
    start = data_start + (KERNEL_START_CLUSTER - 2) * cluster_size
    return start, start + kernel_size, cluster_size, cluster_count


def unpack_baseline(path):
    image = path.read_bytes()
    require_digest(image, BASELINE_IMAGE_SHA256, 'Run 36 boot image')
    if len(image) < PAGE_SIZE or image[:8] != b'ANDROID!':
        raise ValueError('Run 36 is not an Android boot image')
    kernel_size, ramdisk_size, _os_version, header_size = struct.unpack_from('<4I', image, 8)
    header_version = struct.unpack_from('<I', image, 40)[0]
    signature_size = struct.unpack_from('<I', image, 1580)[0]
    if (header_version, header_size, ramdisk_size, signature_size) != (4, 1584, 0, PAGE_SIZE):
        raise ValueError('Run 36 Android boot v4 layout changed')
    signature_start = align(PAGE_SIZE + kernel_size)
    if len(image) != signature_start + PAGE_SIZE:
        raise ValueError('Run 36 trailing boot signature layout changed')
    kernel_field = image[PAGE_SIZE:PAGE_SIZE + kernel_size]
    unpacker = zlib.decompressobj(16 + zlib.MAX_WBITS)
    combined = unpacker.decompress(kernel_field)
    if not unpacker.eof:
        raise ValueError('Run 36 kernel field has a truncated gzip stream')
    dtb = unpacker.unused_data
    gzip_size = kernel_size - len(dtb)
    if gzip.compress(combined, mtime=0) != kernel_field[:gzip_size]:
        raise ValueError('Run 36 gzip stream is not deterministically reproducible')
    if len(combined) != SHIM_SIZE + FD_SIZE + FAT_SIZE:
        raise ValueError('Run 36 embedded payload length changed')
    shim = combined[:SHIM_SIZE]
    firmware = combined[SHIM_SIZE:SHIM_SIZE + FD_SIZE]
    fat = combined[SHIM_SIZE + FD_SIZE:]
    require_digest(shim, SHIM_SHA256, 'Run 36 BootShim')
    require_digest(firmware, FD_SHA256, 'Run 36 UEFI FD')
    require_digest(fat, BASELINE_FAT_SHA256, 'Run 36 FAT')
    require_digest(dtb, DTB_SHA256, 'Run 36 DTB')
    return image, shim, firmware, fat, dtb, image[signature_start:]


def build(arguments):
    if arguments.baseline.resolve() == arguments.output.resolve():
        raise ValueError('refusing to overwrite the Run 36 baseline')
    image, shim, firmware, baseline_fat, dtb, signature = unpack_baseline(arguments.baseline)
    patched_kernel = arguments.kernel.read_bytes()
    if len(patched_kernel) != 54132736:
        raise ValueError('patched kernel size differs from Run 36')
    patch_report = json.loads(arguments.kernel_report.read_text())
    if patch_report.get('input_kernel_sha256') != BASELINE_KERNEL_SHA256:
        raise ValueError('kernel patch report is not based on Run 36')
    if patch_report.get('output_kernel_sha256') != sha256(patched_kernel):
        raise ValueError('patched kernel does not match its report')
    for key in ('instruction_relocation_complete', 'abi_qualified',
                'register_dataflow_qualified', 'loadable'):
        if patch_report.get(key) is not True:
            raise ValueError(f'kernel patch report does not qualify {key}')
    if patch_report.get('runtime_qualified') is not False:
        raise ValueError('unbooted Run 39 must remain runtime_qualified=false')

    start, end, cluster_size, cluster_count = fat_kernel_span(
        baseline_fat, len(patched_kernel))
    require_digest(baseline_fat[start:end], BASELINE_KERNEL_SHA256,
                   'Run 36 FAT kernel extent')
    fat = bytearray(baseline_fat)
    fat[start:end] = patched_kernel
    if fat[:start] != baseline_fat[:start] or fat[end:] != baseline_fat[end:]:
        raise ValueError('FAT changes escaped the kernel extent')
    fat = bytes(fat)
    combined = shim + firmware + fat
    kernel_field = gzip.compress(combined, mtime=0) + dtb
    header = bytearray(image[:PAGE_SIZE])
    struct.pack_into('<I', header, 8, len(kernel_field))
    output = bytes(header) + kernel_field
    output += bytes(align(len(output)) - len(output))
    output += signature

    output_kernel_size = struct.unpack_from('<I', output, 8)[0]
    output_unpacker = zlib.decompressobj(16 + zlib.MAX_WBITS)
    output_combined = output_unpacker.decompress(
        output[PAGE_SIZE:PAGE_SIZE + output_kernel_size])
    if (not output_unpacker.eof or output_combined != combined or
            output_unpacker.unused_data != dtb):
        raise ValueError('Run 39 gzip/DTB round trip failed')
    output_signature_start = align(PAGE_SIZE + output_kernel_size)
    if (output[:8] != b'ANDROID!' or struct.unpack_from('<I', output, 40)[0] != 4 or
            struct.unpack_from('<I', output, 12)[0] != 0 or
            output[output_signature_start:] != signature or
            len(output) != output_signature_start + PAGE_SIZE):
        raise ValueError('Run 39 Android boot v4 round trip failed')

    arguments.output.parent.mkdir(parents=True, exist_ok=True)
    arguments.output.write_bytes(output)
    arguments.output_fat.parent.mkdir(parents=True, exist_ok=True)
    arguments.output_fat.write_bytes(fat)
    report = {
        'baseline': str(arguments.baseline),
        'baseline_image_sha256': BASELINE_IMAGE_SHA256,
        'image_sha256': sha256(output),
        'image_bytes': len(output),
        'header_version': 4,
        'ramdisk_bytes': 0,
        'boot_signature_bytes': len(signature),
        'gzip_bytes': len(kernel_field) - len(dtb),
        'dtb_bytes': len(dtb),
        'dtb_sha256': sha256(dtb),
        'shim_bytes': len(shim),
        'shim_sha256': sha256(shim),
        'fd_bytes': len(firmware),
        'fd_sha256': sha256(firmware),
        'embedded_payload_bytes': len(fat),
        'payload_sha256': sha256(fat),
        'payload_kernel_sha256': sha256(patched_kernel),
        'fat_kernel_extent': {'start': start, 'end': end},
        'fat_kernel_cluster_size': cluster_size,
        'fat_kernel_cluster_count': cluster_count,
        'fat_changes_limited_to_kernel_extent': True,
        'gzip_dtb_roundtrip': True,
        'instruction_relocation_complete': True,
        'abi_qualified': True,
        'register_dataflow_qualified': True,
        'loadable': True,
        'runtime_qualified': False,
        'hardware_tested': False,
    }
    arguments.report.parent.mkdir(parents=True, exist_ok=True)
    arguments.report.write_text(json.dumps(report, indent=2) + '\n')
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('baseline', type=Path)
    parser.add_argument('kernel', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--kernel-report', type=Path, required=True)
    parser.add_argument('--output-fat', type=Path, required=True)
    parser.add_argument('--report', type=Path, required=True)
    arguments = parser.parse_args()
    print(json.dumps(build(arguments), indent=2))


if __name__ == '__main__':
    main()
