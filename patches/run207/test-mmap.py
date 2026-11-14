import hashlib
import json
from pathlib import Path
import runpy
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
PATCH = Path(__file__).resolve().parent
CURRENT = ROOT / 'out/current/run207'
ANALYSIS = CURRENT / 'analysis'


def main():
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    original = PATCH / 'reference/mac_file.c'
    assert hashlib.sha256(original.read_bytes()).hexdigest() == 'd09abe292f6a7720e955772c62fcd89e12dc78fcc64fe69c9182823ccfd9217d'
    modified = CURRENT / 'build/fairlady/security/mac_file.c'
    with tempfile.TemporaryDirectory(prefix='mac-original-', dir=ANALYSIS) as temporary:
        path = Path(temporary)
        (path / 'mac_file.c').write_bytes(modified.read_bytes())
        subprocess.run(['git', 'apply', '--reverse', '--directory=' + str(path.relative_to(ROOT)),
                        str(PATCH / 'library-mmap.patch')], cwd=ROOT, check=True)
        assert (path / 'mac_file.c').read_bytes() == original.read_bytes()
    method = runpy.run_path(str(PATCH / 'test.py'))['method']
    identity = method((PATCH / 'GpuProbeLaunch.c').read_text(), 'int fairlady_gpu_library_mmap_grant(')
    dispatch = method(modified.read_text(), 'int\nmac_file_check_mmap(')
    source = ANALYSIS / 'library-mmap-test.cpp'
    source.write_text((PATCH / 'library-mmap-test.cpp').read_text().replace('@IDENTITY@', identity).replace('@DISPATCH@', dispatch))
    target = ANALYSIS / 'library-mmap-test'
    subprocess.run(['/usr/bin/clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O1', '-g',
                    '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-DEAUTH=80',
                    '-include', 'initializer_list', '-I' + str(PATCH), str(source), '-o', str(target)], check=True)
    result = subprocess.run([str(target)], capture_output=True, text=True, check=True)
    (ANALYSIS / 'library-mmap-test.log').write_text(result.stdout + result.stderr)
    (ANALYSIS / 'library-mmap-tests.json').write_text(json.dumps(dict(asan_ubsan_passed=True,
        production_identity_and_mac_dispatch_tested=True, exact_current_signed_probe_authorization_unchanged=True,
        canonical_same_vnode_root_mode_size_mount_and_turnip_cdhash_checked=True,
        readonly_fd_private_file_mapping_only=True, jit_shared_anonymous_resilient_and_unknown_flags_rejected=True,
        non_sandbox_denials_and_protection_reductions_preserved=True, all_callbacks_called_once_in_both_orders=True,
        original_mmap_code_signature_and_vm_path_preserved=True, no_writable_executable_mapping_or_maximum=True,
        all_unrelated_mac_source_byte_preserved=True, ios_sandbox_dyld_and_hardware_not_host_executed=True), indent=2) + '\n')
    print(result.stdout, end='', flush=True)


if __name__ == '__main__':
    main()
