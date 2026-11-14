import argparse
import hashlib
import json
from pathlib import Path
import subprocess


DEVICE = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--profile', type=Path, default=DEVICE.parent / 'NativeAdreno-fairlady/fairlady/hardware.json')
    parser.add_argument('--report', type=Path, default=DEVICE / 'out/current/run109/analysis/gpu-profile-audit.json')
    arguments = parser.parse_args()
    profile = json.loads(arguments.profile.read_text())
    dtb = DEVICE.parent / 'files/fairlady/fairlady.dtb'
    dtb_sha256 = hashlib.sha256(dtb.read_bytes()).hexdigest()
    assert dtb_sha256 == '253694054ecc829efbf918552f3264f5da06fa991e41572ff0f5b8464400870b'

    def numbers(node, name):
        raw = subprocess.check_output(['fdtget', '-t', 'x', str(dtb), node, name], text=True)
        return [int(word, 16) for word in raw.split()]

    def strings(node, name):
        return subprocess.check_output(['fdtget', '-t', 's', str(dtb), node, name], text=True).strip().split()

    assert strings(profile['gpu_node'], 'qcom,gpu-model') == [profile['gpu_model']]
    assert numbers(profile['gpu_node'], 'qcom,chipid') == [int(profile['chipid'], 16)]
    assert strings(profile['gpu_node'], 'compatible')[0] == profile['compatible']
    assert strings(profile['gmu_node'], 'compatible') == [profile['gmu_compatible']]
    for kind in ('gpu', 'gmu'):
        node = profile[kind + '_node']
        windows = profile[kind + '_windows']
        assert strings(node, 'reg-names') == [window['name'] for window in windows]
        expected = []
        for window in windows:
            base, size = int(window['base'], 16), int(window['bytes'], 16)
            expected += [base >> 32, base & 0xffffffff, size >> 32, size & 0xffffffff]
        assert numbers(node, 'reg') == expected
        interrupts = profile[kind + '_interrupts']
        assert strings(node, 'interrupt-names') == [entry['name'] for entry in interrupts]
        assert numbers(node, 'interrupts') == [cell for entry in interrupts for cell in (0, entry['spi_index'], entry['flags'])]
        assert strings(node, 'clock-names') == profile[kind + '_clock_names']
    smmu = profile['smmu_node']
    assert strings(smmu, 'compatible') == profile['smmu_compatible']
    assert numbers(smmu, '#iommu-cells') == [profile['iommu_cells']]
    assert numbers(smmu, 'reg') == [0, int(profile['smmu_base'], 16), 0, int(profile['smmu_bytes'], 16)]
    handle = numbers(smmu, 'phandle')[0]
    for name, stream in profile['stream_ids'].items():
        node = profile['gmu_node'] if name == 'gmu' else profile['gpu_iommu_node'] + '/' + name
        assert numbers(node, 'iommus') == [handle, stream, 0], name
    assert numbers('/soc/apps-smmu@15000000', 'phandle')[0] != handle
    vendor = DEVICE / 'out/current/run109/analysis/upstream/adreno-gpulist.h'
    core = vendor.read_text().split('adreno_gpu_core_gen8_2_1 = {', 1)[1].split('\n};', 1)[0]
    for firmware in profile['firmware']:
        assert '"' + firmware + '"' in core, firmware
    report = dict(profile=str(arguments.profile), profile_sha256=hashlib.sha256(arguments.profile.read_bytes()).hexdigest(),
        dtb_sha256=dtb_sha256, vendor_source_sha256=hashlib.sha256(vendor.read_bytes()).hexdigest(),
        actual_windows_interrupts_clock_names_and_stream_phandles_verified=True,
        dedicated_gpu_smmu_not_apps_smmu=True, full_dtb_exported=False,
        gpu_mmio_accesses=False, gpu_acceleration_enabled=False, phone_operated=False, hardware_tested=False)
    arguments.report.parent.mkdir(parents=True, exist_ok=True)
    arguments.report.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
