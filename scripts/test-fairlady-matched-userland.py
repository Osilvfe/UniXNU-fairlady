#!/usr/bin/env python3
"""Offline checks of the matched-userland downloader and output guards."""
import copy
import hashlib
import io
from pathlib import Path
import runpy
import tempfile
import unittest
from unittest.mock import patch
import zipfile


DEVICE = Path(__file__).resolve().parents[1]
builder = runpy.run_path(str(DEVICE / 'scripts/build-fairlady-matched-userland.py'))


class RemoteBytes(io.BytesIO):
    url = 'https://example.invalid/fixture.ipsw'

    def __init__(self, content):
        super().__init__(content)
        self.size = len(content)


class MatchedUserland(unittest.TestCase):
    def test_exact_identity(self):
        spec = dict(product='iPad7,1', device_class='j120ap', chip_id=0x8011, board_id=12)
        identity = {'Info': {'DeviceClass': 'j120ap', 'RestoreBehavior': 'Erase'},
                    'ApChipID': '0x8011', 'ApBoardID': '0x0C'}
        manifest = dict(ProductVersion='17.7.11', ProductBuildVersion='21H461',
                        SupportedProductTypes=['iPad7,1'], BuildIdentities=[identity])
        self.assertEqual(builder['identity_for'](manifest, spec), identity)
        for key, value in (('ProductVersion', '16.7.16'), ('ProductBuildVersion', '20H392'),
                           ('SupportedProductTypes', ['iPhone10,3']), ('BuildIdentities', []),
                           ('BuildIdentities', [identity, identity])):
            changed = copy.deepcopy(manifest)
            changed[key] = value
            with self.assertRaises(ValueError):
                builder['identity_for'](changed, spec)

    def test_range_checks(self):
        response = type('Response', (), {'status_code': 206, 'headers': {'Content-Range': 'bytes 4-7/10'},
                                        'content': b'abcd', 'raise_for_status': lambda self: None})()
        with patch.object(builder['requests'], 'get', return_value=response), patch.object(builder['time'], 'sleep'):
            self.assertEqual(builder['get_range']('https://example.invalid', 4, 4, 10), b'abcd')
            for status, header, data in ((200, 'bytes 4-7/10', b'abcd'), (206, 'bytes 0-3/10', b'abcd'),
                                         (206, 'bytes 4-7/11', b'abcd'), (206, 'bytes 4-7/10', b'abc')):
                response.status_code, response.headers['Content-Range'], response.content = status, header, data
                with self.assertRaises(ValueError):
                    builder['get_range']('https://example.invalid', 4, 4, 10)
        for first, length in ((-1, 1), (10, 1), (0, 0), (9, 2)):
            with self.assertRaises(ValueError):
                builder['get_range']('https://example.invalid', first, length, 10)

    def test_zip_extraction_and_pin(self):
        for compression in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED):
            stream = io.BytesIO()
            content = bytes(range(256)) * 32
            with zipfile.ZipFile(stream, 'w', compression=compression) as archive:
                archive.writestr('Firmware/fixture.dmg', content)
            packed = stream.getvalue()
            source = RemoteBytes(packed)
            archive = zipfile.ZipFile(source)
            namespace = builder['extract_member'].__globals__
            with tempfile.TemporaryDirectory() as directory, patch.dict(namespace, get_range=lambda url, first, count, total: packed[first:first + count]):
                cache = Path(directory)
                target = builder['extract_member'](source, archive, 'OS', 'Firmware/fixture.dmg',
                                                  hashlib.sha256(content).hexdigest(), cache, 2)
                self.assertEqual(target.read_bytes(), content)
                target.write_bytes(b'x' * len(content))
                for expected in (None, hashlib.sha256(content).hexdigest()):
                    with self.assertRaises(ValueError):
                        builder['extract_member'](source, archive, 'OS', 'Firmware/fixture.dmg', expected, cache, 2)

    def test_manifest_digest(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / 'trustcache'
            path.write_bytes(b'original')
            identity = {'Manifest': {'StaticTrustCache': {'Digest': hashlib.sha384(b'original').digest()}}}
            result = builder['verify_components']({'StaticTrustCache': path}, identity)
            self.assertTrue(result['StaticTrustCache']['matched'])
            path.write_bytes(b'modified')
            with self.assertRaises(ValueError):
                builder['verify_components']({'StaticTrustCache': path}, identity)

    def test_output_overwrite_refused(self):
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory) / 'existing.img'
            output.write_bytes(b'preserve')
            with self.assertRaises(ValueError):
                builder['build_root']([], output, output.with_suffix('.json'), {}, {}, '')
            self.assertEqual(output.read_bytes(), b'preserve')

    def test_window_selection_refused(self):
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory) / 'new.img'
            with self.assertRaises(ValueError):
                builder['build_root']([], output, output.with_suffix('.json'), {}, {}, '')
            self.assertFalse(output.exists())


if __name__ == '__main__':
    unittest.main()
