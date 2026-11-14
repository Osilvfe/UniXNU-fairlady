import hashlib
import json
from pathlib import Path
import shlex
import struct
import subprocess
import tempfile
import tomllib
import zlib


DEVICE = Path(__file__).resolve().parents[2]
ANALYSIS = DEVICE / 'out/run90-analysis'
baseline = (DEVICE.parent / 'UniXNU-fairlady-run36-boot.img').read_bytes()
image = (DEVICE.parent / 'UniXNU-fairlady-run90-persistent-data-boot.img').read_bytes()
digest = lambda data: hashlib.sha256(data).hexdigest()
align = lambda value: (value + 4095) & ~4095
assert digest(baseline) == '8fc78049de1adce2b145ebfee318ce1839fb237b708216a40de38f82f89f03ea'
assert image[:8] == b'ANDROID!' and struct.unpack_from('<I', image, 40)[0] == 4
old_size = struct.unpack_from('<I', baseline, 8)[0]
new_size = struct.unpack_from('<I', image, 8)[0]
header = bytearray(baseline[:4096])
struct.pack_into('<I', header, 8, new_size)
assert image[:4096] == header
old_stream, new_stream = zlib.decompressobj(31), zlib.decompressobj(31)
old_payload = old_stream.decompress(baseline[4096:4096 + old_size])
new_payload = new_stream.decompress(image[4096:4096 + new_size])
assert old_stream.eof and new_stream.eof and old_stream.unused_data == new_stream.unused_data
assert digest(new_stream.unused_data) == '253694054ecc829efbf918552f3264f5da06fa991e41572ff0f5b8464400870b'
assert new_payload[:3145888] == old_payload[:3145888]
assert digest(new_payload[:160]) == 'd5f4fee511a81b3c69c232734119ad3484651dcdda94b224f337dbb3bd7505e8'
assert digest(new_payload[160:3145888]) == 'a3d0dc3512330a134948cc1d69ad0fa30bc1acbdd804c0994901f03b31e1047b'
assert image[align(4096 + new_size):] == baseline[align(4096 + old_size):]
actual_fat = ANALYSIS / 'actual-payload.fat'
actual_fat.write_bytes(new_payload[3145888:])
assert len(new_payload) - 3145888 == 188743680


def extract(fat, destination):
    destination.mkdir()
    subprocess.run(['mcopy', '-s', '-o', '-i', str(fat), '::/', str(destination)], check=True)
    return {path.relative_to(destination).as_posix(): digest(path.read_bytes())
            for path in destination.rglob('*') if path.is_file()}


with tempfile.TemporaryDirectory(prefix='run90-verify-') as temporary:
    temporary = Path(temporary)
    before = extract(DEVICE / 'out/run89-analysis/actual-payload.fat', temporary / 'before')
    after = extract(actual_fat, temporary / 'after')
    changed = sorted(name for name in before if before[name] != after.get(name))
    assert set(before) == set(after) and changed == ['EFI/UniXNU/Payloads/kernel.macho', 'EFI/UniXNU/unixnu.toml']
    config_path = 'EFI/UniXNU/unixnu.toml'
    old_config = tomllib.loads((temporary / 'before' / config_path).read_text())
    new_config = tomllib.loads((temporary / 'after' / config_path).read_text())
    old_entry, = [entry for entry in old_config['entry'] if entry.get('type') == 'xnu']
    new_entry, = [entry for entry in new_config['entry'] if entry.get('type') == 'xnu']
    arguments = shlex.split(new_entry['args'])
    assert arguments == [value.replace('sheng-data-persist=1', 'sheng-data-persist=2')
                         for value in shlex.split(old_entry['args'])]
    assert len(new_entry['args']) < 1024 and 'sheng-data-persist=2' in arguments
    assert not any(value.startswith(('sheng-log=', 'sheng-data-reset=', 'sheng-aks=')) for value in arguments)
    kernel = (temporary / 'after/EFI/UniXNU/Payloads/kernel.macho').read_bytes()
    assert kernel == (DEVICE / 'out/run90-prelink/kernel.prelinked.macho').read_bytes()
    for marker in (b'OnePlus 15T / XNU PANIC / RUN90\0', b'OnePlus 15T / EARLY EXCEPTION / RUN90\0',
                   b'Fairlady Data: strict bounded persistent overlay v1\0'):
        assert marker in kernel
    seed = (temporary / 'after/EFI/UniXNU/Payloads/scratch-data.img').read_bytes()
    assert digest(seed) == 'f88c589516222aa19e44d6a7fae3b3b761d5640fd1b405886b721a68dd82842f'
    assert seed == (DEVICE / 'out/run58-data/ram-data.img').read_bytes()
    assert after['EFI/UniXNU/Payloads/kernel.macho.trustcache'] == 'eb1475f643f45a974ebd40596f6e2b1cdf40205d2ca3c6094d774886099399c3'
    adt = (temporary / 'after/EFI/UniXNU/Payloads/kernel.macho.adt').read_bytes()
    (ANALYSIS / 'kernel.macho.adt').write_bytes(adt)

report = dict(image_bytes=len(image), image_sha256=digest(image),
              source_kernel_sha256=digest((DEVICE / 'out/run90-build/fairlady/kernel/kernel.macho').read_bytes()),
              prelinked_kernel_sha256=digest(kernel), run89_changed_files=changed,
              correct_fairlady_uefi=True, unchanged_shim_fd_dtb_signature=True,
              unchanged_adt_seed_trust=True, only_argument_change='sheng-data-persist=1 -> 2',
              fat_files=after, hardware_tested=False)
(ANALYSIS / 'container-validation.json').write_text(json.dumps(report, indent=2) + '\n')
print('Run90 independent Android/FAT verification passed: ' + report['image_sha256'])
