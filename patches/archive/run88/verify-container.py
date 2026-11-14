from pathlib import Path


DEVICE = Path(__file__).resolve().parents[2]
previous = DEVICE / 'out/run74-analysis/verify-container.py'
source = previous.read_text().replace('run74', 'run88').replace('RUN74', 'RUN88')
source = source.replace('container-error-boot', 'store-readonly-boot').replace('run73', 'run87')
source = source.replace('analysis = Path(__file__).resolve().parent', "analysis = device / 'out/run88-analysis'")
source = source.replace("changed == ['EFI/UniXNU/Payloads/kernel.macho']",
                        "changed == ['EFI/UniXNU/Payloads/kernel.macho', 'EFI/UniXNU/unixnu.toml']")
source = source.replace("assert shlex.split(new_entry['args']) == shlex.split(old_entry['args'])", """
    old_args = shlex.split(old_entry['args'])
    expected = [value.replace('sheng-data-persist=0', 'sheng-data-persist=1') for value in old_args]
    expected += ['sheng-log-reserve=1024']
    assert shlex.split(new_entry['args']) == expected
    assert not any(value.startswith(('sheng-log=', 'sheng-data-reset=', 'sheng-aks=')) for value in expected)
    assert b'Fairlady store probe: physical writes disabled\\0' in prelinked
""")
source = source.replace("'arguments_unchanged_from_run87': True",
                        "'arguments_change_only_store_readonly_and_reserve': True")
exec(compile(source, str(previous), 'exec'), {'__file__': str(previous)})
