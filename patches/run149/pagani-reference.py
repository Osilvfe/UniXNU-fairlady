import hashlib
import json
from pathlib import Path
import re
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
REFERENCES = DEVICE / 'out/reference'
ANALYSIS = DEVICE / 'out/current/run149/analysis'
PINS = {
    'device': ('unixnu-pagani-sm8750', 'd414fffd5b04eccae3610cbd7bedc760e45fcc45'),
    'gpu': ('pagani-adreno740', 'c61a603f7ced699439d20611d29c335757aa7f12'),
    'firmware': ('pagani-adrenofirmware', '505d0a1ac079339ee1486f0e19cfd8bd36a282a2'),
    'soc': ('pagani-sm8750-common', '669bceeaadc298e085f33d393c941eaca9e2c08c'),
    'record': ('unixnu-pagani-sm8750', '47ddb3ffc0e7b8f1d5cc2ccc4669be1cb03d4a0e'),
}


def main():
    sources = {}

    def read(component, path):
        directory, revision = PINS[component]
        actual = subprocess.check_output(['git', '-C', str(REFERENCES / directory),
                                          'rev-parse', revision + '^{commit}'], text=True).strip()
        assert actual == revision
        raw = subprocess.check_output(['git', '-C', str(REFERENCES / directory),
                                       'show', revision + ':' + path])
        sources[component + ':' + path] = dict(revision=revision, bytes=len(raw),
                                               sha256=hashlib.sha256(raw).hexdigest())
        return raw.decode()

    board = read('device', 'package/PaganiGpu.cpp')
    votes = read('device', 'package/PaganiGpuVotes.c')
    startup = read('firmware', 'AdrenoHfiStartup.c')
    hwinit = read('gpu', 'NativeAdrenoA830HwInit.cpp')
    cpinit = read('gpu', 'NativeAdrenoCpInit.cpp')
    context = read('gpu', 'NativeAdrenoGpuContext.cpp')
    gmu = read('soc', 'kits/Sm8750Platform/Sm8750Gmu.c')
    zap = read('soc', 'kits/Sm8750Platform/Sm8750GpuZap.c')
    record = read('record', 'STAGE6.md')

    tokens = ('Sm8750GmuColdStart(', 'Sm8750GmuSetPerformance(', 'Sm8750GmuGpuOob(',
              'g.ring.attach(', 'g.hardware.configure(', 'g.cp.run(', 'g.hardware.finish(',
              'scratch[0]!=packet[3]', 'native_adreno_publish(', 'return metal();')
    bringup = board.split('int start() {', 1)[1].split('extern "C" int pagani_gpu_start()', 1)[0]
    positions = [bringup.index(token) for token in tokens]
    assert positions == sorted(positions)
    assert 'ISSUE_CMD_RAW' not in board
    assert 'AdrenoHfiStartupConfig c={0}' in votes
    features = [int(value) for value in re.findall(r'message=11;n=3;p\[0\]=(\d+)', startup)]
    assert features == [12, 9]
    assert 'case AdrenoHfiStageCoreStart:message=14;n=1;p[0]=0;' in startup
    assert 'case AdrenoHfiStageStart:message=10;n=0;' in startup
    assert 'Sm8750GmuLoadAndStartHfi(d,c,&r->load)' in gmu
    assert 'AdrenoHfiStartupRun(' in gmu
    assert 'pair(0x816,sqe_iova)' in hwinit and 'pair(0x818,aqe_iova)' in hwinit
    assert 'checked(A830_CP_SQE_CNTL,1)' in hwinit
    finish = hwinit.split('IOReturn NativeAdrenoA830HwInit::finish(', 1)[1]
    assert finish.index('authenticate(cookie)') < finish.index('AdrenoPM4Type7(0x66,1,words)')
    assert finish.index('ring->wait(') < finish.index('A830_RB_GC_GMEM_PROTECT')
    assert 'config->sqe_base_programmed' in cpinit and 'ring->submit(' in cpinit
    assert 'GpuRingIova' in context and 'GpuMemptrsIova' in context
    assert '(i==0 || (a830_ && i==5))?5u:3u' in context
    for function in ('0x42000201', '0x42000202', '0x42000205'):
        assert function in zap
    assert '13,0x9b09a000,payload_bytes' in zap
    assert 'CMD s=4547 c=4547' in record and 'DISP G=40fps/20.1 C=0.0/259.4' in record
    assert '已进入桌面，颜色和文字正常' in record

    local = Path(__file__).with_name('GmuBootSeq.h').read_text()
    execution = Path(__file__).with_name('GmuBoot.cpp').read_text()
    assert 'const uint32_t hwsched[] = {0x30040b, 1, 1, 0};' in local
    assert 'gmuBootTransfer(*this, bootInput, packet, words, *activeBoot)' in execution
    assert 'id == 131' in execution

    report = dict(
        review_date='2026-11-04', source_sha256=sources,
        source_checks_passed=True, hardware_test_executed_here=False,
        reference_hardware_record=dict(device='OnePlus 13T / SM8750 / A830',
                                       os='iPadOS 17.7.11 / 21H461',
                                       run91_submitted=4547, run91_completed=4547,
                                       run91_bad=0, run91_gpu_presentations_per_second=40,
                                       run91_cpu_copy_frequency=0,
                                       metal_main8_desktop_confirmed=True,
                                       metal_main8_fresh_gpu_counters_available=False),
        successful_reference_path='AP-owned ring/CP, not HFI ISSUE_CMD_RAW',
        reference_optional_feature_ids=features,
        reference_enabled_optional_feature_ids=[],
        reference_hwsched_feature_enabled=False,
        successful_reference_signed_pas13=True,
        latest_standalone_integration_hardware_confirmed=False,
        local_path='HWSCHED enabled; CP commands through HFI ISSUE_CMD_RAW 131',
        ap_ring_on_sm8850_qualified=False, current_crash_cause_proven=False,
        recommendation='Evaluate a separately owned AP-ring profile using SM8850 firmware and registers; do not add AP SQE start to the current HWSCHED profile.',
        new_boot_built=False, firmware_modified=False, phone_operated=False)
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    (ANALYSIS / 'pagani-reference-audit.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))
    return report


if __name__ == '__main__':
    main()
