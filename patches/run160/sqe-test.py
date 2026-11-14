import hashlib
import json
from pathlib import Path
import subprocess
import tempfile


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
ANALYSIS = DEVICE / 'out/current/run160/analysis'
SOURCES = ('GpuSqeObserve.h', 'GpuExecSeq.h', 'GmuBoot.cpp', 'GpuStart.cpp', 'gpu-sqe-test.cpp')


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def audit():
    tests = json.loads((ANALYSIS / 'sqe-tests.json').read_text())
    assert tests['asan_ubsan_passed']
    for name, expected in tests['source_sha256'].items():
        assert digest(PATCHES / name) == expected, name
    changed = {'GpuStart.cpp', 'GpuSqeObserve.h', 'GmuBoot.cpp'}
    for path in (DEVICE / 'patches/run159').iterdir():
        if path.suffix in ('.h', '.cpp') and path.name not in changed and not path.name.endswith('-test.cpp'):
            assert path.read_bytes() == (PATCHES / path.name).read_bytes(), path.name
    adapter = (PATCHES / 'GmuBoot.cpp').read_text()
    assert 'gpuExecSequence(bootPort, bootPort.gpuMemory, report, gpuSqeObserve<Port>)' in adapter
    assert 'result == gpuSqeObserveHold || result == gpuSqeObserveUnlatched ?' in adapter
    snapshot = adapter.split('    bool snapshotGpu(FairladyGpuExecReport &state)\n    {\n', 1)[1].split('\n    }\n', 1)[0]
    assert 'FairladyGpuMemoryFault(gpuMemory, &state)' in snapshot
    assert 'state.gmuReset = read(gmuBootReset)' in snapshot and 'state.gmuReset == 0' in snapshot
    assert 'write(' not in snapshot and 'gpu.' not in snapshot
    original = (DEVICE / 'patches/run159/GmuBoot.cpp').read_text()
    restored = adapter.replace('    bool snapshotGpu(FairladyGpuExecReport &state)\n    {\n' + snapshot + '\n    }\n', '', 1)
    restored = restored.replace('return result == gpuSqeObserveHold || result == gpuSqeObserveUnlatched ?\n        kIOReturnNotReady :', 'return result == gpuSqeObserveHold ? kIOReturnNotReady :', 1)
    assert restored == original
    sequence = (PATCHES / 'GpuExecSeq.h').read_text()
    assert sequence.index('port.startGpuQueue(memory, state)') < sequence.index('if (observe) return observe(')
    assert sequence.index('if (observe) return observe(') < sequence.index('initialize, 11, 131')
    observe = (PATCHES / 'GpuSqeObserve.h').read_text()
    assert observe.count('port.gpu.write(') == 1 and 'port.gpu.write(0x815 * 4, 2)' in observe
    assert 'port.write(' not in observe and 'gpuCommand(' not in observe and 'apRing.submit' not in observe
    assert observe.count('port.read(0x815)') == 1
    store = observe.index('port.gpu.write(0x815')
    assert 'port.read(' not in observe[store:]
    assert observe.index('state.sqeBefore = port.read(0x815)') < observe.index('port.apPending = true') < store
    assert store < observe.index('port.fence();') < observe.index('state.sqeReturned = 1') < observe.index('gpuCheckpoint(36, 10')
    assert observe.count('port.gpu.read(') == 1
    assert observe.index('if (!port.gpuAccessReady())') < observe.index('state.sqeAfter = port.gpu.read(')
    assert '(state.sqeAfter && (state.sqeAfter & 3U) != 2U)' in observe
    assert 'state.result = state.sqeAfter ? gpuSqeObserveHold : gpuSqeObserveUnlatched' in observe
    assert 'if (!port.snapshotGpu(state))' in observe
    linux = (PATCHES / 'reference/linux-a8xx_gpu.c').read_text()
    assert 'gpu_write(gpu, REG_A8XX_CP_SQE_CNTL, 3);' in linux
    assert 'gpu_write(gpu, REG_A8XX_CP_SQE_CNTL, 1);' in linux
    assert 'port.gpuHealth(false)' in observe and 'budget = frequency;' in observe
    vendor = (PATCHES / 'reference/adreno_gen8.c').read_text().split('int gen8_rb_start(', 1)[1]
    assert vendor.index('GEN8_CP_SQE_CNTL, 1') < vendor.index('ret = gen8_send_cp_init(')
    reference = (PATCHES / 'reference/pagani-A830HwInit.cpp').read_text()
    prepare = reference.split('IOReturn NativeAdrenoA830HwInit::configure(', 1)[1].split('IOReturn NativeAdrenoA830HwInit::restoreList', 1)[0]
    assert '!checked(A830_CP_SQE_CNTL,1)' in prepare
    report = dict(production_callback_and_observer_asan_ubsan=True, all_other_runtime_sources_except_observer_adapter_and_hud_match_run159=True,
        nonzero_wptr_permanently_disabled_in_this_diagnostic_path=True,
        cp_init_zap_secure_switch_and_sentinel_not_executed=True,
        only_halt_bit1_written_without_bit0=True, original_control_read_once_before_quarantine=True,
        no_enable_or_bit0_request=True, post_store_barrier_return_marker_and_guarded_readback=True,
        observation_ms=1000, pending_health_ao_smmu_only=True, observer_keeps_oob_and_backing=True,
        pending_flag_is_conservative_access_quarantine_not_hardware_busy_proof=True,
        zero_readback_distinct_unconfirmed_hold_not_latched_halt=True, actual_snapshot_without_gmu_reset=True,
        format_only_fsr400_not_a_fault=True, previous_run159_false116_and_reset_reproduced=True,
        hold_is_not_execution_success=True, framebuffer_marker_not_crash_pc=True,
        software_sqeret_not_proof_of_gpu_instruction_fetch=True, hardware_tested=False,
        crash_root_cause_proven=False)
    (ANALYSIS / 'sqe-audit.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


def main():
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    start = (PATCHES / 'GpuStart.cpp').read_text().split('        if (state.sqeOnly)\n', 1)[1]
    hud = start.split('        else if (!state.result)', 1)[0]
    adapter = (PATCHES / 'GmuBoot.cpp').read_text()
    snapshot = adapter.split('    bool snapshotGpu(FairladyGpuExecReport &state)\n    {\n', 1)[1].split('\n    }\n', 1)[0]
    legacy = (DEVICE / 'patches/run159/GpuSqeObserve.h').read_text().split('template <class Port>', 1)[1]
    legacy = 'template <class Port>' + legacy.replace('gpuSqeObserve(', 'gpuSqeObserve159(', 1)
    fixture = (PATCHES / 'gpu-sqe-test.cpp').read_text().replace('SQE_HUD_METHOD', hud)
    fixture = fixture.replace('GPU_SNAPSHOT_METHOD', snapshot).replace('LEGACY_OBSERVER', legacy)
    with tempfile.TemporaryDirectory(prefix='run160-sqe-') as temporary:
        source = Path(temporary) / 'actual-sqe.cpp'
        source.write_text(fixture)
        executable = Path(temporary) / 'sqe-test'
        subprocess.run(['clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-g',
                        '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                        '-I' + str(PATCHES), str(source), '-o', str(executable)], check=True)
        subprocess.run([str(executable)], check=True)
    receipt = dict(asan_ubsan_passed=True, hardware_tested=False,
        source_sha256={name: digest(PATCHES / name) for name in SOURCES})
    (ANALYSIS / 'sqe-tests.json').write_text(json.dumps(receipt, indent=2) + '\n')
    print(json.dumps(audit(), indent=2))


if __name__ == '__main__':
    main()
