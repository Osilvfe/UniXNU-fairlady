import hashlib
import json
from pathlib import Path
import re
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
DTB = DEVICE.parent / 'files/fairlady/fairlady.dtb'


def cells(node, name):
    raw = subprocess.check_output(['fdtget', '-t', 'x', str(DTB), node, name], text=True)
    return [int(word, 16) for word in raw.split()]


def children(node):
    return subprocess.check_output(['fdtget', '-l', str(DTB), node], text=True).split()


def main():
    assert hashlib.sha256(DTB.read_bytes()).hexdigest() == '253694054ecc829efbf918552f3264f5da06fa991e41572ff0f5b8464400870b'
    gpu = '/soc/qcom,kgsl-3d0@3d00000'
    bins = gpu + '/qcom,gpu-pwrlevel-bins'
    selected = []
    for name in children(bins):
        node = bins + '/' + name
        matches = []
        for row in children(node):
            entry = node + '/' + row
            if cells(entry, 'qcom,gpu-freq') != [222000000]:
                continue
            assert cells(entry, 'qcom,level') == [0x34]
            assert cells(entry, 'qcom,bus-freq') == [1]
            properties = subprocess.check_output(['fdtget', '-p', str(DTB), entry], text=True).split()
            assert 'qcom,cx-level' not in properties
            matches.append(entry)
        assert len(matches) == 1
        bin_properties = subprocess.check_output(['fdtget', '-p', str(DTB), node], text=True).split()
        speed_bin = cells(node, 'qcom,speed-bin')[0] if 'qcom,speed-bin' in bin_properties else None
        selected.append(dict(bin=name, speed_bin=speed_bin, entry=matches[0]))
    assert len(selected) == 4
    assert cells('/soc/qcom,gmu@3d37000', 'qcom,gmu-freq-table')[:2] == [475000000, 0x38]
    source = (PATCHES / 'GmuHfiTables.h').read_text()
    arrays = {}
    for name in ('ddr', 'cnoc'):
        values = re.search(r'const uint32_t ' + name + r'\[\] = \{([^}]+)\}', source).group(1)
        arrays[name] = [int(word.strip(), 0) for word in values.split(',')]
        assert arrays[name] == cells(gpu, 'qcom,bus-table-' + name)
    vendor = (PATCHES / 'reference/adreno-gpulist.h').read_text().split('adreno_gpu_core_gen8_2_1 = {', 1)[1].split('\n};', 1)[0]
    assert 'ADRENO_GMU_AB' not in vendor
    assert '.acv_perfmode_ddr_freq = MHZ_TO_KBPS(2736, 4)' in vendor
    threshold = 2736 * 1000000 * 4 // 1024
    assert threshold == 10687500 and 'ddr[level] >= 10687500' in source
    policy = json.loads((PATCHES / 'hfi-protocol-source.json').read_text())
    for name, expected in policy['files'].items():
        assert hashlib.sha256((PATCHES / name).read_bytes()).hexdigest() == expected
    report = dict(board_dtb_sha256=hashlib.sha256(DTB.read_bytes()).hexdigest(),
        source_revision=policy['revision'], all_four_power_profiles_share_selected_opp=selected,
        gpu_opp_hz=222000000, gpu_virtual_level=0x34, gmu_opp_hz=475000000, gmu_virtual_level=0x38,
        physical_voltage_indices_from_runtime_command_database=True, gx_cx_dependency=0xffffffff,
        safe_cpr_revision_independent_level=True, speed_bin_not_assumed=True,
        full_dvfs_table=False, bandwidth_levels=arrays, acv_performance_threshold_kbps=threshold,
        gmu_ab_enabled=False, passive_table_upload_only=False, core_fw_start_enabled=True,
        ap_bcm_bandwidth_vote=True, ap_bcm_ddr_level=len(arrays['ddr']) - 1,
        ap_bcm_ib_kbps=arrays['ddr'][-1], ap_bcm_ab_kbps=0,
        ap_bcm_retained_until_common_owner_exists=True, hardware_tested=False)
    target = DEVICE / 'out/current/run159/analysis/hfi-profile.json'
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
