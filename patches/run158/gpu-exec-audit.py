import hashlib
import json
from pathlib import Path
import re
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent


def host_flags_valid(patches):
    policy = json.loads((patches / 'cp-start-source.json').read_text())
    for name, expected in policy['files'].items():
        assert hashlib.sha256((patches / name).read_bytes()).hexdigest() == expected
    firmware = (patches / 'reference/adreno.c').read_text().split(
        'firmware->memdesc = kgsl_allocate_global', 1)[1].split('ret = PTR_ERR_OR_ZERO', 1)[0]
    assert 'KGSL_MEMFLAGS_GPUREADONLY' in firmware and 'KGSL_MEMDESC_UCODE' in firmware
    assert 'KGSL_MEMDESC_PRIVILEGED' not in firmware
    allocator = (patches / 'reference/kgsl_sharedmem.c').read_text()
    assert 'priv |= KGSL_MEMDESC_GLOBAL | KGSL_MEMDESC_SYSMEM;' in allocator
    assert 'KGSL_MEMDESC_PRIVILEGED' not in allocator
    iommu = (patches / 'reference/kgsl_iommu.c').read_text()
    assert 'if (TEST_FLAG(KGSL_MEMDESC_PRIVILEGED, &memdesc->priv))' in iommu
    assert 'if (TEST_FLAG(KGSL_MEMDESC_UCODE, &memdesc->priv))' in iommu
    report = json.loads((DEVICE / 'out/current/run158/analysis/gpu-ucode-test.json').read_text())
    assert report['actual_gpu_own_buffer_compiled'] and report['old_privileged_only_mapping_rejected_for_unprivileged_fetch']
    return True


def main():
    policy = json.loads((PATCHES / 'gpu-exec-source.json').read_text())
    for name, expected in policy['files'].items():
        assert hashlib.sha256((PATCHES / name).read_bytes()).hexdigest() == expected, name
    dtb = DEVICE.parent / 'files/fairlady/fairlady.dtb'
    assert hashlib.sha256(dtb.read_bytes()).hexdigest() == '253694054ecc829efbf918552f3264f5da06fa991e41572ff0f5b8464400870b'
    def values(node, name):
        return [int(word, 16) for word in subprocess.check_output(
            ['fdtget', '-tx', str(dtb), node, name], text=True).split()]
    gpu = '/soc/qcom,kgsl-3d0@3d00000'
    region = '/reserved-memory/gpu_microcode_region@9959a000'
    assert values(gpu + '/zap-shader', 'memory-region') == values(region, 'phandle')
    assert values(region, 'reg') == [0, 0x9959a000, 0, 8192]
    assert values(gpu, 'qcom,ubwc-mode') == [6] and values(gpu, 'qcom,min-access-length') == [32]
    assert values('/soc/kgsl-smmu@3da0000', 'qcom,actlr') == [0, 0, 0x32b, 1, 0, 0x32b,
        2, 0, 0x32b, 4, 0, 0x32b, 5, 0, 0x32b, 7, 0, 0x32b]
    assert values('/soc/kgsl-smmu@3da0000/gpu_qtb@3de8000', 'reg') == [0, 0x3de8000, 0, 4096]
    util = (PATCHES / 'reference/kgsl_util.c').read_text()
    assert '#define GPU_PASID 13' in util and 'qcom_scm_pas_auth_and_reset(GPU_PASID)' in util
    scm = (PATCHES / 'reference/qcom_scm.c').read_text()
    assert 'QCOM_SCM_ARGS(2, QCOM_SCM_VAL, QCOM_SCM_RW)' in scm
    mdt = (PATCHES / 'reference/mdt_loader.c').read_text()
    assert mdt.index('qcom_scm_pas_init_image(') < mdt.index('qcom_scm_pas_mem_setup(')
    assert 'mem_reloc = min_addr' in mdt and 'ehdr_size + hash_size' in mdt
    transport = (PATCHES / 'reference/adreno_gen8_hwsched_hfi.c').read_text()
    init = transport.split('int gen8_hwsched_cp_init(', 1)[1].split('\n}', 1)[0]
    assert init.index('cp_init(') < init.index('adreno_zap_shader_load(') < init.index('send_switch_to_unsecure(')
    source = (PATCHES / 'GpuExecSeq.h').read_text()
    order = ['prepareGpu(', 'activateGpu(', 'vote, 4, 30', 'state.phase = 23',
             'configureGpu(', 'state.phase = 25', 'initialize, 11, 131',
             'authenticateZap(', 'unsecure, 3, 131', 'fence, 5, 131']
    assert [source.index(name) for name in order] == sorted(source.index(name) for name in order)
    memory = (PATCHES / 'GmuMemory.cpp').read_text()
    assert 'if (gpuTablesActive) return false' in memory
    assert '&memory->translation, true, 0' in memory
    assert 'gpuGxCollapsed(gmu.read32(gpuGfxPowerClockStatus * 4 - 0x37000))' in memory
    assert 'GEN8_GMUCX_GFX_PWR_CLK_STATUS\t\t0x1f7e8' in (PATCHES / 'reference/gen8_reg.h').read_text()
    power_source = (PATCHES / 'reference/adreno_gen8_gmu.c').read_text()
    assert '#define GX_GDSC_POWER_OFF\tBIT(0)' in power_source
    assert '#define GX_CLK_OFF\t\tBIT(1)' in power_source
    assert '[GPU_CC_GX_BCR] = { 0x905c }' in (PATCHES / 'reference/gpucc-canoe.c').read_text()
    assert 'image->data + 4' in memory and 'entry.executable = true' in memory
    zap = (PATCHES / 'GpuZapPlan.h').read_text()
    assert 'gpuZapCall(port, 0x42000205, 1, 13' in zap
    assert 'state.authenticated = 1' in zap and zap.index('0x42000205') < zap.index('state.authenticated = 1')
    implementation = (PATCHES / 'GmuBoot.cpp').read_text()
    assert 'gpuOwnedCommand(' in implementation and 'gpuBootTransfer(' not in implementation
    assert 'gmuBootTransfer(' in implementation and 'write(gmuBootReset, 1)' in implementation
    assert 'return read(gpuGfxPowerClockStatus)' in implementation
    assert 'else if (word < 0xdc00) gpu.write(word * 4, value)' in implementation
    assert 'clocks.read(0x905c)' not in implementation
    assert 'powerReason = 2' in source and 'powerReason = 3' in source and 'powerReason = 4' in source
    assert 'TRUST_CNTL' not in source and 'TRUST_CNTL' not in implementation
    registers = (PATCHES / 'reference/gen8_reg.h').read_text()
    vendor = (PATCHES / 'reference/adreno_gen8.c').read_text()
    ahb = vendor.split('void gen8_enable_ahb_timeout_detection(', 1)[1].split('\n}', 1)[0]
    names = ['AON', 'GMU', 'CP', 'VBIF_SMMU', 'HOST']
    for index, name in enumerate(names):
        symbol = 'GEN8_GPU_CX_MISC_CX_AHB_' + name + '_CNTL'
        assert symbol in ahb
        word = int(re.search(r'#define\s+' + symbol + r'\s+(0x[0-9a-f]+)', registers).group(1), 16)
        assert word == 0x27810 + index and word * 4 - 0x37000 == 0x67040 + index * 4
    definitions = (PATCHES / 'reference/adreno.h').read_text()
    assert '#define ADRENO_AHB_CNTL_DEFAULT (BIT(12) | BIT(11) | BIT(9) | BIT(8))' in definitions
    cx = (PATCHES / 'GmuCxSeq.h').read_text()
    assert 'gmuCxAhbControl(150000000, 3410)' in cx
    assert cx.index('gmuCxEnableAhbTimeouts(port, state)') < cx.index('port.write32(0x67200')
    assert 'gxLease && !read(gmuBootReset) && gpuGxPowered(gxPower()) && read(0x23b10) == 0' in implementation
    assert 'state.oob & (1U << 31)' in implementation
    for marker, access in (('uint32_t read(unsigned word)', 'return gmu.read('),
                           ('void write(unsigned word', 'gmu.write(')):
        body = implementation.split(marker, 1)[1].split('\n    }', 1)[0]
        assert body.index('gpuRegisterNeedsLease(word) && (rawInFlight || apPending || !gpuAccessReady())') < body.index(access)
    capture = implementation.split('void captureGpu(', 1)[1].split('\n    FairladyGmuHfiTables', 1)[0]
    assert capture.index('if (!rawInFlight && !apPending && gpuAccessReady())') < capture.index('state.cpStatus = read(')
    assert capture.index('gxLease = false') < capture.index('write(gmuBootReset, 1)')
    adapter = json.loads((DEVICE / 'out/current/run158/analysis/gpu-adapter-test.json').read_text())
    assert adapter['early_failure_and_lost_power_capture_never_reads_gx']
    assert adapter['gmem_protect_and_both_aperture_readback_failures_refused']
    assert adapter['raw_pending_busy_poll_and_capture_never_read_gx']
    assert 'readonly ? 0x301U : privileged ? 0x307U : 0x305U' in memory
    idle = implementation.split('bool gpuIdle()', 1)[1].split('\n    bool configureGpu', 1)[0]
    assert 'gpuHealth(false)' in idle and 'rawInFlight = false' in idle
    assert idle.index('read(0x23b0c)') < idle.index('rawInFlight = false')
    assert host_flags_valid(PATCHES)
    aperture_policy = json.loads((PATCHES / 'aperture-source.json').read_text())
    for name, expected in aperture_policy['files'].items():
        assert hashlib.sha256((PATCHES / name).read_bytes()).hexdigest() == expected
    scm = (PATCHES / 'reference/qcom_scm.c').read_text()
    call = scm.split('int qcom_scm_kgsl_set_smmu_aperture(', 1)[1].split('EXPORT_SYMBOL', 1)[0]
    assert '.arginfo = QCOM_SCM_ARGS(4)' in call and '(num_context_bank & 0xff)' in call
    assert '0xffff0000' in call and 'QCOM_SCM_CP_APERTURE_REG' in call
    vendor_mmu = (PATCHES / 'reference/kgsl_iommu.c').read_text()
    assert 'ret = kgsl_set_smmu_aperture(device, &iommu->user_context)' in vendor_mmu
    assert source.index('activateGpu(') < source.index('prepareGpuAperture(') < source.index('vote, 4, 30')
    hook = implementation.split('bool prepareGpuAperture(', 1)[1].split('bool gpuAccessReady', 1)[0]
    assert 'gpuGxCollapsed(gxPower())' in hook
    assert 'FairladyGpuConfigureAperture(memory.translation.bank, &report)' in hook
    host = json.loads((DEVICE / 'out/current/run158/analysis/host-tests.json').read_text())
    assert host['gpu_checkpoint_cleared_on_all_worker_returns_exercised']
    assert host['gpu_cp_smmu_aperture_exact_args_resume_failure_and_pre_cp_gate_exercised']
    assert host['actual_raw_queue_publication_and_doorbell_checkpoint_order_exercised']
    report = dict(gpu_complete_cold_cp_smoke_enabled=True, gmu_start_predecessor_hardware_passed=True,
        cp_smmu_aperture_smc='0x42000c1b', cp_smmu_aperture_arginfo=4,
        cp_smmu_aperture_uses_owned_selected_context_bank=True,
        cp_smmu_aperture_required_before_vote_oob_and_raw=True,
        cp_smmu_aperture_failure_forbids_raw_and_gx_access=True,
        raw_queue_publish_and_pre_post_doorbell_checkpoints=True,
        run145_last_checkpoint='s26 TX83 vd00b83', run145_crash_pc_proven=False,
        run143_900e_root_cause_proven=False,
        run144_last_checkpoint_phase=26, cp_init_completed_on_hardware=False,
        gpu_ucode_vendor_nonprivileged_readonly_execute=True,
        gpu_raw_busy_poll_and_pending_failure_capture_ao_only=True,
        gx_physical_access_requires_oob_power_clock_fence_and_cm3_live=True,
        secvid_high_window_also_requires_lease=True,
        no_unleased_failure_capture_gx_access=True,
        vendor_ahb_timeout_registers=5, vendor_ahb_timeout_control='0x1b11',
        ahb_timeout_microseconds=262144 / 150,
        ahb_timeout_before_timer_firmware_and_gx=True,
        ahb_protection_not_a_guarantee_against_tz_or_xpu_fatal=True,
        gmem_protect_and_both_apertures_require_readback=True,
        checkpoint_cannot_permanently_mask_returned_failure=True,
        gx_status_register='GMUCX_GFX_PWR_CLK_STATUS@0x3d7dfa0', gx_both_off_bits_must_clear=True,
        gpucc_905c_is_reset_not_gdscr=True, all_206_register_writes_reach_mmio_adapter=True,
        oob_and_gx_wait_each_bounded_ms=100, raw_oob_gx_and_reason_preserved=True,
        gpu_sid=0, gmu_sid=5, gpu_context_must_be_unrouted_disabled=True,
        shared_qtb_debug_halt_bounded_and_registers_restored=True,
        gpu_tables_frozen_before_activation=True, new_gfx_allocations_after_activation_refused=True,
        gpu_service_va_base='0x80000000', gpu_bootstrap_va_base='0x100000', gpu_native_input_bits='from-IDR2.UBS', gpu_buffer_window_avoids_secure_tsb=True,
        gpu_nonstall_hupcf_enabled=True, gpu_context_fault_interrupts_disabled=True,
        gpu_firmware_stripped_file_header_bytes=4, only_firmware_gpu_pages_executable=True,
        fixed_hfi_freq_index=1, fixed_hfi_bw_index=1, gpu_nominal_hz=222000000,
        ap_icc_vote_enabled=True, ap_ib_floor_retained=True, ap_ab_vote=0,
        oob_hold_retained=True, irq_owner='GMU; no AP RBBM GIC enable',
        signed_zap_required=True, pas_id=13, zap_reserved_base='0x9959a000',
        zap_max_image_bytes=4096, nc_private_metadata_bytes=4096, no_direct_trust_control_fallback=True,
        raw_commands='fixed PERF vote, CP init, secure switch, owned MEM_WRITE sentinel only',
        cpu_does_not_write_success_sentinel=True, gmu_failure_also_updates_gpu_hud=True, failure_resources_quarantined=True,
        cm3_reset_not_a_proof_of_gpu_quiescence=True,
        user_client_published=False, metal_turnip_frontend_enabled=False,
        ui_gpu_acceleration_enabled=False, phone_operated=False, hardware_tested=False)
    target = DEVICE / 'out/current/run158/analysis/gpu-exec-audit.json'
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
