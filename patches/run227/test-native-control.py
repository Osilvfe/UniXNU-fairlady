import hashlib
import json
from pathlib import Path
import runpy
import subprocess

ROOT = Path(__file__).resolve().parents[2]
PATCH = Path(__file__).resolve().parent
CURRENT = ROOT / 'out/current/run227'
ANALYSIS = CURRENT / 'analysis'


def main():
    pins = json.loads((PATCH / 'reference/control-inputs.json').read_text())
    pins.update(json.loads((PATCH / 'reference/framing-inputs.json').read_text()))
    for name, expected in pins.items():
        assert hashlib.sha256((ROOT / name).read_bytes()).hexdigest() == expected, name
    import xml.etree.ElementTree as ET
    nodes = list(ET.fromstring((ROOT / 'out/build-support/run199/mesa/src/freedreno/registers/adreno/a6xx.xml').read_bytes()).iter())
    for name, offset in {'RBBM_PERFCTR_SRAM_INIT_CMD': 0x449, 'RBBM_SLICE_PERFCTR_SRAM_INIT_CMD': 0x5e8,
                         'RBBM_PERFCTR_SRAM_INIT_STATUS': 0x19f}.items():
        assert any(node.attrib.get('name') == name and int(node.attrib.get('offset', '-1'), 0) == offset
                   and 'A8XX' in node.attrib.get('variants', '') for node in nodes), name
    method = runpy.run_path(str(PATCH / 'test.py'))['method']
    mesa = ROOT / 'out/build-support/run199/mesa/src/freedreno/vulkan'
    assert 'It does everything in IB1 because from testing the CB logic hangs in IB2.' in (mesa / 'tu_cmd_buffer.cc').read_text()
    producer = method((mesa / 'tu_cmd_buffer.cc').read_text(), 'static void\ntu_init_hw(')
    start = producer.index('   if (CHIP >= A7XX) {', producer.index('   tu_disable_draw_states(cmd, cs);'))
    end = producer.index('   tu_cs_sanity_check(cs);', start)
    code = (PATCH / 'native-control-test.cpp').read_text().replace('@PROLOGUE@', producer[start:end])
    source = (mesa / 'tu_cs.h').read_text()
    code = code.replace('@THREAD@', method(source, 'static inline void\ntu7_thread_control('))
    code = code.replace('@PREDICATE@', method(source, 'static inline void\ntu7_set_pred_mask('))
    kernel = (CURRENT / 'build/fairlady/gpu/GmuBoot.cpp').read_text()
    code = code.replace('@EXECUTE@', method(kernel, 'IOReturn FairladyGpuNativeExecute('))
    native = (PATCH / 'GpuNativeClient.inc').read_text()
    code = code.replace('@SUBMIT@', method(native, '    IOReturn submit('))
    reference = (ROOT / 'out/reference/nativeadreno-myron-a8xx/NativeAdrenoRing.cpp').read_text()
    enums = reference[reference.index('enum : uint32_t {'):reference.index('static uint32_t ilog2')]
    code = code.replace('@REFERENCE_ENUM@', enums)
    code = code.replace('@REFERENCE_PACKET@', method(reference, 'static size_t packet('))
    code = code.replace('@REFERENCE_EMIT@', method(reference, 'IOReturn NativeAdrenoRing::emitPrologue('))
    host = ANALYSIS / 'native-control-test.cpp'
    host.write_text(code)
    target = ANALYSIS / 'native-control-test'
    generated = ROOT / 'out/build-support/run199/turnip-ios/src/freedreno/registers/adreno'
    subprocess.run(['/usr/bin/clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                    '-Wno-deprecated-declarations', '-O1', '-g', '-fsanitize=address,undefined',
                    '-fno-sanitize-recover=all', '-I' + str(CURRENT / 'build/fairlady/gpu'),
                    '-I' + str(PATCH / 'tests/include'), '-I' + str(generated),
                    str(host), '-o', str(target)], check=True)
    result = subprocess.run([str(target)], capture_output=True, text=True, check=True)
    (ANALYSIS / 'native-control-test.log').write_text(result.stdout + result.stderr)
    native = (PATCH / 'GpuNativeClient.inc').read_text()
    submit = method(native, '    IOReturn submit(')
    assert submit.index('gpuNativeSnapshot(') < submit.index('gpuNativeSeal(program)') < submit.index('fence = ++nativeNextFence')
    assert 'gpuNativeSealedRoot(program)' in method(kernel, 'IOReturn FairladyGpuNativeExecute(')
    report = dict(asan_ubsan_passed=True, actual_pinned_turnip_a8xx_prologue_executed=True,
        actual_generated_pm4_constants_used=True, typed_controls_and_original_709b0002_reproduced=True,
        both_br_bv_ambles_relocated_and_original_writes_cannot_mutate_snapshots=True,
        kmd_type3_reserved_flags_bad_addresses_cycles_and_budget_overflows_refused=True,
        sealed_root_both_thread_drawstate_and_amble_cleanup_before_private_fence=True,
        bounded_30_word_user_and_31_word_context_raw_preserve_32_word_limit=True,
        both_thread_fetch_enabled_before_ib_entry_and_old_br_only_reproduces_stall=True,
        one_context_reset_per_owner_with_dual_sram_init_wait_and_no_user_exposure=True,
        context_raw_failure_and_idle_failure_retain_unknown_dma_before_any_user_submit=True,
        gmu_ao_and_context_reported_without_gx_read_during_raw=True,
        actual_pinned_myron_a8xx_context_and_user_prologue_executed_and_byte_equal=True,
        top_level_commands_remain_ib1_with_nested_ib2_and_old_wrapper_reproduces_depth3=True,
        flattened_batch_order_immutable_sources_full_buffer_count_and_budget_tested=True,
        trusted_uche_flush_invalidate_and_both_thread_entry_checked=True,
        bounded_frequency_and_precise_execute_failure_phases_tested=True,
        production_session_submit_cache_before_after_poison_fence_and_batch_rejection_tested=True,
        host_model_only_decodes_nesting_cleanup_and_private_fence_not_actual_gpu=True,
        production_execute_success_failure_timeout_and_unknown_dma_retention_tested=True,
        actual_ios_gpu_not_executed=True, pinned_inputs=pins,
        source_sha256={str(path.relative_to(ROOT)): hashlib.sha256(path.read_bytes()).hexdigest()
                       for path in (PATCH / 'GpuNativeControl.h', PATCH / 'GpuNativeSubmit.h',
                                    PATCH / 'GpuNativeClient.inc', CURRENT / 'build/fairlady/gpu/GmuBoot.cpp')})
    (ANALYSIS / 'native-control-tests.json').write_text(json.dumps(report, indent=2) + '\n')
    print(result.stdout, end='', flush=True)


if __name__ == '__main__':
    main()
