import argparse
import hashlib
import json
from pathlib import Path
import subprocess


def main():
    parser = argparse.ArgumentParser(description='Read-only touch/GPU evidence capture from an already running Android; never reboot or flash')
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--serial')
    arguments = parser.parse_args()
    if arguments.output.exists(): raise ValueError('Refuse to overwrite a capture directory')
    devices = subprocess.check_output(['adb', 'devices'], text=True).splitlines()[1:]
    attached = [line.split()[0] for line in devices if len(line.split()) == 2 and line.split()[1] == 'device']
    if arguments.serial:
        if arguments.serial not in attached: raise ValueError('Selected ADB device is not ready')
        prefix = ['adb', '-s', arguments.serial]
    else:
        if len(attached) != 1: raise ValueError('Exactly one authorized Android ADB device is required')
        prefix = ['adb', '-s', attached[0]]
    arguments.output.mkdir(parents=True)
    records = []

    def capture(name, command):
        try:
            result = subprocess.run(prefix + command, capture_output=True, timeout=20)
        except subprocess.TimeoutExpired as error:
            result = subprocess.CompletedProcess(prefix + command, 124, error.stdout or b'', b'ADB read timed out')
        raw = result.stdout
        path = arguments.output / name
        if not result.returncode and raw: path.write_bytes(raw)
        records.append(dict(file=name, command=command, status=result.returncode, bytes=len(raw),
                            sha256=hashlib.sha256(raw).hexdigest(), stderr=result.stderr.decode(errors='replace')[:512]))
        return result.returncode == 0 and bool(raw)

    capture('soc-platform.txt', ['shell', 'getprop', 'ro.board.platform'])
    capture('product-device.txt', ['shell', 'getprop', 'ro.product.device'])
    capture('input-devices.txt', ['exec-out', 'cat', '/proc/bus/input/devices'])
    capture('input-capabilities.txt', ['shell', 'getevent', '-lp'])
    for name in ('gpu_model', 'chipid', 'gpubusy', 'gpuclk', 'gmemsize'):
        capture('kgsl-' + name + '.txt', ['exec-out', 'cat', '/sys/class/kgsl/kgsl-3d0/' + name])
    for name in ('gen80200_aqe.fw', 'gen80200_sqe.fw', 'gen80200_gmu.bin', 'gen80200_zap.mbn'):
        for directory in ('/vendor/firmware', '/vendor/firmware_mnt/image', '/odm/firmware'):
            if capture(name, ['exec-out', 'cat', directory + '/' + name]): break
    manifest = dict(read_only=True, rebooted=False, flashed=False, rooted_commands=False,
                    collection_only_not_runtime_gpu_qualification=True, records=records)
    (arguments.output / 'capture.json').write_text(json.dumps(manifest, indent=2) + '\n')
    print('Read-only capture complete; permission/missing-file failures are recorded, not treated as successful captures')


if __name__ == '__main__':
    main()
