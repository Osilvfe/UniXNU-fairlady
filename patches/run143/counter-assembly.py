import hashlib
import json
from pathlib import Path
import re
import subprocess
import tempfile


DEVICE = Path(__file__).resolve().parents[2]
ANALYSIS = DEVICE / 'out/current/run143/analysis'


def inspect(path):
    disassembly = subprocess.check_output(['llvm-objdump', '--macho', '--disassemble', str(path)], text=True)
    return len(re.findall(r'\bmrs\s+x\d+,\s*CNTPCT_EL0\b', disassembly, re.IGNORECASE))


def main():
    compiler = json.loads((ANALYSIS / 'gmu-cx-compile-command.json').read_text())[0]
    counts = {}
    with tempfile.TemporaryDirectory(prefix='fairlady-run143-counter-') as temporary:
        directory = Path(temporary)
        for label, separator in (('semicolon', '; '), ('newline', '\\n\\t')):
            source = directory / (label + '.c')
            object_file = directory / (label + '.o')
            source.write_text('unsigned long long read_counter(void) { unsigned long long value; '
                '__asm__ volatile("isb' + separator + 'mrs %0, cntpct_el0" : "=r"(value) :: "memory"); return value; }\n')
            subprocess.run([compiler, '--target=arm64-apple-ios17.0', '-O2', '-c', str(source), '-o', str(object_file)], check=True)
            counts[label] = inspect(object_file)
    assert counts == dict(semicolon=0, newline=1), counts
    previous = DEVICE / 'out/current/run125/build/fairlady/gpu/GmuCx.o'
    current = DEVICE / 'out/current/run143/build/fairlady/gpu/GmuCx.o'
    assert inspect(previous) == 0
    actual = inspect(current)
    assert actual >= 4, actual
    report = dict(probe_counter_instructions=counts, run125_actual_counter_instructions=0,
        run143_actual_counter_instructions=actual,
        current_object_sha256=hashlib.sha256(current.read_bytes()).hexdigest(),
        previous_object_sha256=hashlib.sha256(previous.read_bytes()).hexdigest(),
        macho_semicolon_comment_root_cause_reproduced=True, hardware_tested=False)
    (ANALYSIS / 'counter-assembly.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
