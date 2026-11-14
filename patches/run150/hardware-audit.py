import hashlib
import json
from pathlib import Path
import re
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
ANALYSIS = DEVICE / 'out/current/run150/analysis'
DTB = DEVICE.parent / 'files/fairlady/fairlady.dtb'


def value(node, name, numeric=False):
    raw = subprocess.check_output(['fdtget', '-t', 'x' if numeric else 's', str(DTB), node, name], text=True).strip()
    return [int(word, 16) for word in raw.split()] if numeric else raw


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    import runpy
    runpy.run_path(str(Path(__file__).with_name('future-start-audit.py')))['main']()
    assert digest(DTB) == '253694054ecc829efbf918552f3264f5da06fa991e41572ff0f5b8464400870b'
    touch = '/soc/synaptics@0'
    serial = value('/aliases', 'spi19')
    assert serial == '/soc/qcom,qupv3_4_geni_se@1ac0000/spi@1a80000'
    assert value(touch, 'device,chip_name') == 'synaptics-s3910'
    assert value(serial, 'reg', True) == [0x1a80000, 0x4000]
    assert value(serial + '/hbp_spi@0', 'spi-max-frequency', True) == [19000000]
    assert value(serial + '/hbp_spi@0', 'spi-cs-setup', True) == [50, 0]
    assert value(touch, 'irq-gpio', True)[1:] == [158, 0x2008]
    pins = '/soc/pinctrl@f000000'
    assert value(pins, 'compatible') == 'qcom,canoe-tlmm'
    for index, kind in enumerate(('miso', 'mosi', 'clk', 'cs')):
        node = pins + '/qupv3_se19_spi_pins/qupv3_se19_spi_' + kind + '_active'
        assert value(node + '/mux', 'pins') == 'gpio' + str(48 + index)
        assert value(node + '/mux', 'function') == 'qup4_se0_l' + str(index)
        assert value(node + '/config', 'drive-strength', True) == [4]
    assert value(pins + '/pmx_ts_reset_active/ts_reset_active/mux', 'pins') == 'gpio159'
    assert value(pins + '/pmx_ts_int_active/ts_int_active/config', 'drive-strength', True) == [8]
    pmic = '/soc/arbiter@c400000/spmi@c426000/pmh0110@3'
    avdd = pmic + '/pinctrl@8800/ts_gpio_avdd_on-state'
    assert value(pmic, 'reg', True) == [3, 0]
    assert value(pmic + '/pinctrl@8800', 'reg', True) == [0x8800]
    assert value(touch, 'pinctrl-3', True) == value(avdd, 'phandle', True)
    assert value(avdd, 'pins') == 'gpio9' and value(avdd, 'power-source', True) == [1]
    assert value(avdd, 'qcom,drive-strength', True) == [2]
    supply = '/soc/rsc@18900000/drv@2/rpmh-regulator-l4b-e0'
    assert value(supply, 'qcom,resource-name') == 'L4B_E0'
    assert value(touch, 'power,vddi-supply', True) == value(supply + '/regulator-pmh0101-l4', 'phandle', True)
    assert value(touch, 'power,vddi_volt', True) == [1800000, 1800000]
    assert value('/soc/rsc@18900000/drv@2', 'qcom,tcs-offset', True) == [0xd00]
    assert value('/soc/rsc@18900000/drv@2', 'qcom,tcs-distance', True) == [0x2a0]
    assert value('/soc/rsc@18900000/drv@2/channel@0', 'qcom,tcs-config', True)[:2] == [2, 3]
    assert value('/soc/qcom,qupv3_4_geni_se@1ac0000', 'iommus', True)[1:] == [0x523, 0]
    assert value('/soc/qcom,gpi-dma@1a00000', 'iommus', True)[1:] == [0x536, 0]
    pin_source = (ANALYSIS / 'upstream/pinctrl-canoe.c').read_text()
    assert '#define REG_BASE 0x100000' in pin_source and '#define REG_SIZE 0x1000' in pin_source
    for number in (48, 49, 50, 51):
        assert f'PINGROUP({number}, qup4_se0_l{number - 48},' in pin_source
    clock_source = (ANALYSIS / 'upstream/gcc-canoe.c').read_text()
    for offset in ('0xa9014', '0x52018', '0x23548', '0x2354c', '0x23550', '0x23564', '0xa9004'):
        assert offset in clock_source
    gpu = '/soc/qcom,kgsl-3d0@3d00000'
    assert value(gpu, 'qcom,gpu-model') == 'Adreno840v2'
    assert value(gpu, 'qcom,chipid', True) == [0x44050a01]
    assert value(gpu, 'compatible').split()[0] == 'qcom,adreno-gpu-gen8-2-1'
    gpu_source = (ANALYSIS / 'upstream/adreno-gpulist.h').read_text()
    profile = gpu_source.split('adreno_gpu_core_gen8_2_1 = {', 1)[1].split('\n};', 1)[0]
    firmware = dict(re.findall(r'\.(aqefw_name|sqefw_name|gmufw_name|zap_name) = "([^"]+)"', profile))
    assert firmware == dict(aqefw_name='gen80200_aqe.fw', sqefw_name='gen80200_sqe.fw',
                            gmufw_name='gen80200_gmu.bin', zap_name='gen80200_zap.mbn')
    assert 'qcom,adreno-gpu-gen8-2-1' in profile
    assert value('/soc/qcom,gmu@3d37000', 'iommus', True) == [0x386, 5, 0]
    assert value('/soc/kgsl-smmu@3da0000', 'reg', True) == [0, 0x3da0000, 0, 0x40000]
    assert value('/soc/kgsl-smmu@3da0000', 'clocks', True) == [0x4f, 11]
    tbu = '/soc/kgsl-smmu@3da0000/gpu_qtb@3de8000'
    assert value(tbu, 'reg', True) == [0, 0x3de8000, 0, 0x1000]
    assert value(tbu, 'qcom,stream-id-range', True) == [0, 0x400]
    assert value(tbu, 'qcom,num-qtb-ports', True) == [2]
    assert 'qcom,qsmmuv500-tbu' in value(tbu, 'compatible')
    assert 'qcom,qtb500' in value(tbu, 'compatible')
    qtb_source = json.loads(Path(__file__).with_name('qtb500-source.json').read_text())
    assert digest(Path(__file__).parent / qtb_source['file']) == qtb_source['sha256']
    assert not qtb_source['compiled']
    ecats = (Path(__file__).parent / qtb_source['file']).read_text()
    assert 'phys = FIELD_GET(QTB_OVR_ECATS_OUTFLD0_PA, val);' in ecats
    assert qtb_source['transaction']['physical_address_shift'] == 12
    hfi_source = json.loads(Path(__file__).with_name('hfi-source.json').read_text())
    for name, expected in hfi_source['files'].items():
        assert digest(Path(__file__).parent / name) == expected
    assert not hfi_source['compiled']
    cx_source = json.loads(Path(__file__).with_name('cx-source.json').read_text())
    assert not cx_source['compiled']
    for name, expected in cx_source['files'].items():
        assert digest(Path(__file__).parent / name) == expected
    assert cx_source['scm']['init_argument'] == 9
    assert cx_source['touch']['legacy_gpio_subtypes'] == [1, 9]
    timer_source = json.loads(Path(__file__).with_name('timer-readback-source.json').read_text())
    assert not timer_source['compiled']
    for name, expected in timer_source['files'].items():
        assert digest(Path(__file__).parent / name) == expected
    registers = (Path(__file__).with_name('reference') / 'gen8_reg.h').read_text()
    for name, word in (('GEN8_GPU_CX_MISC_AO_COUNTER_LO', 0x27880),
                       ('GEN8_GPU_CX_MISC_AO_COUNTER_HI', 0x27881),
                       ('GEN8_GMUCX_AO_COUNTER_LO', 0x1f840), ('GEN8_GMUCX_AO_COUNTER_HI', 0x1f841)):
        assert int(re.search(r'#define\s+' + name + r'\s+(0x[0-9a-f]+)', registers).group(1), 16) == word
    assert [(word << 2) - 0x37000 for word in timer_source['seed']['word_indices']] == [0x67200, 0x67204]
    assert [(word << 2) - 0x37000 for word in timer_source['live_readback']['word_indices']] == [0x47100, 0x47104]
    implementation = (Path(__file__).with_name('reference') / 'adreno_gen8.c').read_text()
    live_function = implementation.split('static u64 gen8_read_alwayson(', 1)[1].split('\n}', 1)[0]
    assert 'GEN8_GMUCX_AO_COUNTER_HI' in live_function and 'GEN8_GMUCX_AO_COUNTER_LO' in live_function
    assert 'GEN8_GPU_CX_MISC_AO_COUNTER' not in live_function
    identity_source = json.loads(Path(__file__).with_name('identity-source.json').read_text())
    assert digest(Path(__file__).parent / identity_source['file']) == identity_source['sha256']
    assert not identity_source['compiled']
    arc_source = json.loads(Path(__file__).with_name('arc-source.json').read_text())
    assert not arc_source['compiled']
    for name, expected in arc_source['files'].items():
        assert digest(Path(__file__).parent / name) == expected
    clocks = json.loads(Path(__file__).with_name('clock-source.json').read_text())
    assert not clocks['compiled'] and not clocks['runtime']['frequency_measured']
    for name, expected in clocks['files'].items():
        assert digest(Path(__file__).parent / name) == expected
    assert value('/soc/clock-controller@100000', 'reg', True) == [0, 0x100000, 0, 0x1f4200]
    assert value('/soc/clock-controller@3d90000', 'reg', True) == [0, 0x3d90000, 0, 0x9800]
    reference = Path(__file__).with_name('reference')
    gpucc = (reference / 'gpucc-canoe.c').read_text()
    assert 'F(475000000, P_GPU_CC_PLL0_OUT_EVEN, 1, 0, 0)' in gpucc
    assert 'F(150000000, P_GPLL0_OUT_MAIN_DIV, 2, 0, 0)' in gpucc
    assert 'CLK_ALPHA_PLL_TYPE_TAYCAN_EKO_T = CLK_ALPHA_PLL_TYPE_TAYCAN_ELU' in (reference / 'clk-alpha-pll.h').read_text()
    assert '#define clk_alpha_pll_taycan_eko_t_ops clk_alpha_pll_lucid_evo_ops' in (reference / 'clk-alpha-pll.h').read_text()
    assert (ANALYSIS / 'upstream/gcc-canoe.c').read_bytes() == (reference / 'gcc-canoe.c').read_bytes()
    alpha = (reference / 'clk-alpha-pll.c').read_text()
    enabling = alpha.split('static int _alpha_pll_lucid_evo_enable(', 1)[1].split('\n}', 1)[0]
    assert enabling.index('LUCID_EVO_ENABLE_VOTE_RUN') < enabling.index('trion_pll_is_enabled')
    assert 'ret = clk_enable_regmap(hw);' in enabling and 'return wait_for_pll_enable_lock(pll);' in enabling
    gcc_pll = (reference / 'gcc-canoe.c').read_text().split('static struct clk_alpha_pll gcc_gpll0 = {', 1)[1].split('\n};', 1)[0]
    assert '.enable_reg = 0x52020' in gcc_pll and '.enable_mask = BIT(0)' in gcc_pll
    assert '.ops = &clk_alpha_pll_fixed_taycan_eko_t_ops' in gcc_pll
    assert '#define clk_alpha_pll_fixed_taycan_eko_t_ops clk_alpha_pll_fixed_lucid_evo_ops' in (reference / 'clk-alpha-pll.h').read_text()
    assert 'return regmap_update_bits(rclk->regmap, rclk->enable_reg,' in (reference / 'clk-regmap.c').read_text()
    configuring = alpha.split('void clk_lucid_evo_pll_configure(', 1)[1].split('\n}', 1)[0]
    preparing = alpha.split('static int _alpha_pll_lucid_evo_prepare(', 1)[1].split('\n}', 1)[0]
    assert 'regval &= LUCID_EVO_PLL_L_VAL_MASK;' in configuring
    assert 'if (regval)\n\t\treturn;' in configuring
    assert '(val & LUCID_OLE_PROCESS_CAL_L_VAL_MASK) >> LUCID_EVO_PLL_CAL_L_VAL_SHIFT' in preparing
    assert '#define LUCID_OLE_PROCESS_CAL_L_VAL_MASK\tGENMASK(23, 16)' in alpha
    assert preparing.index('LUCID_EVO_PCAL_NOT_DONE') < preparing.index('LUCID_OLE_PROCESS_CAL_L_VAL_MASK')
    boot = json.loads(Path(__file__).with_name('boot-source.json').read_text())
    assert not boot['compiled'] and not boot['runtime']['runtime_success_proven']
    ao = boot['runtime']['ao_mask_readback']
    assert int(ao['word'], 16) == 0x23b06 and int(ao['physical'], 16) == 0x3d00000 + 4 * 0x23b06
    assert int(ao['write'], 16) == 0xffffffff and int(ao['verify_mask'], 16) == 0x7f
    disable = (reference / 'adreno_gen8_gmu.c').read_text().split('void gen8_gmu_irq_disable(', 1)[1].split('\n}', 1)[0]
    assert 'GEN8_GMUAO_AO_HOST_INTERRUPT_MASK, UINT_MAX' in disable
    core = (reference / 'kgsl_gmu_core.h').read_text()
    for name, bit in (('GMU_INT_WDOG_BITE', 0), ('GMU_INT_FENCE_ERR', 3), ('GMU_INT_HOST_AHB_BUS_ERR', 5)):
        assert re.search(r'#define\s+' + name + r'\s+BIT\(' + str(bit) + r'\)', core)
    boot_sequence = Path(__file__).with_name('GmuBootSeq.h').read_text()
    assert 'gmuBootAoMaskBits = 0x7f' in boot_sequence
    assert 'gmuBootAoMask, 0xffffffffU, gmuBootAoMaskBits, state)' in boot_sequence
    assert '(interrupt & 0x29U)' in boot_sequence
    first_boot = (reference / 'adreno_gen8_gmu.c').read_text().split('static int gen8_gmu_first_boot(', 1)[1].split('\nerr:', 1)[0]
    vendor_order = ['kgsl_pwrctrl_enable_cx_gdsc(', 'gmu_core_enable_clks(', 'gen8_scm_gpu_init_cx_regs(',
                    'gen8_cx_timer_init(', 'gen8_gmu_load_fw(', 'gen8_gmu_register_config(', 'gen8_gmu_device_start(']
    assert [first_boot.index(name) for name in vendor_order] == sorted(first_boot.index(name) for name in vendor_order)
    assert not boot['runtime']['host_order_correction']['fw_timeout_root_cause_confirmed']
    assert boot['runtime']['a840_reference_review']['revision'] == '5bbeb3b8d049a637a595090319835a49e58a8b56'
    reserve = (reference / 'kgsl_gmu_core.c').read_text().split('struct kgsl_memdesc *gmu_core_reserve_kernel_block(', 1)[1].split('\n}', 1)[0]
    assert 'int attrs = IOMMU_READ | IOMMU_WRITE | IOMMU_PRIV;' in reserve
    permissions = Path(__file__).with_name('GmuMemoryAccess.h').read_text()
    assert 'ArmSmmu4KPrivileged' in permissions and 'ArmSmmu4KExecute' in permissions
    memory = Path(__file__).with_name('GmuMemory.cpp').read_text()
    assert 'gmuMemoryPermissions(region.address)' in memory
    qtb = (reference / 'oneplus-sm8850-arm-smmu-qcom.c').read_text()
    for name, bit in (('QTB_OVR_ECATS_INFLD1_PNU', 13), ('QTB_OVR_ECATS_INFLD1_IND', 12)):
        assert re.search(r'#define\s+' + name + r'\s+BIT\(' + str(bit) + r'\)', qtb)
    assert int(qtb_source['transaction']['instruction_input1'], 16) == 0x3408
    assert boot['runtime']['gmu_privileged_mapping']['hardware_fix_validated']
    hfi_profile = json.loads((ANALYSIS / 'hfi-profile.json').read_text())
    assert hfi_profile['gpu_opp_hz'] == 222000000 and hfi_profile['gmu_opp_hz'] == 475000000
    assert hfi_profile['physical_voltage_indices_from_runtime_command_database'] and not hfi_profile['gmu_ab_enabled']
    assert not hfi_profile['passive_table_upload_only'] and hfi_profile['core_fw_start_enabled']
    for name, expected in boot['files'].items():
        assert digest(Path(__file__).parent / name) == expected
    assert value('/soc/qcom,gmu@3d37000', 'interrupts', True) == [0, 0x130, 4, 0, 0x131, 4]
    assert value('/soc/qcom,kgsl-3d0@3d00000', 'interrupts', True) == [0, 0x12c, 4, 0, 0x50, 4]
    assert [32 + number for number in (0x50, 0x12c, 0x130, 0x131)] == [112, 332, 336, 337]
    assert '.gbif = gen8_0_0_gbif_cx_regs' in profile
    assert 'ADRENO_REV_GEN8_2_1 = ADRENO_GPUREV_VALUE(8, 2, 1)' in (reference / 'adreno.h').read_text()
    assert 'GMU_VRB_SIZE' in (reference / 'kgsl_gmu_core.c').read_text()
    clock_node = '/soc/clock-controller@3d90000'
    assert value(clock_node, 'compatible').split()[0] == 'qcom,canoe-gpucc'
    for property_name, name, resource, phandle in (
            ('vdd_cx-supply', 'cxlvl', 'cx.lvl', 0x32), ('vdd_mx-supply', 'mxlvl', 'mx.lvl', 0x3c)):
        assert value(clock_node, property_name, True) == [phandle]
        supply_node = '/soc/rsc@18900000/drv@2/rpmh-regulator-' + name
        assert value(supply_node, 'qcom,resource-name') == resource
        regulator = supply_node + ('/regulator-pmh0110-g-s5-level' if name == 'cxlvl' else '/regulator-pmh0110-i-s10-level')
        assert value(regulator, 'phandle', True) == [phandle]
        assert value(regulator, 'qcom,init-voltage-level', True) == [0x180]
    assert value('/soc/qcom,gmu@3d37000', 'qcom,gmu-freq-table', True)[:2] == [475000000, 0x38]
    assert value('/soc/interrupt-controller@17000000', 'compatible') == 'arm,gic-v3'
    assert value('/soc/interrupt-controller@17000000', 'reg', True)[:4] == [0, 0x17000000, 0, 0x10000]
    assert value('/soc/rsc@18900000', 'interrupts', True) == [0, 3, 4, 0, 4, 4, 0, 5, 4]
    assert 32 + 5 == 37
    rsc = (Path(__file__).with_name('reference') / 'rpmh-rsc.c').read_text()
    sending = rsc.split('int rpmh_rsc_send_data(', 1)[1].split('\n}', 1)[0]
    assert 'msg->wait_for_compl' in sending and 'enable_tcs_irq(drv, tcs_id, true);' in sending
    for definition in ('QTB_OVR_DBG_FENCEREQ', 'QTB_OVR_DBG_FENCEACK', 'QTB_OVR_ECATS_INFLD0',
                       'QTB_OVR_ECATS_INFLD1', 'QTB_OVR_ECATS_INFLD2', 'QTB_OVR_ECATS_TRIGGER',
                       'QTB_OVR_ECATS_STATUS', 'QTB_OVR_ECATS_OUTFLD0'):
        assert definition in ecats
    smmu_clock = (Path(__file__).with_name('reference') / 'gpucc-kaanapali.c').read_text()
    branch = smmu_clock.split('static struct clk_branch gpu_cc_gpu_smmu_vote_clk = {', 1)[1].split('\n};', 1)[0]
    assert '.halt_reg = 0x7000' in branch and '.enable_reg = 0x7000' in branch
    actlr = value('/soc/kgsl-smmu@3da0000', 'qcom,actlr', True)
    assert any(actlr[index:index + 3] == [5, 0, 0x32b] for index in range(0, len(actlr), 3))
    context_source = json.loads(Path(__file__).with_name('context-bank-source.json').read_text())
    assert digest(Path(__file__).parent / context_source['file']) == context_source['sha256']
    assert not context_source['compiled']
    report = dict(dtb_path=str(DTB), dtb_sha256=digest(DTB), qualified_board='fairlady',
        touchscreen=dict(chip='S3910', serial_physical='0x01a80000', tlmm_gpio_base='0x0f100000',
            spi_pins=[48, 49, 50, 51], reset_gpio=159, attention_gpio=158,
            vddi='L4B_E0', vddi_mv=1800, avdd='PMH0110_D GPIO9 SID3 peripheral0x90',
            scoped_pmic_configuration_writes=True, legacy_gpio_subtypes=[1, 9],
            identity_paired_stable_reads=2, identity_upstream=identity_source,
            report_path='original native17 HID, primary usage 13/4',
            pio_or_se_dma_trial=True, gpi_dma_implemented=False, touch_firmware_flashing=False),
        gpu=dict(model='Adreno840v2', chipid='0x44050a01', compatible='qcom,adreno-gpu-gen8-2-1',
            firmware=firmware, vendor_profile_qualified=True,
            upstream_reference='zg7681/NativeAdreno-myron a8xx 5bbeb3b8d049a637a595090319835a49e58a8b56',
            reference_scope='A840 ring/CP/IRQ/CP-timer components; not qualified on fairlady Gen8.2.1',
            requires=['A840 firmware capture and validation', 'Gen8.2 GMU/AQE/CP and power sequencing',
                      'dedicated GPU SMMU and fences', 'Turnip target and Metal/native17 integration'],
            a740_forced_on_a840=False, gpucc_read_only_probe=True, gpu_cx_power_sequence=True,
            gpu_mmio_accesses='GPUCC/GCC clock config, GPU CX GBIF/GMU coldboot/HFI queues, GMU TCM/reset/CX timer, GPU SMMU/QTB500/SID5/HFI, command DB, AP RSC and read-only GICD',
            gpu_mmio_writes='GPUCC/GMU coldboot/cache/IRQ masks/CX timer, GPU CX GBIF, GPU SMMU/QTB500/SID5/HFI queues/VRB/trace AP RSC active CX/MX votes and GCC GPU divided-export bit16 plus AP GPLL0 vote bit0',
            gpu_arc_rail_vote_enabled=True, gpu_arc_boot_floor=0x180, rpmh_touch_gpu_serialized=True,
            gpu_arc_tcs_completion_irq_enabled=True, gpu_arc_gic_spi37_must_remain_disabled=True, gpu_arc_gic_read_only=True,
            arc_upstream=arc_source,
            gpu_secure_cx_init_request=9, gpu_cx_timer_seed_enabled=True, gpu_clock_rate_programmed=True,
            gpu_clock_nominal_hz=[475000000, 150000000], gpu_clock_frequency_measured=False,
        gpu_pll_cold_lval_verify_mask=0x00ffffff, gpu_pll_alpha_verify_mask=0xffff,
        gpu_pll_opaque_config_exact_readback_required=False, gpu_pll_unused_process_byte_required=False,
            gpu_shared_gpll0_retuned=False, gpu_shared_gpll0_vote_changed=True, gpu_shared_gpll0_vote_enabled=True,
        gpu_shared_gpll0_vote_register=0x52020, gpu_shared_gpll0_vote_bit=0, gpu_export_vote_bit=16,
            clocks_upstream=clocks,
            gpu_counter_instruction_separator='newline',
            gpu_cx_timer_live_offsets=[0x47100, 0x47104], gpu_cx_timer_seed_offsets=[0x67200, 0x67204],
            timer_readback_upstream=timer_source,
            cx_upstream=cx_source,
            gpu_engine_register_window_touched=True, gpu_cx_gbif_only=False, gpu_gx_engine_commands_enabled=True, gpu_gmu_window_touched=True,
            gpu_gmu_window='gmu@3d37000 (0x68000), ITCM/DTCM, reset, CX timer and HFI/log pointers',
            gpu_firmware_embedded_assets=4, gpu_firmware_uploaded=True,
            gpu_gmu_tcm_loaded=True, gpu_gmu_ddr_blocks_deferred=False,
            gpu_gmu_ddr_prealloc_regions=7, gpu_gmu_ddr_regions=19, gpu_gmu_ddr_pages=4263, gpu_gmu_ddr_copy_bytes=113288,
            gpu_gmu_atos_test_enabled=True, gpu_gmu_sid5_attached=True,
            gpu_gmu_sid5_temporary_route=False, gpu_gmu_atos_method='qcom-qtb500-ecats',
            gpu_gmu_bank_selection='unrouted-and-sctlr-m-clear', gpu_gmu_context_clear_before_programming=True,
            context_bank_upstream=context_source,
            qtb500_upstream=qtb_source, legacy_arm_tbu_interface_used=False,
            hfi_upstream=hfi_source, boot_upstream=boot,
            gpu_gmu_qtb500_pa_decode='field-get-bits63:12',
        gpu_hfi_prepared=True, gpu_hfi_controller_start_enabled=True, gpu_hfi_roundtrip_enabled=True,
        gpu_hfi_full_start_enabled=True, gpu_hfi_perf_bw_tables_enabled=True,
        gpu_aqe_feature_enabled=False, gpu_aqe_feature_explicitly_configured=False, gpu_hfi_feature_values=[],
        gpu_host_arena_uncached=True, gpu_vrb_bytes=4096, gpu_trace_bytes=16384,
        gpu_ap_ddr_bandwidth_floor_voted=False, gpu_hfi_query_id=None, gpu_hfi_query_type=None, gpu_hfi_table_ids=[15, 3], gpu_hfi_expected_acks=4, gpu_hfi_core_fw_start_enabled=True, gpu_hfi_start_enabled=True,
        gpu_hfi_start_commands=[15, 3, 14, 10], gpu_hfi_features=[], gpu_hfi_priorities=[0, 0, 0], gpu_vrb_context_from_sqe=True, gpu_hfi_queues=3, gpu_hfi_bytes=16384, gpu_log_bytes=65536,
        gpu_ap_ring_smoke_enabled=True, gpu_ap_hwsched_enabled=False,
            gpu_gmu_tcm_blocks=dict(itcm_words=127, dtcm_words=16, ddr_blocks=1, ddr_bytes=113288),
            gpu_power_enabled=True, gpu_gmu_start_enabled=True,
            gpu_acceleration_enabled=False),
        source_evidence_sha256={str(path.relative_to(DEVICE)): digest(path) for path in
            sorted((ANALYSIS / 'upstream').iterdir()) if path.is_file()},
        phone_operated=False, hardware_tested=False)
    (ANALYSIS / 'hardware-audit.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
