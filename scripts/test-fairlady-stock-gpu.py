import hashlib
import json
from pathlib import Path
import runpy
import shlex
import subprocess
import tempfile


MODULE = runpy.run_path(str(Path(__file__).with_name('collect-fairlady-stock-gpu.py')))


class Runner:
    def __init__(self, connected=True, root=False):
        self.commands = []
        self.connected = connected
        self.root = root

    def __call__(self, command, **options):
        assert options == dict(stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=12, check=False)
        self.commands.append(command)
        if command[-1] == 'get-state':
            return subprocess.CompletedProcess(command, 0 if self.connected else 1,
                                               b'device\n' if self.connected else b'', b'')
        remote = command[-1]
        if self.root:
            parsed = shlex.split(remote)
            assert parsed[:2] == ['su', '-c'] and len(parsed) == 3
            remote = parsed[2]
        if remote.endswith('/gpuclk'):
            return subprocess.CompletedProcess(command, 1, b'', b'Permission denied\n')
        if remote.endswith('/gpubusy'):
            raise subprocess.TimeoutExpired(command, options['timeout'], output=b'partial')
        if remote == 'dmesg':
            stdout = b'private unrelated log\n\x1b[32mkgsl healthy\x1b[0m\n'
        elif remote.endswith('/iommus'):
            stdout = bytes.fromhex('000003860000000000000000')
        else:
            stdout = b'captured\n'
        return subprocess.CompletedProcess(command, 0, stdout, b'')


def verify(directory):
    manifest = json.loads((directory / 'manifest.json').read_text())
    for item in manifest['items']:
        for kind in ('stdout', 'stderr'):
            metadata = item[kind]
            raw = (directory / metadata['path']).read_bytes()
            assert len(raw) == metadata['bytes']
            assert hashlib.sha256(raw).hexdigest() == metadata['sha256']
    return manifest


def main():
    requests = MODULE['REQUESTS']
    assert len({name for name, _ in requests}) == len(requests)
    for _, remote in requests:
        assert remote.startswith(('for property in ', 'id -u', 'uname -a', 'ls -la -- ',
                                  'cat -- ', 'find ', 'dmesg'))
        for forbidden in ('/dev/mem', '/registers', 'postmortem', 'force_panic',
                          'setprop', 'reboot', 'fastboot', 'adb root', ' >', 'tee ', 'mount '):
            assert forbidden not in remote
        if 'snapshot' in remote:
            assert remote == 'ls -la -- /sys/class/kgsl/kgsl-3d0/snapshot/'
    with tempfile.TemporaryDirectory(prefix='stock-gpu-test-') as temporary:
        root = Path(temporary)
        runner = Runner()
        assert MODULE['collect'](root / 'normal', serial='explicit-device', runner=runner) == 0
        report = verify(root / 'normal')
        assert report['completed'] and report['explicit_serial'] and not report['explicit_su']
        assert not report['device_writes_requested'] and not report['raw_register_access']
        assert len(report['items']) == len(requests) + 1
        assert set(report['unavailable']) == {'kgsl-gpuclk', 'kgsl-gpubusy'}
        assert (root / 'normal/gpu-dmesg.stdout').read_bytes() == b'kgsl healthy\n'
        assert (root / 'normal/dt-gfx3d_user.stdout').read_bytes() == bytes.fromhex('000003860000000000000000')
        for command in runner.commands:
            assert command[:3] == ['adb', '-s', 'explicit-device']
            assert 'su -c' not in command[-1]
        before = len(runner.commands)
        try:
            MODULE['collect'](root / 'normal', runner=runner)
        except FileExistsError:
            pass
        else:
            raise AssertionError('Overwrote an evidence directory')
        assert len(runner.commands) == before
        disconnected = Runner(connected=False)
        assert MODULE['collect'](root / 'disconnected', runner=disconnected) == 2
        assert len(disconnected.commands) == 1 and not verify(root / 'disconnected')['completed']
        authorized = Runner(root=True)
        assert MODULE['collect'](root / 'root', superuser=True, runner=authorized) == 0
        assert verify(root / 'root')['explicit_su']
    print('PASS: fixed read-only requests, explicit su only, unavailable/timeout evidence, binary and hashes preserved, no overwrites or device writes')


if __name__ == '__main__':
    main()
