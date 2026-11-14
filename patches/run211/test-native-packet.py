import hashlib
import json
from pathlib import Path
import re
import runpy
import subprocess

ROOT = Path(__file__).resolve().parents[2]
PATCH = Path(__file__).resolve().parent
CURRENT = ROOT / 'out/current/run211'
ANALYSIS = CURRENT / 'analysis'


def main():
    pins = json.loads((PATCH / 'reference/control-inputs.json').read_text())
    for name, expected in pins.items():
        assert hashlib.sha256((ROOT / name).read_bytes()).hexdigest() == expected, name
    method = runpy.run_path(str(PATCH / 'test.py'))['method']
    mesa = ROOT / 'out/build-support/run199/mesa/src/freedreno/vulkan'
    generated = ROOT / 'out/build-support/run199/turnip-ios/src/freedreno/registers/adreno'
    values = {name: int(value, 0) for name, value in re.findall(
        r'\b(CP_[A-Z0-9_]+)\s*=\s*(0x[0-9a-f]+|[0-9]+)', (generated / 'adreno_pm4.xml.h').read_text())}
    sites = []
    dynamic = []
    for source in sorted(mesa.glob('*')):
        if source.suffix not in ('.cc', '.h'):
            continue
        text = source.read_text()
        for match in re.finditer(r'tu_cs_emit_pkt7\s*\([^,\n]+,\s*([^,\n]+),', text):
            expression = match.group(1).strip()
            site = dict(source=str(source.relative_to(ROOT)), line=text[:match.start()].count('\n') + 1,
                        expression=expression)
            if re.fullmatch(r'CP_[A-Z0-9_]+', expression):
                site['opcode'] = values[expression]
                sites.append(site)
            elif expression not in ('uint8_t opcode',):
                dynamic.append(site)
    opcodes = sorted({site['opcode'] for site in sites})
    dispatcher = (PATCH / 'GpuNativePacket.h').read_text()
    cases = {int(value, 16) for value in re.findall(r'case (0x[0-9a-f]+):', dispatcher)}
    assert set(opcodes) <= cases, [site for site in sites if site['opcode'] not in cases]
    for site in sites:
        assert site['source'] in pins, site
    for site in dynamic:
        assert site['expression'] in ('opcode', 'pkt', 'cp_load_state') or re.fullmatch(r'tu6_stage2opcode\([^)]*\)', site['expression']), site
    fixture = (PATCH / 'native-packet-test.cpp').read_text()
    fixture = fixture.replace('@WFI@', method((mesa / 'tu_cs.h').read_text(), 'static inline void\ntu_cs_emit_wfi('))
    fixture = fixture.replace('@BARRIER@', method((mesa / 'tu_query_pool.cc').read_text(), 'static inline void\nemit_counter_barrier('))
    fixture = fixture.replace('@EMITTED@', ', '.join(hex(value) + 'U' for value in opcodes))
    host = ANALYSIS / 'native-packet-test.cpp'
    host.write_text(fixture)
    target = ANALYSIS / 'native-packet-test'
    subprocess.run(['/usr/bin/clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                    '-Wno-deprecated-declarations', '-O1', '-g', '-fsanitize=address,undefined',
                    '-fno-sanitize-recover=all', '-I' + str(CURRENT / 'build/fairlady/gpu'),
                    '-I' + str(PATCH / 'tests/include'), '-I' + str(generated),
                    str(host), '-o', str(target)], check=True)
    result = subprocess.run([str(target)], capture_output=True, text=True)
    (ANALYSIS / 'native-packet-test.log').write_text(result.stdout + result.stderr)
    result.check_returncode()
    native = (PATCH / 'GpuNativeClient.inc').read_text()
    assert 'return gpuNativePacket(*this, opcode, data, words);' in method(native, '    bool packet(')
    submit = method(native, '    IOReturn submit(')
    assert 'accepted = false; continue;' in submit
    assert submit.index('if (!accepted)') < submit.index('gpuNativeSeal(program)') < submit.index('FairladyGpuNativeExecute(')
    report = dict(asan_ubsan_passed=True, constant_emit_names=len({site['expression'] for site in sites}),
        constant_emit_opcodes=len(opcodes), all_constant_emit_opcodes_have_explicit_dispatch_and_positive_fixture=True,
        constant_emit_sites=sites, dynamic_state_load_emit_sites=dynamic,
        all_128_opcodes_and_0_to_31_word_shapes_fuzzed=True,
        production_snapshot_collects_multiple_unique_failures_across_nested_ibs=True,
        original_barrier_70d90001_and_a8xx_0x380_counter_sequence_executed=True,
        memory_source_destination_widths_count_stride_owner_and_readonly_bounds_tested=True,
        kernel_pseudoregs_and_smmu_context_switch_kmd_amble_remain_rejected=True,
        no_hardware_submission_on_failed_batch_preflight=True,
        arbitrary_shader_or_bindless_descriptor_memory_safety_not_claimed=True,
        actual_gpu_and_full_vulkan_device_not_executed=True, pinned_inputs=pins,
        source_sha256={str(path.relative_to(ROOT)): hashlib.sha256(path.read_bytes()).hexdigest()
                       for path in (PATCH / 'GpuNativePacket.h', PATCH / 'GpuNativeRegisters.h',
                                    PATCH / 'GpuNativeRegisterRead.h', PATCH / 'GpuNativeSubmit.h', PATCH / 'GpuNativeClient.inc')})
    (ANALYSIS / 'native-packet-tests.json').write_text(json.dumps(report, indent=2) + '\n')
    print(result.stdout, end='', flush=True)


if __name__ == '__main__':
    main()
