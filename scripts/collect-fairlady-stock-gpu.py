import argparse
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path
import re
import shlex
import subprocess


DEVICE = Path(__file__).resolve().parents[1]
PROPERTIES = ('ro.product.model', 'ro.product.device', 'ro.soc.model',
              'ro.build.fingerprint', 'ro.vendor.build.fingerprint', 'ro.boot.hardware',
              'ro.boot.hardware.cpu.pagesize')
ATTRIBUTES = ('gpu_model', 'gpuclk', 'gpubusy', 'num_pwrlevels', 'pwrlevels',
              'active_pwrlevel', 'default_pwrlevel', 'min_pwrlevel', 'max_pwrlevel',
              'reset_count', 'ft_pagefault_policy', 'hwcg', 'ifpc', 'acd', 'lpac',
              'hwsched', 'force_clk_on', 'force_bus_on', 'force_rail_on',
              'gpu_available_frequencies', 'freq_table_mhz', 'clock_mhz',
              'gpufaults', 'pagefaults', 'preemption', 'preempt_info',
              'gpu_llc_slice_enable', 'gpuhtw_llc_slice_enable', 'gmu_ab', 'clx')
REQUESTS = (
    ('identity', 'for property in ' + ' '.join(PROPERTIES) +
     '; do printf "%s=" "$property"; getprop "$property"; done'),
    ('uid', 'id -u'),
    ('kernel', 'uname -a'),
    ('kgsl-sysfs-directory', 'ls -la -- /sys/class/kgsl/kgsl-3d0/'),
    ('kgsl-debugfs-directory', 'ls -la -- /sys/kernel/debug/kgsl/kgsl-3d0/'),
    ('kgsl-snapshot-directory', 'ls -la -- /sys/class/kgsl/kgsl-3d0/snapshot/'),
    ('clk-summary', 'cat -- /sys/kernel/debug/clk/clk_summary'),
    ('regulator-summary', 'cat -- /sys/kernel/debug/regulator/regulator_summary'),
    ('iommu-groups', 'find /sys/kernel/iommu_groups -maxdepth 3 -type l -print'),
    ('gpu-dmesg', 'dmesg'),
) + tuple(('kgsl-' + name, 'cat -- /sys/class/kgsl/kgsl-3d0/' + name) for name in ATTRIBUTES) + tuple(
    ('dt-' + name, 'cat -- /proc/device-tree/soc/qcom,kgsl-iommu@3da0000/' + name + '/iommus')
    for name in ('gfx3d_user', 'gfx3d_lpac', 'gfx3d_secure'))
ANSI = re.compile(rb'\x1b\[[0-?]*[ -/]*[@-~]')
GPU_LOG = re.compile(rb'kgsl|adreno|gmu|gen80200|3da0000|3d00000', re.I)


def encoded(value):
    return value.encode() if isinstance(value, str) else value or b''


def capture(prefix, command, timeout, runner):
    try:
        result = runner(prefix + command, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                        timeout=timeout, check=False)
        return result.returncode, encoded(result.stdout), encoded(result.stderr), False
    except subprocess.TimeoutExpired as error:
        return None, encoded(error.stdout), encoded(error.stderr), True
    except OSError as error:
        return None, b'', str(error).encode(), False


def collect(output, adb='adb', serial=None, superuser=False, timeout=12, runner=subprocess.run):
    output = Path(output)
    output.mkdir(parents=True, exist_ok=False)
    prefix = [adb] + (['-s', serial] if serial else [])
    manifest = dict(schema=1, started_utc=datetime.now(timezone.utc).isoformat(),
                    explicit_serial=bool(serial), explicit_su=superuser, items=[],
                    raw_register_access=False, device_writes_requested=False,
                    reboot_requested=False, gpu_rendering_qualified=False, completed=False)

    def save(name, command, code, stdout, stderr, timed_out):
        item = dict(name=name, command=command, returncode=code, timed_out=timed_out,
                    status='timeout' if timed_out else 'ok' if code == 0 else 'unavailable')
        for suffix, raw in (('stdout', stdout), ('stderr', stderr)):
            filename = name + '.' + suffix
            (output / filename).write_bytes(raw)
            assert (output / filename).read_bytes() == raw
            item[suffix] = dict(path=filename, bytes=len(raw), sha256=hashlib.sha256(raw).hexdigest())
        manifest['items'].append(item)
        (output / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')

    code, stdout, stderr, timed_out = capture(prefix, ['get-state'], timeout, runner)
    save('connection', 'adb get-state', code, stdout, stderr, timed_out)
    if code != 0 or stdout.strip() != b'device':
        return 2
    for name, remote in REQUESTS:
        command = 'su -c ' + shlex.quote(remote) if superuser else remote
        code, stdout, stderr, timed_out = capture(prefix, ['shell', command], timeout, runner)
        if name == 'gpu-dmesg':
            lines = ANSI.sub(b'', stdout).splitlines()
            stdout = b'\n'.join(line for line in lines if GPU_LOG.search(line))
            if stdout:
                stdout += b'\n'
        save(name, remote, code, stdout, stderr, timed_out)
    manifest['completed'] = True
    manifest['finished_utc'] = datetime.now(timezone.utc).isoformat()
    manifest['unavailable'] = [item['name'] for item in manifest['items'] if item['status'] != 'ok']
    (output / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    return 0


def main():
    parser = argparse.ArgumentParser(description='Collect exported stock GPU facts without raw MMIO or device writes')
    parser.add_argument('--adb', default='adb')
    parser.add_argument('--serial')
    parser.add_argument('--su', action='store_true', help='Use an already authorized Android su; never adb root')
    parser.add_argument('--timeout', type=float, default=12)
    parser.add_argument('--output', type=Path)
    arguments = parser.parse_args()
    if not 0 < arguments.timeout <= 60:
        parser.error('--timeout must be in (0, 60] seconds')
    stamp = datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%S%fZ')
    output = arguments.output or DEVICE / 'out/current/run160/analysis' / ('stock-gpu-' + stamp)
    result = collect(output, arguments.adb, arguments.serial, arguments.su, arguments.timeout)
    print(output / 'manifest.json')
    return result


if __name__ == '__main__':
    raise SystemExit(main())
