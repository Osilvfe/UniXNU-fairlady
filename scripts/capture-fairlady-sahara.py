import argparse
import hashlib
import json
import os
from pathlib import Path
import struct
import time


class SaharaCapture:
    def __init__(self, transport, output):
        self.transport = transport
        self.output = Path(output)
        self.events = []
        self.completed = []
        self.verified = False

    def record(self, event, **fields):
        self.events.append(dict(event=event, **fields))
        (self.output / 'capture-events.json').write_text(json.dumps(self.events, indent=2) + '\n')

    def send(self, command, payload=b''):
        if command not in (2, 7, 12, 17):
            raise ValueError('Only Sahara memory-debug negotiation, reads and final reset are allowed')
        if command == 7 and not self.verified:
            raise IOError('Refuse reset before complete readback and fsync')
        packet = struct.pack('<II', command, 8 + len(payload)) + payload
        if self.transport.write(packet) != len(packet):
            raise IOError('Incomplete Sahara command write')

    def control(self):
        packet = self.transport.read(4096)
        if len(packet) < 8:
            raise IOError('Incomplete Sahara control packet')
        command, count = struct.unpack_from('<II', packet)
        if count != len(packet):
            raise IOError('Invalid Sahara control packet length')
        return command, packet

    def memory(self, address, count):
        if not count or count > 1024 * 1024 or address < 0 or address + count > 1 << 64:
            raise ValueError('Invalid bounded memory request')
        self.send(17, struct.pack('<QQ', address, count))
        chunks = []
        remaining = count
        while remaining:
            data = self.transport.read(remaining + 512)
            if not data or len(data) > remaining:
                raise IOError('Unexpected memory-debug response length')
            chunks.append(data)
            remaining -= len(data)
        return b''.join(chunks)

    @staticmethod
    def regions(raw):
        if not raw or len(raw) > 65536 or len(raw) % 64:
            raise ValueError('Invalid memory-debug table')
        result = []
        used = set()
        for offset in range(0, len(raw), 64):
            kind, address, count, description, filename = struct.unpack_from('<QQQ20s20s', raw, offset)
            name = filename.split(b'\0', 1)[0].decode('ascii')
            label = description.split(b'\0', 1)[0].decode('ascii')
            if not name or name in ('.', '..') or '/' in name or '\\' in name or name in used:
                raise ValueError('Unsafe or duplicate region filename')
            if count > 64 * 1024 * 1024 or address + count > 1 << 64:
                raise ValueError('Oversized or invalid region')
            result.append(dict(name=name, description=label, address=address, bytes=count, kind=kind))
            used.add(name)
        if sum(region['bytes'] for region in result) > 256 * 1024 * 1024:
            raise ValueError('Dump exceeds 256 MiB safety limit')
        return result

    def collect(self, resume=False):
        self.output.mkdir(parents=True, exist_ok=True)
        if (self.output / 'regions.json').exists():
            raise FileExistsError('Refuse to overwrite a capture')
        if resume:
            try:
                pending = self.transport.read(4096, timeout=100)
            except TimeoutError:
                pending = b''
            if pending:
                (self.output / 'pending-control.bin').write_bytes(pending)
                self.record('pending-packet-saved', bytes=len(pending))
            self.send(12, struct.pack('<I', 2))
            self.record('memory-debug-mode-requested')
        command, packet = self.control()
        if command == 1:
            if len(packet) != 48 or struct.unpack_from('<I', packet, 20)[0] != 2:
                raise IOError('Device is not in Sahara memory debug mode')
            self.send(2, struct.pack('<10I', 2, 1, 0, 2, 0, 0, 0, 0, 0, 0))
            command, packet = self.control()
        if command != 16 or len(packet) != 24:
            raise IOError('Expected 64-bit Sahara memory-debug advertisement')
        address, count = struct.unpack_from('<QQ', packet, 8)
        if not count or count > 65536 or count % 64:
            raise ValueError('Invalid debug-table advertisement')
        table = self.memory(address, count)
        (self.output / 'memory-table.bin').write_bytes(table)
        regions = self.regions(table)
        (self.output / 'regions.json').write_text(json.dumps(regions, indent=2) + '\n')
        self.record('region-table-saved', regions=len(regions), total_bytes=sum(region['bytes'] for region in regions))
        for region in regions:
            path = self.output / region['name']
            if path.exists() or path.with_suffix(path.suffix + '.partial').exists():
                raise FileExistsError(path)
            temporary = path.with_suffix(path.suffix + '.partial')
            digest = hashlib.sha256()
            with temporary.open('xb') as output:
                for offset in range(0, region['bytes'], 1024 * 1024):
                    data = self.memory(region['address'] + offset, min(1024 * 1024, region['bytes'] - offset))
                    output.write(data)
                    digest.update(data)
            temporary.rename(path)
            self.completed.append(dict(**region, sha256=digest.hexdigest()))
            (self.output / 'downloaded.json').write_text(json.dumps(self.completed, indent=2) + '\n')
            print(region['name'], region['bytes'], 'saved', flush=True)
        self.record('all-regions-saved', regions=len(self.completed))
        self.verify_saved(regions)
        self.send(7)
        try:
            command, packet = self.control()
            self.record('final-reset-response', command=command, bytes=len(packet))
        except (IOError, TimeoutError) as error:
            self.record('final-reset-disconnect', detail=str(error))
        return regions

    def verify_saved(self, regions):
        if len(self.completed) != len(regions):
            raise IOError('Incomplete capture')
        for entry, expected in zip(self.completed, regions):
            if {key: value for key, value in entry.items() if key != 'sha256'} != expected:
                raise IOError('Capture manifest mismatch')
            path = self.output / entry['name']
            if path.is_symlink() or path.stat().st_size != entry['bytes']:
                raise IOError('Saved region size mismatch')
            with path.open('rb') as incoming:
                if hashlib.file_digest(incoming, 'sha256').hexdigest() != entry['sha256']:
                    raise IOError('Saved region hash mismatch')
                os.fsync(incoming.fileno())
        report = dict(region_count=len(regions), total_bytes=sum(entry['bytes'] for entry in regions),
                      all_sizes_and_sha256_reopened_verified=True, all_region_files_fsynced=True,
                      reset_permitted_only_after_verification=True,
                      downloaded_manifest_sha256=hashlib.sha256(
                          (self.output / 'downloaded.json').read_bytes()).hexdigest())
        (self.output / 'integrity-validation.json').write_text(json.dumps(report, indent=2) + '\n')
        self.record('files-verified-and-fsynced', regions=len(regions))
        for name in ('regions.json', 'downloaded.json', 'memory-table.bin',
                     'capture-events.json', 'integrity-validation.json'):
            with (self.output / name).open('rb') as incoming:
                os.fsync(incoming.fileno())
        for directory in (self.output, self.output.parent):
            descriptor = os.open(directory, os.O_RDONLY | os.O_DIRECTORY)
            try:
                os.fsync(descriptor)
            finally:
                os.close(descriptor)
        self.verified = True


class UsbTransport:
    def __init__(self):
        import usb.core
        import usb.util
        self.usb = usb
        self.device = usb.core.find(idVendor=0x05c6, idProduct=0x900e)
        if self.device is None:
            raise IOError('No 05c6:900e device found')
        interface = self.device.get_active_configuration()[(0, 0)]
        if self.device.is_kernel_driver_active(0):
            raise IOError('USB interface has an active kernel driver; refusing to detach it')
        endpoints = list(interface)
        incoming = [endpoint for endpoint in endpoints if endpoint.bEndpointAddress & 0x80]
        outgoing = [endpoint for endpoint in endpoints if not endpoint.bEndpointAddress & 0x80]
        if len(incoming) != 1 or len(outgoing) != 1 or incoming[0].wMaxPacketSize != 512:
            raise IOError('Unexpected Qualcomm memory-debug endpoints')
        self.incoming, self.outgoing = incoming[0], outgoing[0]
        usb.util.claim_interface(self.device, 0)

    def read(self, count, timeout=30000):
        try:
            return bytes(self.device.read(self.incoming.bEndpointAddress, count, timeout=timeout))
        except self.usb.core.USBTimeoutError as error:
            raise TimeoutError(str(error)) from error

    def write(self, packet):
        return self.device.write(self.outgoing.bEndpointAddress, packet, timeout=3000)

    def close(self):
        self.usb.util.dispose_resources(self.device)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--output', required=True, type=Path)
    parser.add_argument('--resume', action='store_true')
    arguments = parser.parse_args()
    arguments.output.mkdir(parents=True, exist_ok=True)
    transport = UsbTransport()
    capture = SaharaCapture(transport, arguments.output)
    try:
        capture.collect(resume=arguments.resume)
    except Exception as error:
        capture.record('capture-failed-without-reset', detail=str(error), saved_regions=len(capture.completed))
        raise
    finally:
        transport.close()


if __name__ == '__main__':
    main()
