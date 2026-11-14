from pathlib import Path
import runpy
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
previous = runpy.run_path(str(ROOT / 'scripts/test-fairlady-ui-roles.py'))
test = previous['TEST'].replace('UI_FRAMES==12', 'UI_FRAMES==16').replace('readCalls==84', 'readCalls==72')
test = test.replace('frame_count==12', 'frame_count==16').replace('n=12 e=0/0 b8', 'n=16 e=0/0 b8')
test = test.replace('strstr(line,"b9")', 'strstr(line,"b8")').replace('role<3', 'role<2')
test = test.replace('native_ui_seen==6', 'native_ui_seen==4').replace('native_ui_seen==3', 'native_ui_seen==2')
test = test.replace('"SpringBoard","backboardd","runningboardd"', '"lsd","installd","unused"')
test = test.replace('processCount=6;', 'processes[2]=(struct proc){"ignored",65,false,&threads[0],1};processCount=6;')
test = test.replace('"SB absent"', '"LS absent"').replace('"BB absent"', '"IN absent"').replace('"RB absent"', '"-- absent"')
test = test.replace('actual SB/BB/RB main/worker probe', 'actual LS/IN-only main/worker probe')
source = (ROOT / 'drivers/Display/UiProcessProbe.c').read_text()
body = source[source.index('struct proc;'):]
with tempfile.TemporaryDirectory(prefix='fairlady-lsd-activity-') as temporary:
    directory = Path(temporary)
    fixture = directory / 'probe.c'
    fixture.write_text('#define XNU_FAIRLADY_UI_ROLE_PROBE 1\n#define XNU_FAIRLADY_LSD_TRACE 1\n'
                       '#define XNU_FAIRLADY_LSD_ACTIVITY 1\n' + previous['PREFIX'] + body + test)
    binary = directory / 'probe'
    subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-Wno-misleading-indentation',
                    '-fsanitize=address,undefined', '-pthread', str(fixture), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True, timeout=30)
