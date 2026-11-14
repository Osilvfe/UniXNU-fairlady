import hashlib
import json
from pathlib import Path
import re


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent


def main():
    manifest = json.loads((PATCHES / 'sources.json').read_text())
    for entry in manifest['files']:
        source = DEVICE / entry['path']
        assert source.is_file() and not source.is_symlink(), source
        assert hashlib.sha256(source.read_bytes()).hexdigest() == entry['sha256'], source
    reference = PATCHES / 'reference'
    ids = (reference / 'secure_buffer.h').read_text()
    for name, value in (('VMID_HLOS', '0x3'), ('VMID_CP_PIXEL', '0xA'),
                        ('PERM_READ', '0x4'), ('PERM_WRITE', '0x2'), ('PERM_EXEC', '0x1')):
        assert re.search(r'\b' + name + r'\s*(?:=\s*)?' + value + r'\b', ids), name
    public = (reference / 'qcom-scm-public.h').read_text()
    assert 'struct qcom_scm_current_perm_info {\n\t__le32 vmid;\n\t__le32 perm;\n\t__le64 ctx;\n\t__le32 ctx_size;\n\t__le32 unused;\n};' in public
    tables = (reference / 'qcom-io-pgtable-alloc.c').read_text()
    assert '{{QCOM_SCM_VMID_HLOS,\n\t\t\t\t\t       PERM_READ | PERM_WRITE},\n\t\t\t\t\t      {vmid, PERM_READ}}' in tables
    assert 'return ret ? -EADDRNOTAVAIL : 0;' in tables
    assert 'is_secure_vmid(vmid) && io_pgtable_hyp_assign_page(vmid, page)' in tables
    arm = (reference / 'arm-smmu.c').read_text()
    assert 'pgtbl_info.vmid = smmu_domain->secure_vmid;' in arm
    assert 'arm_smmu_set_secure_vmid' in arm and 'smmu_domain->secure_vmid = vmid;' in arm
    qcom_tables = (reference / 'qcom-io-pgtable-arm.c').read_text()
    assert 'data->vmid = pgtbl_info->vmid;' in qcom_tables
    assert 'qcom_io_pgtable_alloc_page(data->vmid, gfp | __GFP_ZERO)' in qcom_tables
    old = DEVICE / 'patches/run160/reference'
    old_arm = (old / 'arm-smmu.c').read_text()
    assert old_arm != arm and 'secure_vmid' not in old_arm
    scm = (old / 'qcom_scm.c').read_text()
    assert '.cmd = QCOM_SCM_MP_ASSIGN,' in scm
    assert 'QCOM_SCM_ARGS(7, QCOM_SCM_RO, QCOM_SCM_VAL,\n\t\t\t\t\t QCOM_SCM_RO, QCOM_SCM_VAL, QCOM_SCM_RO,\n\t\t\t\t\t QCOM_SCM_VAL, QCOM_SCM_VAL)' in scm
    convention = (old / 'qcom_scm-smc.c').read_text()
    assert '#define SCM_SMC_FIRST_EXT_IDX\t(SCM_SMC_N_REG_ARGS - 1)' in convention
    assert 'smc.args[SCM_SMC_LAST_REG_IDX] = shm.paddr;' in convention
    assert 'QCOM_SCM_WAITQ_SLEEP\t2' in (old / 'qcom_scm.h').read_text()
    assert 'QCOM_SCM_WAITQ_WAKE\t3' in (old / 'qcom_scm.h').read_text()
    kgsl = (old / 'kgsl_sharedmem.c').read_text()
    lock = kgsl.split('int kgsl_lock_sgt(', 1)[1].split('int kgsl_unlock_sgt(', 1)[0]
    assert 'int source_vm = VMID_HLOS;' in lock and 'int dest_vm = VMID_CP_PIXEL;' in lock
    assert 'int dest_perms = PERM_READ | PERM_WRITE;' in lock
    domain = (old / 'kgsl_iommu.c').read_text().split('static int iommu_probe_secure_context(', 1)[1].split('static const char *', 1)[0]
    assert domain.index('qcom_iommu_set_secure_vmid(') < domain.index('iommu_attach_device(')
    assert 'gfx3d_secure' in domain and 'qcom_iommu_get_context_bank_nr' in domain
    assert 'QCOM_TZMEM_MODE_SHMBRIDGE' in (reference / 'qcom_tzmem.c').read_text()
    assert 'qtee_shmbridge_is_enabled()' in convention
    return dict(reference_files_verified=len(manifest['files']),
        vendor_secure_table_dual_ownership_confirmed=True,
        old_arm_smmu_reference_not_matching_vendor_revision=True,
        old_arm_smmu_reference_left_unchanged=True,
        no_secure_vmid_to_cbar_vmid_equivalence_assumed=True,
        shmbridge_metadata_prerequisite_not_bypassed=True,
        references_compiled_into_boot=False)


if __name__ == '__main__':
    print(json.dumps(main(), indent=2))
