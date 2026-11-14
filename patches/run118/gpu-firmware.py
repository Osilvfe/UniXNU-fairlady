import hashlib
import json
from pathlib import Path


DEVICE = Path(__file__).resolve().parents[2]
NAMES = ('gen80200_sqe.fw', 'gen80200_aqe.fw', 'gen80200_gmu.bin', 'gen80200_zap.mbn')
DEFAULT_SOURCE = DEVICE / 'out/inputs/gpu-firmware/21H461'
MIN_BYTES, MAX_BYTES = 64, 4 * 1024**2


def digest(raw):
    return hashlib.sha256(raw).hexdigest()


def inspect(directory):
    directory = Path(directory)
    report = dict(source=str(directory), provided=False, files={}, invalid=[], mmio_authorized=False,
                  acceleration_enabled=False, firmware_uploaded=False)
    if not directory.is_dir():
        report['reason'] = 'directory absent; run the adb pull commands in README.md'
        return report, []
    assets = []
    for name in NAMES:
        path = directory / name
        if not path.is_file():
            report['invalid'].append({'name': name, 'reason': 'missing'})
            continue
        raw = path.read_bytes()
        if not MIN_BYTES <= len(raw) <= MAX_BYTES:
            report['invalid'].append({'name': name, 'reason': 'size', 'bytes': len(raw)})
            continue
        report['files'][name] = dict(bytes=len(raw), sha256=digest(raw), magic=raw[:16].hex())
        assets.append((name, raw))
    report['provided'] = len(assets) == len(NAMES) and not report['invalid']
    if not report['provided']:
        report.setdefault('reason', 'incomplete firmware set; nothing is embedded')
        return report, []
    report['elf_magic_every_file'] = all(raw[:4] == b'\x7fELF' for _, raw in assets)
    return report, assets


def generate(assets, path):
    lines = ['#include "fairlady/FairladyGpuPreflight.h"', '']
    if not assets:
        lines += ['extern "C" {',
                  'extern const FairladyGpuFirmware fairlady_gpu_firmware[1] __attribute__((used)) = {{nullptr, nullptr, 0}};',
                  'extern const size_t fairlady_gpu_firmware_count __attribute__((used)) = 0;',
                  '}',
                  '']
    else:
        for index, (_, raw) in enumerate(assets):
            lines.append('static const unsigned char firmware_%u[] __attribute__((aligned(4))) = {' % index)
            for offset in range(0, len(raw), 24):
                lines.append(','.join('0x%02x' % value for value in raw[offset:offset + 24]) + ',')
            lines.append('};')
        lines += ['extern "C" {',
                  'extern const FairladyGpuFirmware fairlady_gpu_firmware[] __attribute__((used)) = {']
        for index, (name, raw) in enumerate(assets):
            lines.append('    {"%s", firmware_%u, %u},' % (name, index, len(raw)))
        lines += ['};', 'extern const size_t fairlady_gpu_firmware_count __attribute__((used)) = %u;' % len(assets), '}', '']
    Path(path).write_text('\n'.join(lines))


def main(source=DEFAULT_SOURCE, output=None, report_path=None):
    source = Path(source)
    output = Path(output or (DEVICE / 'out/current/run112/build/fairlady/gpu/FirmwareBlobs.cpp'))
    report_path = Path(report_path or (DEVICE / 'out/current/run112/analysis/gpu-firmware.json'))
    report, assets = inspect(source)
    output.parent.mkdir(parents=True, exist_ok=True)
    report_path.parent.mkdir(parents=True, exist_ok=True)
    generate(assets, output)
    report['generated'] = str(output)
    report['embedded_assets'] = len(assets)
    report_path.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))
    return report


if __name__ == '__main__':
    main()
