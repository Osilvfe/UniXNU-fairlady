from pathlib import Path
import runpy
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
previous = runpy.run_path(str(ROOT / 'scripts/test-fairlady-ui-roles.py'))
test = previous['TEST'].replace('UI_FRAMES==12', 'UI_FRAMES==16').replace('readCalls==84', 'readCalls==108')
test = test.replace('frame_count==12', 'frame_count==16').replace('n=12 e=0/0 b8', 'n=16 e=0/0 b8')
test = test.replace('strstr(line,"b9")', 'strstr(line,"b8")')
test = test.replace('"SpringBoard","backboardd","runningboardd"', '"lsd","containermanagerd","SpringBoard"')
test = test.replace('"SB absent"', '"LS absent"').replace('"BB absent"', '"CM absent"').replace('"RB absent"', '"SB absent"')
test = test.replace('actual SB/BB/RB main/worker probe', 'actual LS/CM/SB main/worker probe, rotating candidates and four pages')
rotation = r'''
 memset(tasks[0].threads,0,sizeof(tasks[0].threads));
 struct saved extraRegisters=registers[1];extraRegisters.pc=0x180004444ULL;extraRegisters.trap=(uint64_t)-36;
 struct thread extra={.state=TH_WAIT,.machine={&extraRegisters},.task=&tasks[0]};
 registers[1].trap=(uint64_t)-36;
 tasks[0].threads[0]=&threads[0];tasks[0].threads[1]=&threads[1];tasks[0].threads[2]=&extra;
 uiPublishedPasses=0;unsigned choices=0,pages=0;
 for(unsigned pass=0;pass<12;pass++){
  uiCapture();native_ui_snapshot();
  assert(!maps[0].references&&!threads[1].references&&!extra.references);
  if(uiSnapshot[1].pc==registers[1].pc)choices|=1;
  if(uiSnapshot[1].pc==extraRegisters.pc)choices|=2;
  pages|=1u<<(native_ui_passes%4);
 }
 assert(choices==3&&pages==15);
'''
test = test.replace(' native_ui_probe_start();', rotation + '\n native_ui_probe_start();', 1)
source = (ROOT / 'drivers/Display/UiProcessProbe.c').read_text()
body = source[source.index('struct proc;'):]
with tempfile.TemporaryDirectory(prefix='fairlady-lsd-probe-') as temporary:
    directory = Path(temporary)
    fixture = directory / 'probe.c'
    fixture.write_text('#define XNU_FAIRLADY_UI_ROLE_PROBE 1\n#define XNU_FAIRLADY_LSD_TRACE 1\n' + previous['PREFIX'] + body + test)
    binary = directory / 'probe'
    subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-Wno-misleading-indentation',
                    '-fsanitize=address,undefined', '-pthread', str(fixture), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True, timeout=30)
