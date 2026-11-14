#!/usr/bin/env python3
"""Exercise the actual UI probe with reference/lock and blocked-worker controls."""
from pathlib import Path
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
PREFIX = r'''
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <pthread.h>
typedef int wait_result_t;
typedef void *event_t;
enum { THREAD_UNINT=0, NSEC_PER_MSEC=1000000, THREAD_CONTINUE_NULL=0, TH_WAIT=1, TH_RUN=4, KERN_SUCCESS=0 };
#define THREAD_NULL NULL
#define VM_MAP_NULL NULL
struct saved {uint64_t pc,lr,trap,sp,fp;};
typedef struct saved arm_saved_state_t;
struct map {unsigned references;bool fail;};
typedef struct map *vm_map_t;
struct task {unsigned task_shared_region_slide;bool busy;vm_map_t map;uint64_t images;struct thread *threads[32];};
#define queue_iterate(head,entry,type,member) for(unsigned queueIndex=0;queueIndex<32&&(assert(task->busy&&interrupts),(entry)=(*(head))[queueIndex])!=NULL;queueIndex++)
typedef struct task *task_t;
struct thread {bool sched_lock;unsigned state,references;void (*continuation)(void);struct {arm_saved_state_t *upcb;} machine;task_t task;};
typedef struct thread *thread_t;
struct proc {const char *name;int pid;bool locked;thread_t thread;int parent;};
static struct proc processes[8];
static unsigned processCount,readCalls,spawnCalls;
static bool interrupts=true;
static bool inCallback;
static bool cacheUuidMismatch,listenerReadFail;
static int thread_lck_grp;
volatile uint32_t native_legacy_rpc_calls;
volatile int native_legacy_rpc_status=-1;
static pthread_mutex_t gate=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed=PTHREAD_COND_INITIALIZER;
static bool hold,entered;
char *proc_best_name(struct proc *process){return (char *)process->name;}
int proc_pid(struct proc *process){return process->pid;}
int proc_ppid(struct proc *process){return process->parent;}
uint32_t proc_getuid(struct proc *process){(void)process;return 501;}
void proc_lock(struct proc *process){assert(interrupts&&!process->locked);process->locked=true;}
void proc_unlock(struct proc *process){assert(interrupts&&process->locked);process->locked=false;}
thread_t proc_thread(struct proc *process){assert(process->locked);return process->thread;}
static void thread_reference(thread_t thread){assert(interrupts);thread->references++;}
static void thread_deallocate(thread_t thread){assert(interrupts&&thread->references);thread->references--;}
static bool ml_set_interrupts_enabled(bool enabled){bool old=interrupts;interrupts=enabled;return old;}
static bool simple_lock_try(bool *lock,int *group){assert(!interrupts&&group==&thread_lck_grp);if(*lock)return false;*lock=true;return true;}
static void thread_unlock(thread_t thread){assert(!interrupts&&thread->sched_lock);thread->sched_lock=false;}
static bool is_saved_state64(arm_saved_state_t *registers){(void)registers;return true;}
static uint64_t get_saved_state_pc(arm_saved_state_t *registers){return registers->pc;}
static uint64_t get_saved_state_lr(arm_saved_state_t *registers){return registers->lr;}
static uint64_t get_saved_state_sp(arm_saved_state_t *registers){return registers->sp;}
static uint64_t get_saved_state_fp(arm_saved_state_t *registers){return registers->fp;}
static uint64_t get_saved_state_reg(arm_saved_state_t *registers,unsigned index){assert(index==16);return registers->trap;}
static task_t get_threadtask(thread_t thread){assert(interrupts&&thread->references);return thread->task;}
static bool task_lock_try(task_t task){assert(interrupts);if(task->busy)return false;task->busy=true;return true;}
static void task_unlock(task_t task){assert(interrupts&&task->busy);task->busy=false;}
static uint64_t task_get_all_image_info_addr(task_t task){assert(task->busy);return task->images;}
static void vm_map_reference(vm_map_t map){assert(interrupts);map->references++;}
static void vm_map_deallocate(vm_map_t map){assert(interrupts&&map->references);map->references--;}
static int vm_map_read_user(vm_map_t map,uint64_t address,void *buffer,size_t size){
 assert(interrupts&&map->references&&!inCallback);readCalls++;if(map->fail)return 1;
 if(address==0x180000058ULL+0x362000){assert(size==16);unsigned char uuid[]={0x8f,0x97,0x04,0x52,0xc9,0xe3,0x3e,0x88,0xb1,0x14,0xfe,0xb1,0x86,0x4b,0xc9,0xe0};if(cacheUuidMismatch)uuid[0]=0;memcpy(buffer,uuid,16);return 0;}
 if(address==0x1e282dd48ULL+0x362000||address==0x1e282dda0ULL+0x362000||address==0x1de6341a8ULL+0x362000||address==0x1de6341a0ULL+0x362000){assert(size==8);if(listenerReadFail)return 1;uint64_t listener=address==0x1e282dd48ULL+0x362000?0x100008000ULL:0;memcpy(buffer,&listener,8);return 0;}
 if(address==0x100000100ULL){assert(size==16);uint64_t info[2]={((uint64_t)1<<32)|15,0x100000200ULL};memcpy(buffer,info,size);return 0;}
 if(address>=0x100002000ULL&&address<0x100002100ULL){assert(size==16);uint64_t frame[2]={address+16,0x180001000ULL+address-0x100002000ULL};memcpy(buffer,frame,size);return 0;}
 assert(address==0x100000200ULL&&size==8);uint64_t image=0x100100000ULL;memcpy(buffer,&image,8);return 0;
}
void proc_iterate(unsigned flags,int(*capture)(struct proc *,void *),void *arg,int(*filter)(struct proc *,void *),void *filterArg){
 assert(flags==5&&interrupts);assert(!pthread_mutex_lock(&gate));
 if(hold){entered=true;assert(!pthread_cond_broadcast(&changed));}
 while(hold)assert(!pthread_cond_wait(&changed,&gate));assert(!pthread_mutex_unlock(&gate));
 for(unsigned index=0;index<processCount;index++)if(filter(&processes[index],filterArg)){inCallback=true;assert(capture(&processes[index],arg)==0);inCallback=false;}
}
static struct thread kernelWorker;
static thread_t current_thread(void){return &kernelWorker;}
static void thread_set_thread_name(thread_t thread,const char *name){assert(thread==&kernelWorker&&!strcmp(name,"fairlady_ui_probe"));}
static void assert_wait_timeout(event_t event,int state,int count,int unit){assert(event&&state==0&&count==5000&&unit==1000000);}
static void thread_block(int continuation){assert(continuation==0);}
static int kernel_thread_start(void(*worker)(void *,wait_result_t),void *arg,thread_t *thread){assert(worker&&!arg);spawnCalls++;kernelWorker.references=1;*thread=&kernelWorker;return 0;}
'''
TEST = r'''
static void *captureWorker(void *unused){(void)unused;uiCapture();return NULL;}
int main(void){
 uiCapture();native_ui_snapshot();assert(native_ui_passes==1&&!native_ui_seen);
 char line[96];native_ui_progress_line(0,line,sizeof(line));assert(strstr(line,"CM absent"));
 struct saved registers={.pc=0x1d5800123ULL,.lr=0x100123456ULL,.trap=(uint64_t)-31};
 struct saved before=registers;
 struct map map={0};struct task task={.task_shared_region_slide=0x362000,.map=&map,.images=0x100000100ULL};
 struct thread thread={.state=TH_WAIT,.machine={&registers},.task=&task};
 processes[0]=(struct proc){"containermanagerd",77,false,&thread,1};processCount=1;
 uiCapture();native_ui_snapshot();assert(native_ui_seen==1&&!thread.references&&!map.references&&!task.busy&&!thread.sched_lock&&interrupts);
 assert(!memcmp(&before,&registers,sizeof(before))&&readCalls==7);
 assert(uiSnapshot[0].normal_listeners==1&&!uiSnapshot[0].error_listeners&&!uiSnapshot[0].listener_error);
 native_ui_progress_line(1,line,sizeof(line));assert(strstr(line,"L normal=1 permanent=0 e=0"));
 cacheUuidMismatch=true;uiCapture();native_ui_snapshot();assert(uiSnapshot[0].listener_error==2&&!uiSnapshot[0].normal_listeners);cacheUuidMismatch=false;
 listenerReadFail=true;uiCapture();native_ui_snapshot();assert(uiSnapshot[0].listener_error==3&&!uiSnapshot[0].normal_listeners);listenerReadFail=false;
 processes[1]=(struct proc){"containermanagerd",88,false,&thread,77};processCount=2;
 uiCapture();native_ui_snapshot();assert(uiSnapshot[0].pid==77&&!map.references&&!thread.references);processCount=1;
 native_ui_progress_line(0,line,sizeof(line));assert(strstr(line,"CM p=77/1 u=501 s=1/1 b=100100000 +=362000"));
 native_ui_progress_line(2,line,sizeof(line));assert(strstr(line,"main pc=1d5800123 lr=100123456 t=-31"));
 registers.sp=registers.fp=0x100002000ULL;
 uiCapture();native_ui_snapshot();assert(uiSnapshot[0].frame_count==8&&!uiSnapshot[0].frame_error&&!map.references);
 registers.fp=0x100002001ULL;
 unsigned frameReads=readCalls;uiCapture();native_ui_snapshot();assert(uiSnapshot[0].frame_error==1&&readCalls==frameReads+7);
 registers.fp=registers.sp+0x100010;uiCapture();native_ui_snapshot();assert(uiSnapshot[0].frame_error==1&&!uiSnapshot[0].frame_count);
 registers.sp=registers.fp=0;
 thread.state=TH_RUN;uiCapture();native_ui_snapshot();assert(!uiSnapshot[0].pc&&uiSnapshot[0].sampled);
 thread.state=TH_WAIT;thread.sched_lock=true;uiCapture();native_ui_snapshot();assert(!uiSnapshot[0].sampled&&thread.sched_lock&&interrupts);thread.sched_lock=false;
 task.busy=true;uiCapture();native_ui_snapshot();assert(task.busy&&!uiSnapshot[0].image&&!thread.references);task.busy=false;
 map.fail=true;uiCapture();native_ui_snapshot();assert(uiSnapshot[0].image_error&&!map.references&&!thread.references);map.fail=false;
 unsigned reads=readCalls;task.images=0x100;uiCapture();native_ui_snapshot();assert(readCalls==reads+5&&!uiSnapshot[0].image);task.images=0x100000100ULL;
 assert(!uiUserAddress(UINT64_MAX,32)&&!uiUserAddress(0x7fffffffffULL,32));
 processes[1]=(struct proc){"containermanagerd_system",211,false,&thread,1};
 processes[2]=(struct proc){"usermanagerd",212,false,&thread,1};processCount=3;
 uiCapture();native_ui_snapshot();assert(!uiSnapshot[1].pid&&!uiSnapshot[2].pid&&!map.references&&!thread.references);
 native_ui_progress_line(3,line,sizeof(line));assert(strstr(line,"C1 absent"));
 native_ui_progress_line(6,line,sizeof(line));assert(strstr(line,"C2 absent"));
 processCount=2;uiCapture();native_ui_snapshot();assert(!uiSnapshot[2].pid);processCount=1;
 struct saved parkedRegisters=registers;parkedRegisters.trap=368;
 struct thread parked={.state=TH_WAIT,.machine={&parkedRegisters},.task=&task};
 struct saved workerRegisters=registers;workerRegisters.trap=(uint64_t)-36;workerRegisters.sp=workerRegisters.fp=0x100002000ULL;
 struct thread background={.state=TH_WAIT,.machine={&workerRegisters},.task=&task};
 task.threads[0]=&thread;task.threads[1]=&parked;task.threads[2]=&background;task.threads[3]=&background;
 uiCapture();native_ui_snapshot();assert(uiSnapshot[0].scanned==4&&uiSnapshot[1].pid==77&&uiSnapshot[2].pid==77);
 assert(uiSnapshot[1].frame_count==8&&uiSnapshot[2].frame_count==8&&!background.references&&!parked.references&&!map.references);
 native_ui_progress_line(4,line,sizeof(line));assert(strstr(line,"t=-36 n=8 e=0/0"));
 native_ui_progress_line(5,line,sizeof(line));assert(strstr(line,"B4 180001040 180001050 180001060 180001070"));
 for(unsigned index=0;index<32;index++)task.threads[index]=&parked;
 uiCapture();native_ui_snapshot();assert(uiSnapshot[0].scanned==16&&!uiSnapshot[1].pid&&!uiSnapshot[2].pid&&!parked.references&&!map.references);
 memset(task.threads,0,sizeof(task.threads));
 uiCapture();native_ui_snapshot();struct UiProcessState snapshot[UI_PROCESSES];memcpy(snapshot,uiSnapshot,sizeof(snapshot));
 assert(!pthread_mutex_lock(&gate));hold=true;entered=false;assert(!pthread_mutex_unlock(&gate));
 pthread_t worker;assert(!pthread_create(&worker,NULL,captureWorker,NULL));
 assert(!pthread_mutex_lock(&gate));while(!entered)assert(!pthread_cond_wait(&changed,&gate));assert(!pthread_mutex_unlock(&gate));
 for(unsigned index=0;index<1000;index++){native_ui_snapshot();native_ui_progress_line(1,line,sizeof(line));assert(!memcmp(snapshot,uiSnapshot,sizeof(snapshot)));}
 assert(!pthread_mutex_lock(&gate));hold=false;assert(!pthread_cond_broadcast(&changed));assert(!pthread_mutex_unlock(&gate));assert(!pthread_join(worker,NULL));
 uiPublishLock=1;native_ui_snapshot();assert(!memcmp(snapshot,uiSnapshot,sizeof(snapshot)));uiPublishLock=0;
 native_ui_probe_start();native_ui_probe_start();assert(spawnCalls==1&&!kernelWorker.references);
 processCount=0;uiCapture();native_ui_snapshot();assert(!native_ui_seen&&!uiSnapshot[0].pid);
 puts("PASS: actual UI probe, first-thread reference/lock discipline, unchanged registers, runnable/busy/fault controls, bounded reads and blocked-worker isolation");
}
'''


def main():
    source = (ROOT / 'drivers/Display/UiProcessProbe.c').read_text()
    body = source[source.index('struct proc;'):]
    with tempfile.TemporaryDirectory(prefix='fairlady-ui-probe-') as directory:
        directory = Path(directory)
        fixture = directory / 'probe.c'
        fixture.write_text(PREFIX + body + TEST)
        binary = directory / 'probe'
        subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-Wno-misleading-indentation',
                        '-fsanitize=address,undefined', '-pthread', str(fixture), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True, timeout=30)


if __name__ == '__main__':
    main()
