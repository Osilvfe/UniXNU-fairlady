#!/usr/bin/env python3
"""Exercise the source role probe with independent processes, maps and workers."""
from pathlib import Path
import runpy
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
PREFIX = runpy.run_path(str(ROOT / 'scripts/test-fairlady-ui-probe.py'))['PREFIX']
TEST = r'''
static void *captureWorker(void *unused){(void)unused;uiCapture();return NULL;}
int main(void){
 assert(UI_PROCESSES==6&&UI_FRAMES==12);
 uiCapture();native_ui_snapshot();assert(native_ui_passes==1&&!native_ui_seen);
 struct map maps[3]={{0}};
 struct task tasks[3]={{0}};
 struct saved registers[6]={{0}};
 struct thread threads[6]={{0}};
 const char *names[]={"SpringBoard","backboardd","runningboardd"};
 for(unsigned role=0;role<3;role++){
  tasks[role]=(struct task){.task_shared_region_slide=0x362000,.map=&maps[role],.images=0x100000100ULL};
  for(unsigned slot=0;slot<2;slot++){
   unsigned index=role*2+slot;
   registers[index]=(struct saved){.pc=0x180000100ULL+index*16,.lr=0x180000200ULL+index*16,
    .trap=slot?(uint64_t)-36:(uint64_t)-31,.sp=0x100002000ULL,.fp=0x100002000ULL};
   threads[index]=(struct thread){.state=TH_WAIT,.machine={&registers[index]},.task=&tasks[role]};
   tasks[role].threads[slot]=&threads[index];
  }
  processes[role]=(struct proc){names[role],25+(int)role,false,&threads[role*2],1};
 }
 processes[3]=(struct proc){"containermanagerd",64,false,&threads[0],1};
 processes[4]=(struct proc){"SpringBoard",100,false,&threads[4],25};
 processes[5]=(struct proc){"backboardd_helper",101,false,&threads[0],1};
 processCount=6;
 struct saved before[6];memcpy(before,registers,sizeof(before));
 uiCapture();native_ui_snapshot();assert(native_ui_seen==6);
 assert(!memcmp(before,registers,sizeof(before))&&readCalls==84);
 for(unsigned role=0;role<3;role++){
  assert(!maps[role].references&&!tasks[role].busy&&uiSnapshot[role*2].scanned==2);
  for(unsigned slot=0;slot<2;slot++){
   unsigned index=role*2+slot;
   assert(uiSnapshot[index].pid==25+(int)role&&uiSnapshot[index].pc==registers[index].pc);
   assert(uiSnapshot[index].frame_count==12&&!uiSnapshot[index].frame_error&&!threads[index].references);
  }
  char line[96];native_ui_progress_line(role*3,line,sizeof(line));assert(strstr(line,"M=1/1 pc="));
  native_ui_progress_line(role*3+1,line,sizeof(line));assert(strstr(line,"n=12 e=0/0 b8"));
  native_ui_progress_line(role*3+2,line,sizeof(line));assert(strstr(line,"W1 s=1/1")&&strstr(line,"b9"));
 }
 maps[1].fail=true;tasks[2].busy=true;threads[0].sched_lock=true;
 uiCapture();native_ui_snapshot();assert(!uiSnapshot[0].sampled&&uiSnapshot[2].image_error&&!uiSnapshot[4].image);
 for(unsigned role=0;role<3;role++)assert(!maps[role].references&&!threads[role*2].references&&!threads[role*2+1].references);
 maps[1].fail=false;tasks[2].busy=false;threads[0].sched_lock=false;
 for(unsigned role=0;role<3;role++){
  registers[role*2+1].trap=368;
  for(unsigned index=0;index<32;index++)tasks[role].threads[index]=&threads[role*2+1];
 }
 uiCapture();native_ui_snapshot();assert(native_ui_seen==3);
 for(unsigned role=0;role<3;role++){
  assert(uiSnapshot[role*2].scanned==16&&!uiSnapshot[role*2+1].pid);
  assert(!maps[role].references&&!threads[role*2+1].references);
 }
 struct UiProcessState snapshot[UI_PROCESSES];memcpy(snapshot,uiSnapshot,sizeof(snapshot));
 assert(!pthread_mutex_lock(&gate));hold=true;entered=false;assert(!pthread_mutex_unlock(&gate));
 pthread_t worker;assert(!pthread_create(&worker,NULL,captureWorker,NULL));
 assert(!pthread_mutex_lock(&gate));while(!entered)assert(!pthread_cond_wait(&changed,&gate));assert(!pthread_mutex_unlock(&gate));
 for(unsigned index=0;index<1000;index++){native_ui_snapshot();assert(!memcmp(snapshot,uiSnapshot,sizeof(snapshot)));}
 assert(!pthread_mutex_lock(&gate));hold=false;assert(!pthread_cond_broadcast(&changed));assert(!pthread_mutex_unlock(&gate));
 assert(!pthread_join(worker,NULL));
 native_ui_probe_start();native_ui_probe_start();assert(spawnCalls==1&&!kernelWorker.references);
 processCount=0;uiCapture();native_ui_snapshot();assert(!native_ui_seen);
 char line[96];native_ui_progress_line(0,line,sizeof(line));assert(strstr(line,"SB absent"));
 native_ui_progress_line(3,line,sizeof(line));assert(strstr(line,"BB absent"));
 native_ui_progress_line(6,line,sizeof(line));assert(strstr(line,"RB absent"));
 native_ui_progress_line(9,line,sizeof(line));assert(!line[0]);
 puts("PASS: actual SB/BB/RB main/worker probe, disjoint slots, references, bounded reads and blocked-worker isolation");
}
'''


def main():
    source = (ROOT / 'drivers/Display/UiProcessProbe.c').read_text()
    body = source[source.index('struct proc;'):]
    with tempfile.TemporaryDirectory(prefix='fairlady-ui-roles-') as temporary:
        directory = Path(temporary)
        fixture = directory / 'probe.c'
        fixture.write_text('#define XNU_FAIRLADY_UI_ROLE_PROBE 1\n' + PREFIX + body + TEST)
        binary = directory / 'probe'
        subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-Wno-misleading-indentation',
                        '-fsanitize=address,undefined', '-pthread', str(fixture), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True, timeout=30)


if __name__ == '__main__':
    main()
