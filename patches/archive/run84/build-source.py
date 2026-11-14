import json
from pathlib import Path


DEVICE = Path(__file__).resolve().parents[2]
previous = DEVICE / 'patches/run83/build-source.py'
source = previous.read_text().replace('out/run83', 'out/run84')
source = source.replace("PREVIOUS = DEVICE / 'out/run82-analysis'", "PREVIOUS = DEVICE / 'out/run83-analysis'")
source = source.replace('out/run82-build/fairlady/display', 'out/run83-build/fairlady/display')
source = source.replace('out/run82-build/fairlady/boot-progress/libBootProgress.a',
                        'out/run83-build/fairlady/boot-progress/libBootProgress.a')
builder = {'__file__': str(previous), '__name__': 'previous_source_builder'}
exec(compile(source, str(previous), 'exec'), builder)
original_run = builder['run']
ANALYSIS, OUTPUT, BASE = builder['ANALYSIS'], builder['OUTPUT'], builder['BASE']


def run(name, command, directory=DEVICE):
    if name == 'console-compile':
        command += ['-DXNU_FAIRLADY_SCANOUT_HUD=1']
    if name == 'display-archive':
        recipe = DEVICE / 'out/run69-build/fairlady/tree/build/native-legacy-display/fairlady-compile-command.json'
        compile_command = json.loads(recipe.read_text())
        source_index, = [index for index, value in enumerate(compile_command) if value.endswith('/FairladyDisplay.cpp')]
        compile_command[source_index] = str(DEVICE / 'drivers/Display/FairladyDisplay.cpp')
        compile_command[compile_command.index('-o') + 1] = str(OUTPUT / 'display/FairladyDisplay.o')
        original_run('fairlady-compile', compile_command, BASE / 'iokit/DEVELOPMENT')
        command.append(str(OUTPUT / 'display/FairladyDisplay.o'))
    original_run(name, command, directory)


builder['run'] = run
builder['main']()
report_path = ANALYSIS / 'source-build.json'
report = json.loads(report_path.read_text())
report.update(scanout_hud_explicitly_enabled=True, existing_gop_backend_unchanged=True)
report['source_sha256']['drivers/Display/FairladyDisplay.cpp'] = builder['digest'](DEVICE / 'drivers/Display/FairladyDisplay.cpp')
report_path.write_text(json.dumps(report, indent=2) + '\n')
