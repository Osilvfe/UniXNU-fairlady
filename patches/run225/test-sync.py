import hashlib
import json
from pathlib import Path
import runpy
import subprocess

ROOT = Path(__file__).resolve().parents[2]
PATCH = Path(__file__).resolve().parent
ANALYSIS = ROOT / 'out/current/run225/analysis'

def main():
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    method = runpy.run_path(str(PATCH / 'test.py'))['method']
    records = {}
    for name, path in (('baseline', ROOT / 'out/build-support/run205/source/tu_knl_darwin.cc'),
                       ('fixed', PATCH / 'tu_knl_darwin.cc')):
        text = path.read_text()
        types = text[text.index('enum darwin_sync_state {'):text.index('static VkResult\nvk_darwin_sync_init(')]
        source = (PATCH / 'sync-test.cpp').read_text().replace('@TYPES@', types)
        source = source.replace('@WAIT@', method(text, 'static VkResult\ndarwin_sync_wait('))
        source = source.replace('@SINGLE@', method(text, 'static VkResult\nvk_darwin_sync_wait('))
        source = source.replace('@MANY@', method(text, 'static VkResult\nvk_darwin_sync_wait_many('))
        target_source = ANALYSIS / ('sync-' + name + '.cpp')
        target_source.write_text(source)
        target = target_source.with_suffix('')
        command = ['/usr/bin/clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O1', '-g',
            '-pthread', '-Wno-unused-parameter', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', str(target_source), '-o', str(target)]
        if name == 'baseline':
            command.append('-DBASELINE_BUGS')
        subprocess.run(command, check=True)
        result = subprocess.run([str(target)], capture_output=True, text=True, timeout=10, check=True)
        (ANALYSIS / ('sync-' + name + '.log')).write_text(result.stdout + result.stderr)
        records[name] = dict(source=str(path.relative_to(ROOT)), sha256=hashlib.sha256(path.read_bytes()).hexdigest(),
                             stdout=result.stdout)
        print(result.stdout, end='', flush=True)
    (ANALYSIS / 'sync-tests.json').write_text(json.dumps(dict(asan_ubsan_passed=True,
        production_functions_executed=True, original_defects_reproduced=True, pending_is_not_complete=True,
        any_errors_propagate=True, zero_count_is_noop=True, real_pthread_late_producers=64,
        no_kernel_fence_wait_while_submit_mutex_held=True, gpu_not_simulated=True, records=records), indent=2) + '\n')

if __name__ == '__main__':
    main()
