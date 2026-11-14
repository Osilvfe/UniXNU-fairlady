#!/usr/bin/env python3
"""Check original-var inventory parsing and directory metadata comparisons."""
from pathlib import Path
import runpy
import unittest


audit = runpy.run_path(str(Path(__file__).with_name('audit-fairlady-initial-var.py')))


def record(path, mode='drwxr-xr-x', uid=0, gid=0, size=0, target=''):
    return (f'Path = {path}\nMode = {mode}\nUser ID = {uid}\nGroup ID = {gid}\n'
            f'Size = {size}\nSymbolic Link = {target}\n\n')


class InitialVarAuditTest(unittest.TestCase):
    def test_permissions(self):
        for text, expected in (('drwxr-x---', 0o750), ('drwx-wS--T', 0o3720),
                               ('drwxrwxrwt', 0o1777), ('-r--r--r--', 0o444)):
            self.assertEqual(audit['permissions'](text), expected)
        with self.assertRaises(ValueError):
            audit['permissions']('invalid')

    def test_excludes_apps_not_initial_assets(self):
        text = record('private/var/mobile') + record('private/var/staged_system_apps/App.app/file', '-rw-r--r--', size=100)
        text += record('private/var/MobileAsset/initial.plist', '-rw-r--r--', size=89)
        entries = audit['inventory'](text)
        self.assertEqual(len(entries), 2)
        self.assertEqual(entries['/private/var/MobileAsset/initial.plist']['size'], 89)

    def test_unsafe_duplicate_and_empty_rejected(self):
        for text in (record('private/var/../etc/passwd'), record('private/var/mobile') * 2, ''):
            with self.assertRaises(ValueError):
                audit['inventory'](text)

    def test_missing_contents_and_metadata_are_not_equivalence(self):
        text = record('private/var/mobile', 'drwx--x--x', 501, 501)
        text += record('private/var/db') + record('private/var/mobile/preferences.plist', '-rw-r--r--', 501, 501, 89)
        text += record('private/var/link', 'lrwxr-xr-x', target='/var/db/zoneinfo')
        source = ('native_owner_data_skeleton() { entries[] = {'
                  '{"/private/var/mobile", 0755, 501, 501}, {"/private/var/tmp", 01777, 0, 0}};'
                  'for (unsigned int index = 0; ;) {} }')
        result = audit['compare'](audit['inventory'](text), source)
        self.assertEqual(result['original_files'], 1)
        self.assertEqual(result['original_file_bytes'], 89)
        self.assertEqual(result['original_symlinks'], 1)
        self.assertEqual(result['missing_original_directories'], ['/private/var/db'])
        self.assertEqual(result['extra_skeleton_directories'], ['/private/var/tmp'])
        self.assertEqual(result['metadata_differences'][0]['original']['mode'], 0o711)
        self.assertFalse(result['data_equivalence_established'])


if __name__ == '__main__':
    unittest.main()
