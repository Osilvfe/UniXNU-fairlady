import hashlib
import json
from pathlib import Path
import runpy
import subprocess
import tempfile


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
ANALYSIS = DEVICE / 'out/current/run160/analysis'


def audit():
    tests = json.loads((ANALYSIS / 'bus-tests.json').read_text())
    assert tests['asan_ubsan_passed']
    for name, expected in tests['source_sha256'].items():
        assert hashlib.sha256((PATCHES / name).read_bytes()).hexdigest() == expected, name
    changed = {'GpuStart.cpp', 'GmuRails.cpp', 'GmuRails.h', 'GpuExecSeq.h', 'GmuBoot.cpp'}
    for path in (DEVICE / 'patches/run154').iterdir():
        if path.suffix in ('.h', '.cpp') and path.name not in changed:
            assert path.read_bytes() == (PATCHES / path.name).read_bytes(), path.name
    start = (PATCHES / 'GpuStart.cpp').read_text()
    order = ['FairladyGmuCxInitialize(', 'FairladyGmuBusInitialize(', 'FairladyGmuLoad(',
             'FairladyGmuMemoryTest(', 'FairladyGmuBoot(', 'FairladyGpuExecute(']
    assert [start.index(name) for name in order] == sorted(start.index(name) for name in order)
    assert 'if (bus != kIOReturnSuccess) return;' in start
    assert 'B=%u' in start and 'GPUB s=%u/%d' in start
    adapter = (PATCHES / 'GmuRails.cpp').read_text().split('IOReturn FairladyGmuBusInitialize(', 1)[1]
    assert 'FairladyRpmhGuard guard;' in adapter
    assert 'port.rsc.map(0x18920000, 0x10000)' in adapter
    assert 'port.gic.map(0x17000000, 0x10000)' in adapter
    assert 'port.gmu.map(0x03d37000, 0x68000)' in adapter
    source = (PATCHES / 'GmuBusSeq.h').read_text()
    assert 'bandwidth[32 + state.ddrLevel * 8 + command]' in source
    assert 'state.ddrLevel = bandwidth[1] - 1;' in source
    assert 'gmuBusTransfer(port, state.addresses + 1, state.data + 1, 3, bandwidth[5]' in source
    assert 'state.irqStatus & bit' in source and 'state.tcsStatus == 1' in source
    assert 'address == addresses[requested]' in source
    assert 'port.write(' not in source and 'gic.write' not in adapter
    profile = runpy.run_path(str(PATCHES / 'hfi-profile.py'))
    gpu = '/soc/qcom,kgsl-3d0@3d00000'
    assert profile['cells'](gpu, 'qcom,bus-table-ddr')[-1] == 0x13ddf1f
    assert profile['cells'](gpu, 'qcom,bus-table-cnoc') == [0, 100]
    assert profile['cells']('/soc/rsc@18900000/drv@2/channel@0', 'qcom,tcs-config')[:2] == [2, 3]
    vendor = (PATCHES / 'reference/adreno_gen8_hwsched.c').read_text()
    assert vendor.index('icc_set_bw(pwr->icc_path, 0, kBps_to_icc') < vendor.index('ret = gen8_gmu_device_start(')
    quantize = (PATCHES / 'reference/adreno.c').read_text().split('u32 adreno_gmu_bus_ab_quantize(', 1)[1]
    assert '!adreno_dev->gmu_ab || (ab == INVALID_AB_VALUE)' in quantize
    report = dict(actual_production_bus_sequence_asan_ubsan=tests['asan_ubsan_passed'], runtime_command_db_addresses_and_vcd=True,
        board_ddr_ib_kbps=0x13ddf1f, board_cnoc_ib_kbps=100, ap_ab_kbps=0, ddr_level=11,
        ap_floor_retained=True, before_cm3_and_sqe=True, failures_stop_before_gmu_boot=True,
        touch_shared_rsc_lock_retained=True, conflicting_bcm_requests_refused=True,
        other_runtime_except_bus_and_sqe_match_run154=True, hardware_tested=False,
        aggregate_bandwidth_measured=False, crash_root_cause_proven=False)
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    (ANALYSIS / 'bus-audit.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


def main():
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='run160-bus-') as temporary:
        executable = Path(temporary) / 'bus-test'
        subprocess.run(['clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-g',
                        '-fsanitize=address,undefined', '-I' + str(PATCHES),
                        str(PATCHES / 'gmu-bus-test.cpp'), '-o', str(executable)], check=True)
        subprocess.run([str(executable)], check=True)
    sources = ('gmu-bus-test.cpp', 'GmuBusSeq.h', 'GmuRailsSeq.h', 'GmuHfiTables.h', 'hfi-database-fixture.h')
    receipt = dict(asan_ubsan_passed=True, hardware_tested=False,
        source_sha256={name: hashlib.sha256((PATCHES / name).read_bytes()).hexdigest() for name in sources})
    (ANALYSIS / 'bus-tests.json').write_text(json.dumps(receipt, indent=2) + '\n')
    print(json.dumps(audit(), indent=2))


if __name__ == '__main__':
    main()
