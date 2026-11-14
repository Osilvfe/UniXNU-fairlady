from pathlib import Path


DEVICE = Path(__file__).resolve().parents[2]
template = DEVICE / 'patches/run104/build.py'
source = template.read_text()
changes = {
    "CURRENT = DEVICE / 'out/current/run104'": "CURRENT = DEVICE / 'out/current/run105'",
    "PREVIOUS = DEVICE / 'out/current/run103/build/fairlady'": "PREVIOUS = DEVICE / 'out/current/run104/build/fairlady'",
    'artifacts/current/run104/UniXNU-fairlady-run104-service-isolation-boot.img': 'artifacts/current/run105/UniXNU-fairlady-run105-idle-display-boot.img',
    'Refuse to overwrite a Run104 release': 'Refuse to overwrite a Run105 release',
    'patches/run104/console.patch': 'patches/run105/console.patch',
    'out/current/run103/analysis/console-compile-command.json': 'out/current/run104/analysis/console-compile-command.json',
    "old_execution = str(DEVICE / 'out/current/run92/build/fairlady/kernel/kern_exec.o')": "old_execution = str(DEVICE / 'out/current/run104/build/fairlady/kernel/kern_exec.o')",
    'out/current/run103/analysis/kernel-link-command.json': 'out/current/run104/analysis/kernel-link-command.json',
    'display_archive_identical_to_run103=True': 'display_archive_identical_to_run104=True',
    'initial_var_entries=207': 'initial_var_entries=208, idle_sleep_preference_experiment=True',
}
for before, after in changes.items():
    assert source.count(before) == 1, before
    source = source.replace(before, after)
namespace = {'__file__': str(Path(__file__).resolve()), '__name__': 'run105_build'}
exec(compile(source, str(template), 'exec'), namespace)


if __name__ == '__main__':
    namespace['main']()
