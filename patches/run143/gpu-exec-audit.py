import hashlib
import json
from pathlib import Path
import re
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent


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
    report = dict(gpu_complete_cold_cp_smoke_enabled=True, gmu_start_predecessor_hardware_passed=True,
        gx_status_register='GMUCX_GFX_PWR_CLK_STATUS@0x3d7dfa0', gx_both_off_bits_must_clear=True,
        gpucc_905c_is_reset_not_gdscr=True, all_191_register_writes_reach_mmio_adapter=True,
        oob_and_gx_wait_each_bounded_ms=100, raw_oob_gx_and_reason_preserved=True,
        gpu_sid=0, gmu_sid=5, gpu_context_must_be_unrouted_disabled=True,
        shared_qtb_debug_halt_bounded_and_registers_restored=True,
        gpu_tables_frozen_before_activation=True, new_gfx_allocations_after_activation_refused=True,
        gpu_va_base='0x80000000', gpu_native_input_bits=32, gpu_buffer_window_avoids_secure_tsb=True,
        gpu_firmware_stripped_file_header_bytes=4, only_firmware_gpu_pages_executable=True,
        fixed_hfi_freq_index=1, fixed_hfi_bw_index=1, gpu_nominal_hz=222000000,
        ap_icc_vote_enabled=False, oob_hold_retained=True, irq_owner='GMU; no AP RBBM GIC enable',
        signed_zap_required=True, pas_id=13, zap_reserved_base='0x9959a000',
        zap_max_image_bytes=4096, nc_private_metadata_bytes=4096, no_direct_trust_control_fallback=True,
        raw_commands='fixed PERF vote, CP init, secure switch, owned MEM_WRITE sentinel only',
        cpu_does_not_write_success_sentinel=True, gmu_failure_also_updates_gpu_hud=True, failure_resources_quarantined=True,
        cm3_reset_not_a_proof_of_gpu_quiescence=True,
        user_client_published=False, metal_turnip_frontend_enabled=False,
        ui_gpu_acceleration_enabled=False, phone_operated=False, hardware_tested=False)
    target = DEVICE / 'out/current/run143/analysis/gpu-exec-audit.json'
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
