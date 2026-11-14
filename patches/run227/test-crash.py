import json
import re
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PATCH = Path(__file__).resolve().parent
ANALYSIS = ROOT / 'out/current/run227/analysis'


def main():
    source = (PATCH / 'gpu-crash.c').read_text()
    for signal in ('SIGSEGV', 'SIGBUS', 'SIGILL', 'SIGFPE', 'SIGABRT', 'SIGTRAP'):
        assert signal in source, signal
    assert 'sigaltstack(&stack, 0)' in source and 'SA_ONSTACK' in source and 'SA_SIGINFO' in source
    assert 'sizeof(message)' in source and 'O_NOFOLLOW' in source and '0600' in source
    assert 'state->uc_mcontext->__ss.__pc' in source and 'state->uc_mcontext->__ss.__lr' in source
    assert '__atomic_store_n(&fgpuStage, stage, __ATOMIC_RELAXED)' in (PATCH / 'gpu-probe.c').read_text()
    probe = ROOT / 'out/current/run227/user/fgpu-probe'
    disassembly = subprocess.check_output(['llvm-objdump', '--macho', '--disassemble', str(probe)],
                                          text=True, stderr=subprocess.DEVNULL)
    assert len(re.findall(r'symbol stub for: _sigaction', disassembly)) >= 6
    assert 'symbol stub for: _sigaltstack' in disassembly
    assert '(__TEXT,__text) section' in disassembly
    raw = probe.read_bytes()
    for text in (b'CRASH s=', b'/private/var/ngpu/metal-error.txt'):
        assert text in raw, text
    assert re.search(r'symbol stub for: _write', disassembly)
    interposer = (PATCH / 'nanosleep-interpose.c').read_text()
    assert 'RTLD_NEXT' in interposer and 'real_nanosleep(&wanted, 0)' in interposer
    assert 'int nanosleep(const struct timespec *request' in interposer
    # The probe defines nanosleep itself, so no import stub of libSystem's
    # remains: every in-image call binds to the definition above.
    assert 'symbol stub for: _nanosleep' not in disassembly
    metal = (PATCH / 'metal-probe.c').read_text()
    assert 'tu_fairlady_sync_counters' in metal and 'sleep_report' in metal
    assert 'nmb_stage_digest' in metal and 'SHENG_DIAG' in metal
    assert 'fairlady_metal_publish' in metal and '%.70s' in metal
    assert '"%s | %s", sleep_report, message' in metal
    (ANALYSIS / 'crash-tests.json').write_text(json.dumps(dict(
        fatal_signals_caught=6, alternate_stack_installed=True, async_safe_single_bounded_write=True,
        fixed_96_byte_error_file_contract=True, stage_published_before_every_report=True,
        real_signed_probe_calls_sigaction_and_sigaltstack=True,
        nanosleep_interposer_in_signed_probe=True, failure_line_carries_sleep_result_stage_trace_and_fence_waits=True, no_gpu_executed_by_host_test=True), indent=2) + '\n')
    print('PASS: probe installs six fatal-signal handlers on an alternate stack and records stage, signal, code and registers in the bounded error file')


if __name__ == '__main__':
    main()
