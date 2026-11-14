import hashlib
import json
from pathlib import Path
import re

DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
ANALYSIS = DEVICE / 'out/current/run160/analysis'


def main():
    bootstrap = __import__('runpy').run_path(str(PATCHES / 'bootstrap-va-audit.py'))['main']()
    assert bootstrap['bootstrap_and_hfi_gpu_va_spaces_separated_before_commit']
    context = __import__('runpy').run_path(str(PATCHES / 'gpu-context-audit.py'))['main']()
    assert context['gpu_idr2_ubs_geometry_and_nonstall_hupcf_locally_verified']
    handoff = __import__('runpy').run_path(str(PATCHES / 'handoff-audit.py'))['main']()
    assert handoff['first_sqe_doorbell_critical_section_verified']
    policy = json.loads((PATCHES / 'aqe-source.json').read_text())
    for name, expected in policy['files'].items():
        assert hashlib.sha256((PATCHES / name).read_bytes()).hexdigest() == expected, name
    csw = json.loads((PATCHES / 'csw-source.json').read_text())
    for name, expected in csw['files'].items():
        assert hashlib.sha256((PATCHES / name).read_bytes()).hexdigest() == expected, name
    profile = (PATCHES / 'reference/adreno-gpulist.h').read_text().split('adreno_gpu_core_gen8_2_1 = {', 1)[1].split('\n};', 1)[0]
    assert 'ADRENO_AQE' in profile and '.aqefw_name = "gen80200_aqe.fw"' in profile
    assert 'ADRENO_DEFER_GMEM_ALLOC' not in profile
    allocation = (PATCHES / 'reference/adreno_hwsched.c').read_text()
    assert 'case HFI_MEMKIND_CSW_PRIV_NON_SECURE:' in allocation
    assert 'if (ADRENO_FEATURE(adreno_dev, ADRENO_DEFER_GMEM_ALLOC))' in allocation
    assert 'default:\n\t\tentry->md = kgsl_allocate_global' in allocation
    transport = (PATCHES / 'reference/adreno_gen8_hwsched_hfi.c').read_text()
    start = transport.split('int gen8_hwsched_hfi_start(', 1)[1].split('\n}', 1)[0]
    assert start.index('gen8_hfi_send_core_fw_start(') < start.index('HFI_FEATURE_AQE') < start.index('send_start_msg(')
    wire = (PATCHES / 'reference/adreno_hfi.h').read_text()
    assert re.search(r'#define\s+HFI_FEATURE_AQE\s+29', wire)
    assert 'u16 type;' in wire and 'u16 dwords;' in wire
    registers = (PATCHES / 'reference/gen8_reg.h').read_text()
    for name, word in (('GEN8_CP_SQE_INSTR_BASE_LO', 0x816), ('GEN8_CP_SQE_INSTR_BASE_HI', 0x817),
                       ('GEN8_CP_AQE_INSTR_BASE_LO_0', 0x818), ('GEN8_CP_AQE_INSTR_BASE_HI_0', 0x819)):
        assert re.search(r'#define\s+' + name + r'\s+' + hex(word) + r'\b', registers)
    sequence = (PATCHES / 'GmuBootSeq.h').read_text()
    assert sequence.index('input, core') < sequence.index('input, aqe') < sequence.index('const uint32_t start =')
    assert 'state.ack != (input.hostRing ? 3U : 5U) + state.aqeConfigured' in sequence
    assert 'input.aqeEnabled != bool(state.aqeEnabled)' in sequence
    assert sequence.index('input, aqe') < sequence.index('state.aqeConfigured = 1')
    assert '0x60040b, 29, unsigned(input.aqeEnabled), 0' in sequence and 'packet[255]' in sequence
    assert 'gmuBootFaultResult(port, input, state)' in sequence
    adapter = (PATCHES / 'GmuBoot.cpp').read_text()
    assert 'memory.hostUncached == 1, FairladyGmuServicesReady(memory), false, false, true' in adapter
    assert '!gmuBootReadyForGpu(bootInput, *boot)' in adapter
    assert 'rawInFlight || apPending || !gpuAccessReady()' in adapter
    execute = (PATCHES / 'GpuExecSeq.h').read_text()
    for word in ('0x816', '0x817', '0x818', '0x819'):
        assert 'port.write(' + word in execute and 'port.read(' + word in execute
        assert execute.index('port.read(' + word) < execute.index('initialize, 11, 131')
    assert 'port.write(0x81a' not in execute and 'port.write(0x81b' not in execute
    generated = (ANALYSIS.parent / 'build/fairlady/gpu/GpuRegisterProfile.h').read_text()
    rows = [tuple(int(value, 0) for value in row) for row in re.findall(r'\{(0x[0-9a-f]+), (0x[0-9a-f]+), (\d+)\}', generated)]
    assert len(rows) == 206
    for pipe in (4, 5):
        assert sum(row[2] == pipe for row in rows) == 3
    service = (PATCHES / 'GmuServices.h').read_text()
    assert 'kind <= 4' in service and 'request.flags & ~0x3ffU' in service
    host = json.loads((ANALYSIS / 'host-tests.json').read_text())
    for name in ('aqe_seven_command_start_all256_offsets_and_negative_ack_exercised',
                 'gen8_context_fault_full255_queue_wrap_bounds_and_packed_sections_exercised',
                 'aqe_bases_readback_refusal_before_raw_exercised',
                 'gpu_ucode_actual_allocator_readonly_unprivileged_instruction_ecats_exercised',
                 'gpu_raw_pending_busy_poll_and_capture_no_gx_exercised',
                 'gpu_cp_smmu_aperture_exact_args_resume_failure_and_pre_cp_gate_exercised'):
        assert host[name], name
    build = json.loads((ANALYSIS / 'source-build.json').read_text())
    assert build['gpu_hfi_features'] == [] and build['gpu_hfi_expected_acks'] == 4
    assert build['gpu_aqe_ucode_registers'] == [0x818, 0x819] and not build['gpu_acceleration_enabled']
    assert host['csw_kind4_exact_photographed_request_and_real_gpu_pte_pages_exercised']
    assert host['csw_start_all256_offsets_secure_and_oversize_refusal_exercised']
    assert not build['gpu_aqe_feature_enabled'] and not build['gpu_aqe_feature_explicitly_configured']
    assert build['gpu_hfi_feature_values'] == []
    assert host['aqe_explicit_disable_ack_start_all256_offsets_and_profile_gate_exercised']
    ap = json.loads((ANALYSIS / 'ap-ring-tests.json').read_text())
    assert ap['asan_ubsan_passed'] and not build['gpu_ap_ring_smoke_enabled']
    assert build['gpu_sqe_halt_control_only'] and build['gpu_sqe_requested_control'] == 2 and not build['gpu_nonzero_wptr_allowed']
    assert not build['gpu_ap_hwsched_enabled']
    assert ap['cb0_and_fresh_rptr_wptr_and_register_image_before_sqe_exercised']
    assert host['gpu_reserved_cb0_and_live_sid0_refusal_before_any_write_exercised']
    assert host['gpu_pre_sqe_halts_release_and_old_halt_retention_reproduced']
    assert host['gpu_all64_protection_slots_and_latched_failure_exercised']
    assert build['gpu_required_context_bank'] == 0 and not build['gpu_live_sid0_takeover_allowed']
    assert '&memory->translation, true, 0, 0)' in (PATCHES / 'GmuMemory.cpp').read_text()
    old_generated = (DEVICE / 'out/current/run150/build/fairlady/gpu/GpuRegisterProfile.h').read_text()
    old_rows = [tuple(int(value, 0) for value in row) for row in re.findall(r'\{(0x[0-9a-f]+), (0x[0-9a-f]+), (\d+)\}', old_generated)]
    old_protect = {row[0]: row[1] for row in old_rows if 0x850 <= row[0] < 0x890}
    new_protect = {row[0]: row[1] for row in rows if 0x850 <= row[0] < 0x890}
    assert len(old_protect) == 54 and len(new_protect) == 64
    assert all(new_protect[word] == old_protect.get(word, 0) for word in range(0x850, 0x890))
    changed_words = (0x62, int(re.search(r'fairladyGpuGmemProtect = (0x[0-9a-f]+)', generated)[1], 16))
    assert [row for row in rows if not 0x850 <= row[0] < 0x890 and row[0] not in changed_words] == [row for row in old_rows if not 0x850 <= row[0] < 0x890 and row[0] not in changed_words]
    assert [(word, value, pipe) for word, value, pipe in rows if word in changed_words] == [(0x62, 0, 0)]
    firmware = __import__('runpy').run_path(str(PATCHES / 'firmware-secure-audit.py'))['main']()
    assert firmware['secure_allocation_failure_is_fatal_in_setup'] and not firmware['firmware_modified']
    findings = [
        dict(area='nonsecure-CSW', state='legacy-regression-retained', detail='Historical HWSCHED kind4 bounded real RAM remains tested; active AP four-ACK path does not request CSW. Secure kind5/flag12 remain rejected.'),
        dict(area='firmware-and-identification', state='checked', detail='Matching gen80200 SQE/AQE/GMU/signedZAP; core5.3.48 and HFI2.7.1 must not be conflated.'),
        dict(area='AQE-contract', state='active-AP-not-HWSCHED', detail='Production sends PERF/BW/CORE/START only, no HWSCHED/KPROF/AQE feature commands; SQE/AQE0 base pairs remain checked; full protected AQE is not implemented.'),
        dict(area='CP-packets-and-transport', state='source-and-host-tested', detail='Actual NativeAdrenoRing AP transport, validated PM4 CP_INIT and timestamps; publish before SQE enable, immediate WPTR, GX inspection only after real completion. RAW models are regression only.'),
        dict(area='first-SQE-handoff', state='candidate-not-hardware-proof', detail='Mask unhandled GPU IRQ delivery, retain polled errors; defer SM8850 GMEM protect until signed ZAP and unsecure fence, preserve TSB/PAS13. Reference contracts and actual critical-section behavior are verified locally.'),
        dict(area='translation-and-access', state='checked-not-hardware-proof', detail='Owned SID0, nonprivileged RO executable ucode, RW/NX data, CP secure aperture and unchanged SID5; ECATS is not a DMA/XPU permission proof.'),
        dict(area='power-and-ordering', state='checked', detail='ARC/clock/secureCX/GBIF/AHB guards and GX OOB lease preserved; no GX reads during RAW pending or busy, no blind ring/RSCC/V500 HUM transplantation.'),
        dict(area='firmware-errors', state='fixed-and-host-tested', detail='Gen8 fixed9 CONTEXT_BAD, bounded255word queues and packed type16/length16 sections, preserve error/key/value even with concurrent AO fault.'),
        dict(area='security-and-lifetime', state='retained', detail='Signed PAS13 remains before unsecure; owned device-written sentinel; failure quarantines resources. CM3 reset is not proof of GX/DMA quiescence.'),
        dict(area='hardware-unknowns', state='unresolved', detail='No plaintext crash PC, CP ACK, actual instruction fetch, AQE execution, ZAP success or GPU sentinel observed on this release.'),
        dict(area='rendering-and-recovery', state='not-implemented', detail='No generic renderer/user ABI, dynamic VM, thermal/DVFS, warmboot or recovery; s30 would prove only command execution, not GPU-drawn Hello.')
    ]
    report = dict(active_path='Write2 readback observation, zero unconfirmed, no bit0/unhalt/CP', full_cp_path_active=False,
                  retained_full_cp_tests_are_software_only=True,source_revision=policy['revision'], checked_from_visible_checkpoint_through_device_fence=True,
        active_transport='AP ring', legacy_hwsched_checks_model_only=True,
        gpu_halt_release_verified=True, gpu_bank0_reserved_verified=True,
        gpu_unused_protection_cleared_verified=True, gpu_fresh_ring_and_image_verified=True,
        last_checkpoint_is_not_crash_pc=True, aqe_register_and_negotiation_contract_verified=True, aqe_enabled=False, aqe_disable_ack_required=False, ap_ring_profile_enabled=True, hwsched_enabled=False, register_writes=206,
        nonsecure_csw_kind4_enabled=True, service_pool_bytes=2097152,
        run147_controlled_start_refusal_is_not_cp_crash_fix_proof=True,
        aqe0_ucode_base_readback_required_before_raw=True, aqe1_pipe_masks_not_aqe1_execution=True,
        context_bad_fixed_words=9, context_bad_max_words=255, findings=findings,
        crash_root_cause_proven=False, all_future_hardware_problems_excluded=False,
        phone_operated=False, gpu_acceleration_enabled=False, hardware_tested=False)
    (ANALYSIS / 'full-start-audit.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))
    return report


if __name__ == '__main__':
    main()
