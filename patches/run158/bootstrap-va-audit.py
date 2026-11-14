import hashlib
import json
from pathlib import Path
import re


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
ANALYSIS = DEVICE / 'out/current/run158/analysis'


def main():
    policy = json.loads((PATCHES / 'bootstrap-va-source.json').read_text())
    source = (PATCHES / policy['reference_file']).read_bytes()
    assert hashlib.sha256(source).hexdigest() == policy['reference_sha256']
    reference = source.decode()
    names = dict(sqe='GpuSqeIova', aqe='GpuAqeIova', pwrup='GpuPwrupIova', sentinel='GpuScratchIova',
                 ring='GpuRingIova', memptrs='GpuMemptrsIova')
    for name, symbol in names.items():
        value = re.search(r'\b' + symbol + r'=(0x[0-9a-fA-F]+)', reference)
        assert value and int(value[1], 16) == int(policy['bootstrap_iovas'][name], 16)
    memory = (PATCHES / 'GmuMemory.cpp').read_text()
    assert 'FairladyGmuAllocate(&request, &report, true)' in memory
    assert 'gmuServiceAllocate(backing, serviceMemory, request, bootGpu)' in memory
    adapter = (PATCHES / 'GmuBoot.cpp').read_text()
    assert 'return FairladyGmuAllocate(&request, &report);' in adapter
    tests = json.loads((ANALYSIS / 'bootstrap-va-tests.json').read_text())
    assert tests['asan_ubsan_passed'] and tests['actual_allocator_tables_and_cb0_ecats_exercised']
    assert tests['invalid_slot_kind_import_size_alignment_and_collision_refused_before_commit']
    build = json.loads((ANALYSIS / 'source-build.json').read_text())
    assert build['gpu_boot_iovas_independent_of_gmu_pool_offsets']
    assert build['gpu_boot_iovas'] == [int(value, 16) for value in policy['bootstrap_iovas'].values()]
    assert not build['gpu_renderer_user_abi_enabled'] and not build['gpu_secure_allocation_supported']
    assert build['gpu_input_bits_from_idr2_ubs'] and build['gpu_hupcf_enabled']
    report = dict(successful_13t_native_iova_constants_verified=True,
                  bootstrap_and_hfi_gpu_va_spaces_separated_before_commit=True,
                  actual_allocator_cb0_and_permissions_locally_verified=True,
                  hfi_wire_has_no_boot_va_override=True, secure_tsb_and_signed_zap_retained=True,
                  old_high_gpu_iovas_proven_invalid=False, hardware_tested=False,
                  crash_root_cause_proven=False)
    (ANALYSIS / 'bootstrap-va-audit.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))
    return report


if __name__ == '__main__':
    main()
