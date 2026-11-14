import hashlib
import json
from pathlib import Path
import runpy
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
PATCH = Path(__file__).resolve().parent
ANALYSIS = ROOT / 'out/current/run225/analysis'
SOURCE = PATCH / 'tu_knl_darwin.cc'


def main():
    method = runpy.run_path(str(PATCH / 'test.py'))['method']
    production = SOURCE.read_text()
    fixture = (PATCH / 'turnip-map-test.cpp').read_text()
    fixture = fixture.replace('@CALL@', method(production, 'static kern_return_t\ndw_call('))
    fixture = fixture.replace('@MAP@', method(production, 'static VkResult\ndarwin_bo_map('))
    source = ANALYSIS / 'turnip-map-test.cpp'
    source.write_text(fixture)
    target = ANALYSIS / 'turnip-map-test'
    subprocess.run(['/usr/bin/clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                    '-Wno-missing-designated-field-initializers', '-O1', '-g',
                    '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-I' + str(PATCH),
                    str(source), '-o', str(target)], check=True)
    result = subprocess.run([str(target)], capture_output=True, text=True, check=True)
    (ANALYSIS / 'turnip-map-test.log').write_text(result.stdout + result.stderr)
    with tempfile.TemporaryDirectory(prefix='turnip-original-', dir=ANALYSIS) as temporary:
        path = Path(temporary)
        (path / 'tu_knl_darwin.cc').write_bytes(SOURCE.read_bytes())
        subprocess.run(['git', 'apply', '--reverse', '--directory=' + str(path.relative_to(ROOT)),
                        str(PATCH / 'turnip-sync.patch')], cwd=ROOT, check=True)
        assert (path / 'tu_knl_darwin.cc').read_bytes() == (ROOT / 'out/build-support/run205/source/tu_knl_darwin.cc').read_bytes()
        subprocess.run(['git', 'apply', '--reverse', '--directory=' + str(path.relative_to(ROOT)),
                        str(PATCH / 'turnip-boot-error.patch')], cwd=ROOT, check=True)
        assert (path / 'tu_knl_darwin.cc').read_bytes() == (PATCH / 'reference/tu_knl_darwin.cc').read_bytes()
    library = ROOT / 'out/build-support/run225/turnip-ios/src/freedreno/vulkan/libvulkan_freedreno.dylib'
    exports = subprocess.check_output(['llvm-objdump', '--macho', '--exports-trie', str(library)], text=True)
    assert '_tu_fairlady_boot_error' in exports
    assert '_tu_fairlady_sync_counters' in exports
    assert 'dw_wait_calls' in production and 'dw_sync_signals' in production
    (ANALYSIS / 'turnip-map-tests.json').write_text(json.dumps(dict(asan_ubsan_passed=True,
        production_darwin_mapper_and_rpc_wrapper_executed=True, first_cpu_failure_immutable=True,
        exact_raw_lease_rpc_status_and_mapping_postconditions_preserved=True,
        short_successful_mapping_rolled_back_before_releasing_lease=True,
        failed_rollback_retains_original_cpu_lease=True, bounded_real_export_linked=True, fence_wait_counters_linked=True,
        original_turnip_source_except_exact_patch_byte_preserved=True,
        actual_ios_iokit_mig_and_gpu_not_executed=True,
        source_sha256=hashlib.sha256(SOURCE.read_bytes()).hexdigest()), indent=2) + '\n')
    print(result.stdout, end='', flush=True)


if __name__ == '__main__':
    main()
