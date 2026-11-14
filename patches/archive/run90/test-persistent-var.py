import json
from pathlib import Path
import runpy
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
ANALYSIS = DEVICE / 'out/run90-analysis'
harness = runpy.run_path(str(DEVICE / 'scripts/test-fairlady-initial-var.py'))['HARNESS']
start = harness.index('static int vnode_open(')
end = harness.index('static int vn_rdwr(', start)
harness = harness[:start] + r'''
static int vnode_open(const char *path,int flags,int mode,int extra,vnode_t *result,vfs_context_t context){
 assert((flags== (O_CREAT|O_EXCL|FREAD|FWRITE|O_NOFOLLOW)||flags==(FREAD|O_NOFOLLOW))&&mode==0600&&!extra&&context==&expected_mount);
 if(scenario==OPEN_FAIL)return EACCES;
 vnode_t node=find_node(path);
 if(flags&O_CREAT){if(node)return EEXIST;node=new_node(path,VREG);node->mode=mode;}
 else if(!node)return ENOENT;
 if(node->type==VLNK)return ELOOP;
 *result=node;node->refs++;acquired++;if(scenario==WRONG_FILE_MOUNT)node->mount=&wrong_mount;return 0;
}
static int vnode_close(vnode_t node,int flags,vfs_context_t context){assert((flags==(FREAD|FWRITE)||flags==FREAD)&&context==&expected_mount);vnode_put(node);return 0;}
''' + harness[end:]
start = harness.index('int main(void)')
harness = harness[:start] + r'''
static unsigned sync_calls,fail_sync_at=~0u,skeleton_calls;
static int VFS_SYNC(mount_t mount,int flags,vfs_context_t context){assert(mount==&expected_mount&&context==mount&&flags==MNT_WAIT);return sync_calls++==fail_sync_at?EIO:0;}
static int native_owner_data_skeleton(proc_t process,user_addr_t scratch,mount_t mount){assert(process==mount&&scratch&&mount==&expected_mount);skeleton_calls++;return 0;}
#include "PersistentVar.h"
static void boot_reset(void){native_owner_initial_var_entries=0;native_owner_persistent_init=native_owner_persistent_error=0;sync_calls=skeleton_calls=0;fail_sync_at=~0u;}
int main(void){
 unsigned char scratch[4096]={0};
 scenario=GOOD;reset();boot_reset();
 assert(!native_owner_persistent_prepare(&expected_mount,(uintptr_t)scratch,&expected_mount));
 assert(native_owner_persistent_init==2&&native_owner_initial_var_entries==197&&sync_calls==2&&skeleton_calls==1);
 assert(find_node(fairlady_var_marker_path)&&writes>1&&acquired==released&&allocations==frees);
 unsigned previous_writes=writes;
 vnode_t changed=find_node("/private/var/mobile/Library/Preferences/.GlobalPreferences.plist");
 if(!changed)for(unsigned index=0;index<nodes;index++)if(filesystem[index].type==VREG&&filesystem[index].size){changed=&filesystem[index];break;}
 assert(changed&&changed->size);changed->data[0]^=1;
 boot_reset();assert(!native_owner_persistent_prepare(&expected_mount,(uintptr_t)scratch,&expected_mount));
 assert(native_owner_persistent_init==3&&!native_owner_initial_var_entries&&!skeleton_calls&&!sync_calls&&writes==previous_writes);
 vnode_t marker=find_node(fairlady_var_marker_path);marker->data[0]^=1;
 boot_reset();assert(native_owner_persistent_prepare(&expected_mount,(uintptr_t)scratch,&expected_mount)==EIO);
 assert(native_owner_persistent_init==4&&writes==previous_writes);marker->data[0]^=1;
 marker->mode=0644;boot_reset();assert(native_owner_persistent_prepare(&expected_mount,(uintptr_t)scratch,&expected_mount)==EINVAL);
 assert(writes==previous_writes);marker->mode=0600;
 marker->uid=501;boot_reset();assert(native_owner_persistent_prepare(&expected_mount,(uintptr_t)scratch,&expected_mount)==EINVAL);marker->uid=0;
 marker->mount=&wrong_mount;boot_reset();assert(native_owner_persistent_prepare(&expected_mount,(uintptr_t)scratch,&expected_mount)==EINVAL);marker->mount=&expected_mount;
 marker->type=VLNK;boot_reset();assert(native_owner_persistent_prepare(&expected_mount,(uintptr_t)scratch,&expected_mount)==ELOOP);marker->type=VREG;
 for(unsigned failure=0;failure<2;failure++){
  scenario=GOOD;reset();boot_reset();fail_sync_at=failure;
  assert(native_owner_persistent_prepare(&expected_mount,(uintptr_t)scratch,&expected_mount)==EIO&&native_owner_persistent_init==4);
  assert((find_node(fairlady_var_marker_path)!=NULL)==(failure==1));
  boot_reset();assert(!native_owner_persistent_prepare(&expected_mount,(uintptr_t)scratch,&expected_mount));
  assert(native_owner_persistent_init==(failure==1?3:2));
 }
 scenario=GOOD;reset();boot_reset();
 assert(!native_owner_initial_var_prepare(&expected_mount,(uintptr_t)scratch,&expected_mount));
 previous_writes=writes;native_owner_initial_var_entries=0;
 assert(!native_owner_initial_var_prepare(&expected_mount,(uintptr_t)scratch,&expected_mount)&&native_owner_initial_var_entries==197&&writes==previous_writes);
 vnode_t file=NULL;for(unsigned index=0;index<nodes;index++)if(filesystem[index].type==VREG&&filesystem[index].size){file=&filesystem[index];break;}
 assert(file);file->data[0]^=1;boot_reset();assert(native_owner_persistent_prepare(&expected_mount,(uintptr_t)scratch,&expected_mount)==EIO&&writes==previous_writes&&!find_node(fairlady_var_marker_path));
 scenario=GOOD;reset();boot_reset();scenario=SHORT_WRITE;
 assert(native_owner_persistent_prepare(&expected_mount,(uintptr_t)scratch,&expected_mount)==EIO&&!find_node(fairlady_var_marker_path));
 scenario=GOOD;reset();boot_reset();scenario=FSYNC_FAIL;
 assert(native_owner_persistent_prepare(&expected_mount,(uintptr_t)scratch,&expected_mount)==EIO&&!find_node(fairlady_var_marker_path));
 scenario=GOOD;reset();assert(acquired==released&&allocations==frees);
 puts("PASS persistent var: fresh197+durable marker, resumed skip preserves edits, exact partial retry, corrupt/foreign marker refusal, sync/short-write/fsync failures");
}
'''
source = ANALYSIS / 'persistent-var-test.c'
source.write_text(harness)
binary = ANALYSIS / 'test-persistent-var'
command = ['clang', '-std=c11', '-D_DEFAULT_SOURCE', '-DXNU_FAIRLADY_PERSIST_DATA=1',
           '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined',
           '-I' + str(DEVICE / 'drivers/BootProgress'),
           '-I' + str(DEVICE / 'out/run78-build/fairlady/initial-var'), str(source), '-o', str(binary)]
with (ANALYSIS / 'persistent-var.log').open('wb') as stream:
    subprocess.run(command, stdout=stream, stderr=subprocess.STDOUT, check=True)
    subprocess.run([str(binary)], stdout=stream, stderr=subprocess.STDOUT, check=True)
print('persistent-var passed', flush=True)
