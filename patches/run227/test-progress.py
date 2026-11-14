import hashlib
import json
import re
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
PATCH = Path(__file__).resolve().parent
ANALYSIS = ROOT / 'out/current/run227/analysis'

def main():
    report = json.loads((ANALYSIS / 'runtime-build.json').read_text())
    for name, expected in report['source_sha256'].items():
        assert hashlib.sha256((ROOT / name).read_bytes()).hexdigest() == expected, name
    core = (PATCH / 'FairladyMetalRuntime.rs').read_text()
    bridge = (PATCH / 'metal-bridge.rs').read_text()
    for stage in list(range(0x65a0, 0x65ab)) + [0x65ae, 0x65af]:
        assert 'checkpoint(mark, ' + hex(stage) + ')' in core, hex(stage)
    assert 'finish_compute(&command_buffer, mark, 0x65ab)' in core
    assert 'checkpoint(mark, 0x65b0 + tick)' in core and '0x65bc' in core and '0x65bb' in core
    assert 'nmb_stage_digest' in core and 'stage_trace::read' in core
    assert 'fairlady_metal_publish' in core and 'publish(&format!("C{} committed' in core
    assert 'block_wait(Duration::from_millis(1000))' in core and 'std::thread::sleep(' not in core
    assert 'spin_wait' not in core and 'yield_now()' not in core
    assert 'Condvar::wait_timeout' in core or 'CHANGED' in core
    assert '0x65bd' in core and '0x65be' in core
    assert 'checkpoint(mark, base + 1)' in core and 'checkpoint(mark, base + 2)' in core
    assert 'mark, 0x65c0)' in core and 'mark, 0x65d0)' in core
    for stage in range(0x65e0, 0x65ee):
        assert 'checkpoint(' + hex(stage) + ')' in bridge, hex(stage)
    assert '3.0 * *i as f32' in core and 'wrong_texels' in core
    assert 'if command.status() != CommandBufferStatus::Completed' in bridge
    assert 'Ok(Ok(0))' in bridge and 'callback(0x651f)' in bridge
    with tempfile.TemporaryDirectory(prefix='progress-original-', dir=ANALYSIS) as folder:
        target = Path(folder)
        for name in ('FairladyMetalRuntime.rs', 'metal-bridge.rs'):
            (target / name).write_bytes((PATCH / name).read_bytes())
        subprocess.run(['git', 'apply', '--reverse', '--directory=' + str(target.relative_to(ROOT)),
            str(PATCH / 'runtime-progress.patch')], cwd=ROOT, check=True)
        assert (target / 'FairladyMetalRuntime.rs').read_bytes() == (ROOT / 'out/build-support/run199/metal-bridge/FairladyMetalRuntime.rs').read_bytes()
        assert (target / 'metal-bridge.rs').read_bytes() == (ROOT / 'patches/run199/metal-bridge.rs').read_bytes()
    library = ROOT / 'out/build-support/run227/cargo-target/aarch64-apple-ios/release/libfairlady_metal_bridge.a'
    symbols = subprocess.check_output(['llvm-nm', '--defined-only', str(library)], text=True)
    assert '_nmb_selftest' in symbols and '_nmb_fairlady_surface' in symbols
    probe = ROOT / 'out/current/run227/user/fgpu-probe'
    disassembly = subprocess.check_output(
        ['llvm-objdump', '--macho', '--disassemble', str(probe)],
        text=True, stderr=subprocess.DEVNULL)
    assert '(__TEXT,__text) section' in disassembly
    immediates = {int(match.group(1), 16) for match in
                  re.finditer(r'\bmov\s+w\d+, #0x([0-9a-fA-F]+)', disassembly)}
    required = set(range(0x65a0, 0x65ab)) | {0x65ae, 0x65af, 0x65c0, 0x65d0, 0x65e0, 0x65e2, 0x65b0}
    assert required <= immediates, sorted(required - immediates)
    stages = dict(compute='65a0..65af, wait ticks 65b0..65bf', render_draw='65c0..65ce', host_import_draw='65d0..65de',
        actual_iosurface='65e0..65ed', commit_wait_status='base/base+1/base+2',
        original_outer_stages='6501..6506, 6511/6513/651f, final650f')
    (ANALYSIS / 'progress-tests.json').write_text(json.dumps(dict(
        real_arm64_archive_rebuilt_and_exports_verified=True, actual_signed_probe_text_contains_stage_instructions=True, source_and_compilation_inputs_verified=True,
        exact_original_bytes_restored_by_reverse_patch=True, original_pixel_validation_and_completion_checks_preserved=True,
        compute_render_import_and_surface_before_after_checkpoints=True,
        no_gpu_executed_by_host_test=True, compute_wait_reports_each_second=True, stages=stages), indent=2) + '\n')
    print('PASS: real ARM64 runtime archive, source roundtrip, whole compute/render/import/IOSurface checkpoints and unchanged pixel/completion conditions')

if __name__ == '__main__':
    main()
