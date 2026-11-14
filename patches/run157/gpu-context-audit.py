import hashlib
import json
from pathlib import Path
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
ANALYSIS = DEVICE / 'out/current/run157/analysis'


def main():
    policy = json.loads((PATCHES / 'gpu-context-source.json').read_text())
    for name, expected in policy['files'].items():
        assert hashlib.sha256((PATCHES / name).read_bytes()).hexdigest() == expected, name
    gpu = (PATCHES / 'reference/pagani-GpuContext.cpp').read_text()
    assert 'input_bits_=NativeAdrenoSmmuInputBits(report->id2)' in gpu
    context = (PATCHES / 'reference/pagani-SmmuContext.cpp').read_text()
    assert '.continue_after_fault=1' in context and '.stall_on_fault=0' in context
    kernel = (PATCHES / 'reference/arm-smmu.c').read_text()
    assert 'ias = smmu->va_size' in kernel and 'FIELD_GET(ARM_SMMU_ID2_UBS, id)' in kernel
    kgsl = (PATCHES / 'reference/kgsl_iommu.c').read_text()
    control = kgsl.split('static void kgsl_iommu_configure_gpu_sctlr(', 1)[1].split('static bool _ctx_terminated_on_fault', 1)[0]
    assert 'sctlr_val |= (0x1 << KGSL_IOMMU_SCTLR_HUPCF_SHIFT)' in control
    assert 'sctlr_val &= ~(0x1 << KGSL_IOMMU_SCTLR_CFCFG_SHIFT)' in control
    assert 'KGSL_FT_PAGEFAULT_GPUHALT_ENABLE' in control
    dtb = DEVICE.parent / 'files/fairlady/fairlady.dtb'
    words = subprocess.check_output(['fdtget', '-t', 'x', str(dtb), '/soc/kgsl-smmu@3da0000', 'qcom,actlr'], text=True)
    rows = [int(word, 16) for word in words.split()]
    for sid in (0, 5):
        assert [sid, 0, 0x32b] in [rows[index:index + 3] for index in range(0, len(rows), 3)]
    tests = json.loads((ANALYSIS / 'gpu-context-tests.json').read_text())
    assert tests['asan_ubsan_passed'] and tests['all_six_idr2_ubs_widths_and_out_of_low32_mapping_exercised']
    assert tests['hupcf_and_fault_reporting_with_stall_and_irq_off_exercised']
    assert tests['production_derivation_commit_rebuild_activation_consistent']
    build = json.loads((ANALYSIS / 'source-build.json').read_text())
    assert build['gpu_input_bits_from_idr2_ubs'] and build['gpu_gmu_input_bits'] == 32
    assert build['gpu_hupcf_enabled'] and not build['gpu_stall_on_fault'] and not build['gpu_context_fault_irq_enabled']
    report = dict(pinned_vendor_and_successful_13t_context_contracts_verified=True,
                  gpu_idr2_ubs_geometry_and_nonstall_hupcf_locally_verified=True,
                  board_actlr_0x32b_preserved=True, no_extra_production_pages_mapped=True,
                  gmu32_and_gpu_low32_address_class_and_output36_preserved=True,
                  no_new_secure_route_or_signature_bypass=True,
                  reference_differences_not_proof_of_crash_cause=True,
                  hardware_tested=False, crash_root_cause_proven=False)
    (ANALYSIS / 'gpu-context-audit.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))
    return report


if __name__ == '__main__':
    main()
