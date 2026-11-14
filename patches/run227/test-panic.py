import json
import os
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PATCH = Path(__file__).resolve().parent
ANALYSIS = ROOT / 'out/current/run227/analysis'


def main():
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    source = PATCH / 'panic-record.rs'
    binary = ANALYSIS / 'panic-record-test'
    host = {key: value for key, value in os.environ.items()
            if key not in ('CCC_OVERRIDE_OPTIONS', 'CC', 'CXX', 'CFLAGS', 'CXXFLAGS', 'CROSS_EXTRA_FLAGS')}
    host['PATH'] = '/usr/bin:/bin'
    subprocess.run(['rustc', '--edition', '2021', '--test', str(source), '-o', str(binary)],
                   check=True, cwd=ANALYSIS, env=host, stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT)
    result = subprocess.run([str(binary), '--test-threads=1'], text=True, capture_output=True, check=True, env=host)
    assert '2 passed' in result.stdout, result.stdout
    core = (PATCH / 'FairladyMetalRuntime.rs').read_text()
    assert 'include!(env!("NMB_PANIC_SOURCE"));' in core
    assert 'panic_record::install();' in core and 'run.fail(0x65fe, panic_record::text())' in core
    assert 'panic_record::summary()' in core and 'format!("{panic} | {why}")' in core
    assert 'pub fn summary() -> Option<String>' in (PATCH / 'panic-record.rs').read_text()
    assert 'panic_record::checkpoint_stage(stage);' in core
    assert 'checkpoint(mark, 0x65b0 + tick);' in core and 'checkpoint(mark, 0x65bc);' in core
    build = json.loads((ANALYSIS / 'runtime-build.json').read_text())
    assert any(name.endswith('panic-record.rs') for name in build['source_sha256'])
    archive = ROOT / 'out/build-support/run227/cargo-target/aarch64-apple-ios/release/libfairlady_metal_bridge.a'
    symbols = subprocess.run(['llvm-nm', '--defined-only', str(archive)], text=True,
                             capture_output=True, check=True).stdout
    assert '_nmb_selftest' in symbols
    (ANALYSIS / 'panic-tests.json').write_text(json.dumps(dict(
        host_rust_tests_passed=2, first_panic_wins=True, payload_and_location_recorded=True,
        last_checkpoint_in_message=True, fixed_allocation_free_buffer=True,
        real_arm64_archive_rebuilt_with_panic_record=True, no_gpu_executed_by_host_test=True), indent=2) + '\n')
    print('PASS: first panic payload/location/last checkpoint recorded in a fixed buffer, host rust tests and real ARM64 archive verified')


if __name__ == '__main__':
    main()
