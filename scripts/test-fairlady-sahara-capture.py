import json
from pathlib import Path
import runpy
import struct
import tempfile


CAPTURE = runpy.run_path(str(Path(__file__).with_name('capture-fairlady-sahara.py')))['SaharaCapture']


class Transport:
    def __init__(self, fail=False):
        self.commands = []
        self.zlp = False
        self.fail = fail
        self.header = struct.pack('<IIQQ', 16, 24, 0x2000, 64)
        self.table = struct.pack('<QQQ20s20s', 0, 0x3000, 12288, b'diagnostic', b'md_TZ_DIAG.BIN')
        self.pending = [struct.pack('<12I', 1, 48, 2, 1, 4096, 2, 0, 0, 0, 0, 0, 0)]
        self.payload = bytes(range(256)) * 48

    def write(self, packet):
        command, length = struct.unpack_from('<II', packet)
        assert len(packet) == length
        self.commands.append(command)
        if command == 2:
            self.pending.append(self.header)
        elif command == 17:
            address, count = struct.unpack_from('<QQ', packet, 8)
            assert not self.zlp
            data = self.table if address == 0x2000 else self.payload
            assert len(data) == count
            self.pending.append(data)
        elif command == 7:
            self.pending.append(struct.pack('<II', 8, 8))
        else:
            raise AssertionError(command)
        return len(packet)

    def read(self, count, timeout=30000):
        data = self.pending.pop(0)
        if self.fail and len(data) == len(self.payload):
            raise IOError('Modeled USB failure')
        if len(data) % 512 == 0:
            assert count > len(data)
        assert count >= len(data)
        return data


def main():
    with tempfile.TemporaryDirectory(prefix='fairlady-sahara-test-') as temporary:
        directory = Path(temporary)
        port = Transport()
        capture = CAPTURE(port, directory / 'normal')
        capture.collect()
        assert capture.verified
        integrity = json.loads((directory / 'normal/integrity-validation.json').read_text())
        assert integrity['all_sizes_and_sha256_reopened_verified']
        assert integrity['all_region_files_fsynced']
        assert port.commands == [2, 17, 17, 7]
        assert (directory / 'normal/md_TZ_DIAG.BIN').read_bytes() == port.payload
        assert json.loads((directory / 'normal/regions.json').read_text())[0]['bytes'] == 12288
        failed = Transport(fail=True)
        try:
            CAPTURE(failed, directory / 'failure').collect()
        except IOError:
            pass
        else:
            raise AssertionError('Missing read error')
        assert 7 not in failed.commands
        protected = Transport()
        try:
            CAPTURE(protected, directory / 'not-verified').send(7)
        except IOError:
            pass
        else:
            raise AssertionError('Reset allowed before verification')
        assert not protected.commands
        damaged = CAPTURE(Transport(), directory / 'damaged')
        def corrupt(regions):
            (damaged.output / 'md_TZ_DIAG.BIN').write_bytes(bytes(12288))
            CAPTURE.verify_saved(damaged, regions)
        damaged.verify_saved = corrupt
        try:
            damaged.collect()
        except IOError:
            pass
        else:
            raise AssertionError('Corrupted file passed reset gate')
        assert 7 not in damaged.transport.commands and not damaged.verified
        for name in (b'../bad', b'bad/name', b'bad\\name', b'.', b'..'):
            malformed = struct.pack('<QQQ20s20s', 0, 0x3000, 10, b'diagnostic', name)
            try:
                CAPTURE.regions(malformed)
            except ValueError:
                pass
            else:
                raise AssertionError(name)
    print('PASS: Sahara read-only protocol, 12KiB/ZLP-sized reads, saved manifest, final reset only after complete capture, failure and filename guards')


if __name__ == '__main__':
    main()
