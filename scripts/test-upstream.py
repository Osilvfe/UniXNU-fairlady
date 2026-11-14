#!/usr/bin/env python3
"""Exercise isolated preparation and cache reuse against a local Git fixture."""
import hashlib
import runpy
import subprocess
import tempfile
import tomllib
import unittest
from pathlib import Path

DEVICE = Path(__file__).resolve().parents[1]
wrapper = runpy.run_path(str(DEVICE / 'unixnu'))
prepare = wrapper['prepare']
option_value = wrapper['option_value']
verify_file = wrapper['verify_file']


class UpstreamTest(unittest.TestCase):
    def test_owned_memory_and_quiet_boot_profile(self):
        board = tomllib.loads((DEVICE / 'board.toml').read_text())
        self.assertEqual(int(board['payload']['adt']['owned_memory_size'], 0), 0x100000000)
        self.assertEqual(int(board['payload']['dram_size'], 0), 0x100000000)
        self.assertNotIn('-enable_kprintf_spam', board['payload']['kernel_args'])
        self.assertIn('native-ufs-root=1', board['payload']['kernel_args'])

    def test_patch_isolation_reuse_and_failure(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            source, device = root / 'source', root / 'device'
            source.mkdir()
            (device / 'patches').mkdir(parents=True)

            def git(*args):
                return subprocess.check_output(['git', *args], cwd=source, text=True)

            git('init', '-q')
            (source / 'input').write_text('upstream\n')
            git('add', 'input')
            git('-c', 'user.name=Test', '-c', 'user.email=test@example.invalid', 'commit', '-qm', 'Fixture')
            (device / 'upstream.rev').write_text(git('rev-parse', 'HEAD'))
            (source / 'input').write_text('board\n')
            patch = device / 'patches/unixnu-source-kernel.patch'
            patch.write_text(git('diff'))
            git('restore', 'input')
            prepared = prepare(device, source)
            self.assertEqual((prepared / 'input').read_text(), 'board\n')
            self.assertEqual((source / 'input').read_text(), 'upstream\n')
            self.assertEqual(git('status', '--porcelain'), '')
            (prepared / 'input').write_text('local work\n')
            self.assertEqual(prepare(device, source), prepared)
            self.assertEqual((prepared / 'input').read_text(), 'local work\n')
            patch.write_text('invalid patch\n')
            with self.assertRaises(subprocess.CalledProcessError):
                prepare(device, source)
            self.assertEqual(list((device / '.cache').iterdir()), [prepared])
            self.assertEqual((source / 'input').read_text(), 'upstream\n')

    def test_board_enables_upstream_archive_builders(self):
        self.assertIn('CONFIG_XNU_BUILD_ARCHIVES=y', (DEVICE / 'configs/fairlady_defconfig').read_text())

    def test_ios16_registered_port_profile_has_source_patch(self):
        self.assertIn('CONFIG_XNU_IOS16_REGISTERED_PORTS=y', (DEVICE / 'configs/fairlady_defconfig').read_text())
        source = (DEVICE / 'patches/run54/ios16-registered-ports.patch').read_text()
        self.assertEqual(source.count('+#if LIBSYSCALL_INTERFACE || XNU_IOS16_REGISTERED_PORTS'), 2)
        self.assertIn('+MIGFLAGS += $(XNU_TASK_MIGFLAGS)', source)
        self.assertIn('+\tresult = _kernelrpc_mach_ports_register3(', source)

    def test_owner_boot_manifest_profile(self):
        config = (DEVICE / 'configs/fairlady_defconfig').read_text()
        for option in ('OWNER_BOOT_MANIFEST', 'OWNER_CACHE_STARTUP', 'OWNER_UNION_SYSTEMOS'):
            self.assertIn(f'CONFIG_XNU_{option}=y', config)

    def test_vnode_failure_trace_is_source_scoped(self):
        self.assertIn('CONFIG_XNU_VNODE_REF_TRACE=y', (DEVICE / 'configs/fairlady_defconfig').read_text())
        patch = (DEVICE / 'patches/run56/native-vnode-ref-failure-trace.patch').read_text()
        self.assertIn('+\t\tnative_vnode_rele_failure(vp, old_usecount - 1,', patch)
        self.assertIn('+\tunsigned int count = backtrace(frames, 8, NULL, &info);', patch)

    def test_keybag_observer_preserves_failure_policy(self):
        patch = (DEVICE / 'patches/run57/zzzf-keybag-reboot-observer.patch').read_text()
        self.assertIn('code != SYS_write && code != SYS_write_nocancel', patch)
        self.assertIn('strcmp(process->p_name, "keybagd")', patch)
        self.assertIn('result > arguments[2]', patch)
        self.assertIn('boot_progress_reboot(p->p_name, proc_getpid(p),', patch)
        self.assertNotIn('-\t\terror = reboot_kernel(', patch)

    def test_ram_data_profile_is_explicit_and_volatile(self):
        config = (DEVICE / 'configs/fairlady_defconfig').read_text()
        for option in ('NATIVE_RAM_BLOCK', 'NATIVE_AES', 'OWNER_DATA_MOUNT', 'OWNER_DATA_SKELETON'):
            self.assertIn(f'CONFIG_XNU_{option}=y', config)
        self.assertIn('CONFIG_XNU_OWNER_DATA_VOLUME_UUID="8CA847AE-AF2D-4A76-B018-88F186C08488"', config)
        self.assertIn('# CONFIG_XNU_SHENG_BOOT_POLICY is not set', config)
        board = tomllib.loads((DEVICE / 'board.toml').read_text())
        self.assertIn('-apfs_shared_datavolume', board['payload']['kernel_args'])
        self.assertIn('sheng-data-persist=0', board['payload']['kernel_args'])
        self.assertFalse(any(argument.startswith(('sheng-log=', 'sheng-aks=')) for argument in board['payload']['kernel_args']))

    def test_ram_data_includes_original_timezone_parent(self):
        patch = (DEVICE / 'patches/run59/zzzh-owner-data-timezone.patch').read_text()
        self.assertIn('+\t\t{"/private/var/db/timezone", 0755, 0, 0},', patch)
        self.assertEqual(sum(line.startswith('+') and not line.startswith('+++') for line in patch.splitlines()), 1)

    def test_boot_wrapper_checks_explicit_hashes(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / 'firmware.fd'
            path.write_bytes(b'approved')
            digest = hashlib.sha256(path.read_bytes()).hexdigest()
            self.assertEqual(verify_file(path, digest, 'firmware volume'), digest)
            with self.assertRaisesRegex(ValueError, 'is not the approved'):
                verify_file(path, '0' * 64, 'firmware volume')
        self.assertEqual(option_value(['--fd', 'a.fd'], '--fd'), 'a.fd')
        self.assertEqual(option_value(['--fd=b.fd'], '--fd'), 'b.fd')

    def test_source_kernel_enables_native_pan(self):
        self.assertIn('CONFIG_XNU_NATIVE_PAN=y', (DEVICE / 'configs/fairlady_defconfig').read_text())

    def test_source_kernel_enables_native_signature_hash_cache(self):
        self.assertIn('CONFIG_XNU_NATIVE_CS_HASH_CACHE=y', (DEVICE / 'configs/fairlady_defconfig').read_text())

    def test_source_kernel_initializes_trust_cache_runtime(self):
        self.assertIn('CONFIG_XNU_TRUST_CACHE_RUNTIME=y', (DEVICE / 'configs/fairlady_defconfig').read_text())

    def test_owner_init_exec_policy_is_explicit(self):
        self.assertIn('CONFIG_XNU_OWNER_INIT_EXEC_POLICY=y', (DEVICE / 'configs/fairlady_defconfig').read_text())
        kernel_driver = (DEVICE / 'out/linux-controller/scripts/unixnu/kernel.py').read_text()
        self.assertIn("'XNU_OWNER_INIT_EXEC_POLICY': '0'", kernel_driver)

    def test_owner_union_uses_fairlady_volumes_without_carrier(self):
        config = (DEVICE / 'configs/fairlady_defconfig').read_text()
        self.assertIn('CONFIG_XNU_OWNER_UNION_SYSTEMOS=y', config)
        self.assertNotIn('CONFIG_XNU_OWNER_CACHE_CARRIER=y', config)
        self.assertIn('CONFIG_XNU_OWNER_ROOT_VOLUME_UUID="DADD93F8-DBBF-4B17-A1DF-0F11E64172F7"', config)
        self.assertIn('CONFIG_XNU_OWNER_CACHE_VOLUME_UUID="96096B28-B6DC-4BC7-9D3A-2632A0FE53F1"', config)
        patch = (DEVICE / 'patches/run48/zzzc-owner-volume-identities.patch').read_text()
        self.assertIn('XNU_OWNER_ROOT_VOLUME_UUID', patch)
        self.assertIn('XNU_OWNER_CACHE_VOLUME_UUID', patch)


if __name__ == '__main__':
    unittest.main()
