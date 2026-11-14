import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import runpy

import fairlady_layout as layout


class WorkspaceLayout(unittest.TestCase):
    def test_relocation(self):
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / 'layout.json'
            old = str(layout.DEVICE / 'out/run69-build')
            new = str(layout.DEVICE / 'out/build-support/base')
            nested = old + '/fairlady/tree'
            destination = str(layout.DEVICE / 'out/build-support/sdk')
            path.write_text(json.dumps(dict(moves={old: new, nested: destination})))
            with patch.object(layout, 'LAYOUT', path):
                self.assertEqual(layout.relocate('-I' + nested + '/include'), '-I' + destination + '/include')
                self.assertEqual(layout.relocate('out/run69-build/fairlady/tree/source.c'), 'out/build-support/sdk/source.c')
                self.assertEqual(layout.relocate('-Wl,-force_load,' + old + '/a.a'), '-Wl,-force_load,' + new + '/a.a')
                self.assertEqual(layout.relocate(old + '-extra/a.o'), old + '-extra/a.o')
                self.assertEqual(layout.relocate({'arguments': [old + '/a.o', 1]}), {'arguments': [new + '/a.o', 1]})
                self.assertEqual(layout.resolve_path('out/run69-build/a.o'), Path(new) / 'a.o')
                self.assertEqual(layout.relocate('not/a/build/path'), 'not/a/build/path')

    def test_missing_map(self):
        with patch.object(layout, 'LAYOUT', Path('/nonexistent-fairlady-layout.json')):
            self.assertEqual(layout.relocate('out/run69-build'), 'out/run69-build')

    def test_replay_output_isolation(self):
        replay = runpy.run_path(str(layout.DEVICE / 'scripts/replay-fairlady-build.py'))
        redirect = replay['redirect_output']
        original = str(layout.resolve_path('out/run92-build/fairlady'))
        destination = layout.DEVICE / 'out/current/next/build/fairlady'
        self.assertEqual(redirect(original + '/kernel/kernel.macho', destination), str(destination / 'kernel/kernel.macho'))
        self.assertEqual(redirect('-Wl,-force_load,' + original + '/display/a.a', destination),
                         '-Wl,-force_load,' + str(destination / 'display/a.a'))
        self.assertEqual(redirect(original + '-other/kernel.macho', destination), original + '-other/kernel.macho')
        self.assertEqual(redirect(original, destination), str(destination))


if __name__ == '__main__':
    unittest.main()
