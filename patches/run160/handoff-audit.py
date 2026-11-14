import hashlib
import json
from pathlib import Path
import runpy


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
ANALYSIS = DEVICE / 'out/current/run160/analysis'


def main():
    policy = json.loads((PATCHES / 'handoff-source.json').read_text())
    for name, expected in policy['reference_files'].items():
        assert hashlib.sha256((PATCHES / name).read_bytes()).hexdigest() == expected
    reference = (PATCHES / 'reference/pagani-A830HwInit.cpp').read_text()
    prepare = reference.split('IOReturn NativeAdrenoA830HwInit::configure(', 1)[1].split('IOReturn NativeAdrenoA830HwInit::restoreList', 1)[0]
    assert 'row[0]!=A830_RB_GC_GMEM_PROTECT' in prepare
    finish = reference.split('IOReturn NativeAdrenoA830HwInit::finish(', 1)[1]
    assert finish.index('authenticate(cookie)') < finish.index('ring->wait(') < finish.index('write(A830_RB_GC_GMEM_PROTECT')
    generic = (PATCHES / 'reference/pagani-Gpu.cpp').read_text()
    assert generic.index('const NativeAdrenoRingFence started=ring_.wait(') < generic.index('irq_.attach(') < generic.index('irq_.programMask(')
    method = runpy.run_path(str(PATCHES / 'gpu-adapter-test.py'))['method']
    adapter = (PATCHES / 'GmuBoot.cpp').read_text()
    doorbell = method(adapter, 'bool apDoorbell(')
    enable = doorbell.index('gpu.write(0x815 * 4, 1)')
    submit = doorbell.index('gpu.write(0x807 * 4, value)')
    assert doorbell.index('apPending = true') < enable < doorbell.index('fence();') < submit
    assert 'read(' not in doorbell[enable:submit] and 'gpuCheckpoint' not in doorbell[enable:submit]
    assert doorbell.index('gpuCheckpoint(phase, 9') > submit
    queue = (PATCHES / 'GpuApRing.h').read_text()
    assert '0x815' not in queue.split('static bool gpuApCommand', 1)[0]
    assert queue.index('port.apRing.wait(') < queue.index('port.read(0x815) == 1')
    generated = (ANALYSIS.parent / 'build/fairlady/gpu/GpuRegisterProfile.h').read_text()
    protect = generated.split('fairladyGpuGmemProtect = ', 1)[1].split(';', 1)[0]
    assert '{' + protect + ',' not in generated
    assert '{0x62, 0x0, 0}' in generated and '{0x62, 0x13400042, 0}' not in generated
    assert 'if (read(0x62)) return false;' in method(adapter, 'bool configureGpu(')
    execution = (PATCHES / 'GpuExecSeq.h').read_text()
    assert execution.index('authenticateZap(') < execution.index('unsecure, 3, 131') < execution.index('finishGpuSecurity()')
    ap = json.loads((ANALYSIS / 'ap-ring-tests.json').read_text())
    assert ap['asan_ubsan_passed'] and ap['sqe_enable_after_first_cp_publication_before_wptr_exercised']
    assert ap['no_gx_read_or_checkpoint_between_sqe_and_wptr_exercised']
    build = json.loads((ANALYSIS / 'source-build.json').read_text())
    assert not build['gpu_sqe_enable_at_first_published_wptr'] and build['gpu_no_gx_read_until_first_cp_fence']
    assert build['gpu_sqe_halt_control_only'] and build['gpu_sqe_requested_control'] == 2
    assert not build['gpu_irq_delivery_enabled'] and build['gpu_gmem_protect_after_authenticated_unsecure']
    report = dict(active_path='Write2 readback observation, zero unconfirmed; original SQE/WPTR code inactive',reference_hashes_and_order_verified=True, first_sqe_doorbell_critical_section_verified=True,
                  post_fence_sqe_readback_preserved=True, gmem_write_deferred=True,
                  unhandled_gpu_irq_delivery_disabled_not_fault_detection=True,
                  asan_ubsan_actual_ring_regression_passed=True, hardware_tested=False,
                  crash_root_cause_proven=False)
    (ANALYSIS / 'handoff-audit.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))
    return report


if __name__ == '__main__':
    main()
