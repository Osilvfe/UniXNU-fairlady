import hashlib
import json
from pathlib import Path
import struct


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent


def function(source, marker):
    start = source.index(marker)
    return source[start:source.index('\n}', start) + 2]


def main():
    policy = json.loads((PATCHES / 'hwsched-source.json').read_text())
    for name, expected in policy['files'].items():
        assert hashlib.sha256((PATCHES / name).read_bytes()).hexdigest() == expected
    profile = (PATCHES / 'reference/adreno-gpulist.h').read_text().split('adreno_gpu_core_gen8_2_1 = {', 1)[1].split('\n};', 1)[0]
    assert '.gpudev = &adreno_gen8_hwsched_gpudev.base' in profile
    scheduler = (PATCHES / 'reference/adreno_gen8_hwsched.c').read_text()
    transport = (PATCHES / 'reference/adreno_gen8_hwsched_hfi.c').read_text()
    common = (PATCHES / 'reference/adreno_gen8_gmu.c').read_text()
    start = function(transport, 'int gen8_hwsched_hfi_start(')
    order = ['gen8_gmu_hfi_start(', 'gen8_hfi_send_gpu_perf_table(', 'bw_table',
             'gen8_hfi_send_gmu_dcvs_req(', 'HFI_FEATURE_HWSCHED', 'HFI_FEATURE_KPROF',
             'gen8_hfi_send_core_fw_start(', 'enable_preemption(', 'HFI_FEATURE_AQE',
             'send_start_msg(', 'gen8_hwsched_enable_async_hfi(', 'gen8_hwsched_setup_default_votes(']
    positions = [start.index(name) for name in order]
    assert positions == sorted(positions)
    service = function(transport, 'static int send_start_msg(')
    for name in ('F2H_MSG_MEM_ALLOC', 'F2H_MSG_GMU_CNTR_REGISTER', 'F2H_MSG_PLATFORM_LA'):
        assert name in service
    vrb = function(scheduler, 'static void gen8_hwsched_set_ctxt_record_vrb(')
    for name in ('VRB_CTXRECORD_TOTAL_SZ', 'VRB_CTXRECORD_GMEM_SZ', 'VRB_CTXRECORD_AQE_SZ'):
        assert name in vrb
    cold = function(scheduler, 'static int gen8_hwsched_gmu_first_boot(')
    assert 'gen8_rscc_wakeup_sequence(' not in cold
    wake = function(common, 'int gen8_rscc_wakeup_sequence(')
    assert 'if (!test_bit(GMU_PRIV_RSCC_SLEEP_DONE' in wake
    assert 'icc_set_bw(pwr->icc_path, 0, kBps_to_icc(pwr->ddr_table[level]))' in cold
    assert 'gen8_populate_ctxt_record_size(' in cold and 'gen8_hwsched_set_ctxt_record_vrb(' in cold
    assert 'GMU_VERSION(5, 01, 06)' in cold and 'adreno_irq_free(' in cold
    first = function(scheduler, 'static int gen8_hwsched_first_boot(')
    assert first.index('gen8_hwsched_gpu_boot(') < first.index('adreno_dev->bcl_enabled = true')
    gpu = function(scheduler, 'static int gen8_hwsched_gpu_boot(')
    assert gpu.index('kgsl_mmu_start(') < gpu.index('gen8_gmu_oob_set(') < gpu.index('gen8_hwsched_init_ucode_regs(')
    image = (DEVICE / 'out/inputs/gpu-firmware/21H461/gen80200_gmu.bin').read_bytes()
    versions = {}
    offset = 0
    while offset < len(image):
        address, size, kind, value = struct.unpack_from('<4I', image, offset)
        offset += 16
        assert size <= len(image) - offset
        if not size and kind in (2, 6):
            versions[kind] = value
        offset += size
    assert versions == {2: 0x50030030, 6: 0x20070001}
    ack = (PATCHES / 'GmuHfiAck.h').read_text()
    sequence = (PATCHES / 'GmuBootSeq.h').read_text()
    assert 'id == 3 && words == 160' in ack and 'id == 15 && words == 17' in ack
    assert '!gmuHfiBootCommandAllowed(command[0])' in sequence
    assert 'return 87' in sequence and 'if (acknowledged)' in sequence
    assert 'id == 11 && words == 4' in ack and 'id == 14 && words == 2' in ack
    assert 'packet[1] == 1 || packet[1] == 16' in ack
    assert 'packet[1] == 29 && packet[2] <= 1' in ack
    assert sequence.index('port.prepareContext(') < sequence.index('port.write(gmuBootReset, 0)')
    runtime_order = ['port.tables.perf', 'port.tables.bandwidth', 'input, hwsched', 'input, profiling', 'input, core', 'input, aqe']
    assert [sequence.index(name) for name in runtime_order] == sorted(sequence.index(name) for name in runtime_order)
    context = (PATCHES / 'GmuContext.h').read_text()
    assert 'image += 4' in context and '0xaddedU' in context and 'report->count * 6144' in context
    assert 'indices[] = {4, 10, 11, 12}' in context
    implementation = (PATCHES / 'GmuBoot.cpp').read_text()
    assert 'gen80200_sqe.fw' in implementation and 'read(0x27887)' in implementation
    assert 'header[2] = queue;' in (PATCHES / 'GmuHfiPrepare.h').read_text()
    __import__('runpy').run_path(str(PATCHES / 'service-audit.py'))['main']()
    findings = [
        dict(id='ack-layout', state='fixed-and-model-tested', detail='Generic3/4, GET-v5 mandatory4, no-value FEATURE/SET zero-result3 or4, signed-negative value refusal; symmetric RECORD normalization; exact-zero current control results.'),
        dict(id='hwsched-route', state='control-and-core-prefix-implemented', detail='Priority0 queues and ordered PERF/BW/HWSCHED/KPROF/CORE_FW_START implemented. Bounded H2F_START services are enabled after the five-command core prefix; The next phase includes owned SID0 MMU, OOB, Gen8.2 configuration, CP init, authenticated ZAP and a device-written sentinel; renderer ABI remains disabled.'),
        dict(id='host-service-messages', state='bounded-services-implemented', detail='START services legacy/modern nonsecure RAM allocations, explicit counter allocation refusal and current475MHz platform requests. Unknown/secure/MMIO requests fail closed; no invented addresses or secure ACKs.'),
        dict(id='vrb-and-slices', state='implemented-and-model-tested', detail='Parse real stripped SQE v0.2 table, match8.2, derive GMEM6MiB per live slice, publish/read back VRB4/10/11/12 before reset release. Malformed table or VRB refusal aborts88.'),
        dict(id='gpu-mmu-and-allocation', state='owned-gpu-context-enabled', detail='4263 GMU pages remain immutable. Freeze all GPU ranges, attach SID0 to an unrouted disabled bank, validate all data/executable leaves with real QTB500 ECATS while preserving SID5. Low32 data VA starts80000000, outsidef0000000 secure window. GPU table mutation and new GFX allocation refuse after activation.'),
        dict(id='irq-ownership', state='confirmed-pending-before-gpu-submit', detail='Actual core5.3.48 is newer than5.1.6; matching KGSL relinquishes host RBBM IRQ because GMU owns it. Do not enable the upstream A8xx AP IRQ path blindly; a10ms bounded polling worker services HFI while host IRQs remain masked. GPU IRQ/recovery/powerdown are still pending.'),
        dict(id='bandwidth-and-dvfs', state='pending-before-active-gpu-votes', detail='One blocking HFI vote requests verified222MHz index1/BW1 before OOB. This is not a separate AP ICC floor or a measured clock/bandwidth; expanded DVFS/thermal still requires board data.'),
        dict(id='warmboot-and-power-collapse', state='disabled', detail='Cold first boot has no RSCC wake call; wake applies after a recorded sleep. Do not import A740 RSC/PDC sequences as a speculative coldboot fix. Warmboot scratch, IFPC/MINBW and suspend remain disabled.'),
        dict(id='secure-firmware-and-bcl', state='signed-cold-cp-path-implemented', detail='Actual stripped SQE/AQE uploaded; SQE plus AQE0 bases programmed with ACKed feature29=0 (AQE firmware scheduling off for this CP-only profile); both AQE pipe masks configured, LPAC/AQE1 ucode/preemption disabled. PAS13 queries/init/relocation/auth use reserved9959a000 region and privateNC metadata. No direct TRUST_CNTL fallback; secure switch follows real authentication. BCL remains disabled.'),
        dict(id='post-ack-errors', state='fixed-and-model-tested', detail='Drain queued MSG/DBG notifications and reject duplicate ACK/fatal/unhandled requests before success; recheck FW/AO faults without destroying the recorded ACK header.'),
        dict(id='runtime-lifecycle', state='polling-health-implemented-recovery-pending', detail='Persistent10ms polling checks FW/AO/SMMU faults and services bounded messages; failures capture then reset CM3 and retain resources. GPU faults quarantine backing and reset CM3 without claiming GPU quiescence. No recovery/retry/GPU powerdown or rendering exposure.'),
    ]
    report = dict(repository=policy['repository'], revision=policy['revision'],
        selected_path='Gen8.2.1 AP-ring candidate', actual_core_version=hex(versions[2]), actual_hfi_version=hex(versions[6]),
        common_perf_bw_prefix_verified=True, unsupported_start_services_refused=True,
        hwsched_control_and_core_prefix_enabled=False, core_fw_start_enabled=True, h2f_start_enabled=True,
        vrb_context_metadata_enabled=True, queue_priorities=[0, 0, 0], expected_acks=4, aqe_feature_enabled=False, aqe_explicit_disable=False, ap_ring_enabled=True,
        cold_rscc_wakeup_not_required_by_vendor_path=True, findings=findings,
        unsupported_full_start_enabled=False, gpu_acceleration_enabled=False, hardware_tested=False)
    target = DEVICE / 'out/current/run150/analysis/future-start-audit.json'
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
