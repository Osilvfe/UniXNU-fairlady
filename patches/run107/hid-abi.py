import hashlib
import json
from pathlib import Path


DEVICE = Path(__file__).resolve().parents[2]
CURRENT = DEVICE / 'out/current/run107'
TEMPLATE = Path(__file__).with_name('upstream') / 'build-sheng-hid-input.py'


def prepare(reference=None, output=None):
    source = TEMPLATE.read_text()
    assert hashlib.sha256(source.encode()).hexdigest() == '764d5a61e936c290af43765f34aa9cb32a082f1404a426535d38a01a6f345ea6'
    reference = reference or CURRENT / 'analysis/hid-reference/kernel.prelinked.macho'
    output = output or CURRENT / 'build/fairlady/input'
    output.mkdir(parents=True, exist_ok=True)
    source = source.replace("OUT=ROOT/'build/sheng-hid-input'", 'OUT=Path(' + repr(str(output)) + ')')
    source = source.replace("p=ROOT/'build/xnu-prelink/native-owner-ufs-cpu-desktop-v9-hid-init-candidate.macho'",
                            'p=Path(' + repr(str(reference)) + ')')
    prefix = source[:source.index("print(run(['python3',ROOT/'scripts/build-arm-driver.py'")]
    namespace = {'__file__': str(DEVICE / 'out/linux-controller/scripts/build-sheng-hid-input.py'), '__name__': 'run107_hid_abi'}
    exec(compile(prefix, str(TEMPLATE), 'exec'), namespace)
    return source, namespace


def finish():
    source, namespace = prepare()
    start = source.index("obj=OUT/'NativeHidInput.o'")
    end = source.index("llvm=Path(run(['brew'")
    tail = source[start:end].replace('NativeHidInput', 'FairladyButtons').replace('14FairladyButtons', '15FairladyButtons')
    exec(compile(tail, str(TEMPLATE), 'exec'), namespace)
    report = dict(reference_sha256=namespace['plan']['candidate_sha256'],
        original_hid_text_sha256=namespace['plan']['original_executable_sha256']['com.apple.iokit.IOHIDFamily'],
        original_slots=207, original_instance_bytes=208, owned_slots=namespace['owned'],
        bindings={name: hex(value) for name, value in namespace['bindings'].items()},
        original_instruction_boundaries_verified=True, exact_compiled_vtable_verified=True, hardware_tested=False)
    (CURRENT / 'analysis/hid-abi.json').write_text(json.dumps(report, indent=2) + '\n')


if __name__ == '__main__':
    finish()
