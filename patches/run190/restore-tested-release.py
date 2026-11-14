import hashlib
import json
from pathlib import Path
import shutil
import struct


DEVICE = Path(__file__).resolve().parents[2]
CURRENT = DEVICE / 'out/current/run190'
ANALYSIS = CURRENT / 'analysis'
FIRST = ANALYSIS / 'pre-packaging-fix-candidate'
BOOT_NAME = 'UniXNU-fairlady-run190-command-bo-boot.img'
BOOT_SHA256 = '989314fcc011a097c4c3f3b94629bc219923d119d9a8e21049c412ddf2d7b561'
NATIVE_SHA256 = 'aae4204c51fe0008ab591dda0a546a8aa530178eafd0200588625db0da9bd2b6'


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def main():
    report_path = ANALYSIS / 'tested-release-restoration.json'
    if report_path.exists():
        raise ValueError('Refuse to overwrite restoration evidence')
    original = (FIRST / 'kernel.macho').read_bytes()
    native = CURRENT / 'build/fairlady/kernel/kernel.macho'
    repeated = native.read_bytes()
    assert digest(FIRST / 'kernel.macho') == NATIVE_SHA256
    assert digest(FIRST / BOOT_NAME) == BOOT_SHA256
    assert len(original) == len(repeated)
    cursor = 32
    symtab = None
    for index in range(struct.unpack_from('<I', original, 16)[0]):
        command, size = struct.unpack_from('<II', original, cursor)
        if command == 2:
            symtab = struct.unpack_from('<IIII', original, cursor + 8)
        cursor += size
    assert symtab
    symbol_offset, symbol_count, string_offset, string_bytes = symtab
    allowed = set()
    changed_symbols = []
    for index in range(symbol_count):
        offset = symbol_offset + index * 16
        if original[offset:offset + 16] == repeated[offset:offset + 16]:
            continue
        name, kind, section, descriptor, value = struct.unpack_from('<IBBHQ', original, offset)
        other = struct.unpack_from('<IBBHQ', repeated, offset)
        assert kind == 0x66 and (name, kind, section, descriptor) == other[:4]
        assert name < string_bytes
        start = string_offset + name
        text = original[start:original.index(b'\0', start)].decode()
        allowed.update(range(offset + 8, offset + 16))
        changed_symbols.append(dict(object=text, original_timestamp=value,
                                    repeat_timestamp=other[4], value_offset=offset + 8))
    differences = [index for index, (left, right) in enumerate(zip(original, repeated)) if left != right]
    assert len(changed_symbols) == 8 and len(differences) == 16 and set(differences) <= allowed
    prelink = json.loads((CURRENT / 'prelink/kernel.prelinked.json').read_text())
    assert prelink['native_sha256'] == NATIVE_SHA256
    build_path = ANALYSIS / 'source-build.json'
    build = json.loads(build_path.read_text())
    assert build['source_kernel_sha256'] == digest(native)
    archive = ANALYSIS / 'repeat-link-before-tested-restore'
    archive.mkdir(exist_ok=False)
    shutil.copy2(build_path, archive / build_path.name)
    shutil.move(native, archive / 'kernel.macho')
    shutil.copy2(FIRST / 'kernel.macho', native)
    target = DEVICE / 'artifacts/current/run190' / BOOT_NAME
    assert not target.exists()
    shutil.copy2(FIRST / BOOT_NAME, target)
    shutil.copy2(FIRST / (BOOT_NAME + '.sha256'), target.with_name(BOOT_NAME + '.sha256'))
    assert digest(native) == NATIVE_SHA256 and digest(target) == BOOT_SHA256
    build['source_kernel_sha256'] = NATIVE_SHA256
    build['restored_exact_first_hardware_tested_kernel_and_boot'] = True
    build['repeat_link_equivalent_except_n_oso_timestamps'] = True
    build['restoration_evidence'] = str(report_path.relative_to(DEVICE))
    build_path.write_text(json.dumps(build, indent=2) + '\n')
    report = dict(boot_sha256=BOOT_SHA256, boot_bytes=target.stat().st_size,
                  tested_native_sha256=NATIVE_SHA256,
                  repeat_native_sha256=hashlib.sha256(repeated).hexdigest(),
                  different_bytes=len(differences), differences_only_n_oso_object_timestamps=True,
                  changed_symbols=changed_symbols, no_binary_bytes_patched=True,
                  exact_original_tested_files_restored=True,
                  packaging_helper_sha256=digest(Path(__file__)))
    report_path.write_text(json.dumps(report, indent=2) + '\n')
    print('Restored exact tested Run190 boot/native; repeat differs only in eight N_OSO timestamps')


if __name__ == '__main__':
    main()
