#!/usr/bin/env python3
"""Execute the actual original-var bootstrap with an in-memory VFS and failure controls."""
import argparse
import copy
import json
from pathlib import Path
import runpy
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
HARNESS = r'''
#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
typedef uintptr_t user_addr_t;
typedef void *proc_t;
struct mount {unsigned value;};
typedef struct mount *mount_t;
typedef mount_t vfs_context_t;
enum vtype {VREG=1,VDIR=2,VLNK=5};
struct node {char path[1024],target[1024];enum vtype type;unsigned mode,uid,gid,refs;uint8_t *data;size_t size;mount_t mount;};
typedef struct node *vnode_t;
struct vnode_attr {unsigned va_mode,va_uid,va_gid;uint64_t va_data_size;};
struct mkdir_args {user_addr_t path;unsigned mode;};
struct symlink_args {user_addr_t path,link;};
struct readlink_args {user_addr_t path,buf;int count;};
enum {MAXPATHLEN=1024,VNODE_LOOKUP_NOFOLLOW=1,FREAD=1,FWRITE=2,O_CREAT=0x100,O_EXCL=0x200,O_NOFOLLOW=0x400,
      UIO_READ=0,UIO_WRITE=1,UIO_SYSSPACE=0,IO_NOAUTH=1,IO_UNIT=2,MNT_WAIT=1,Z_WAITOK=1};
#define NULLVP NULL
#define VATTR_INIT(attributes) memset(attributes,0,sizeof(*(attributes)))
#define VATTR_SET(attributes,key,value) ((attributes)->key=(value))
#define VATTR_WANTED(attributes,key) ((void)(attributes))
enum {GOOD,BAD_PARENT_MOUNT,BAD_PARENT_TYPE,COPYOUT_FAIL,MKDIR_FAIL,LOOKUP_FAIL,SETATTR_FAIL,GETATTR_FAIL,
      OPEN_FAIL,SHORT_WRITE,READ_CORRUPTION,FSYNC_FAIL,READLINK_FAIL,COPYIN_FAIL,ALLOC_FAIL,WRONG_FILE_MOUNT};
static unsigned scenario,nodes,allocations,frees,acquired,released,writes;
static struct mount expected_mount,wrong_mount;
static struct node filesystem[220];
static vnode_t find_node(const char *path){for(unsigned index=0;index<nodes;index++)if(!strcmp(filesystem[index].path,path))return &filesystem[index];return NULL;}
static vnode_t new_node(const char *path,enum vtype type){assert(nodes<220&&!find_node(path));vnode_t node=&filesystem[nodes++];strlcpy(node->path,path,sizeof(node->path));node->type=type;node->mount=&expected_mount;node->mode=0700;return node;}
static vfs_context_t vfs_context_current(void){return &expected_mount;}
static void *vfs_context_ucred(vfs_context_t context){assert(context==&expected_mount);return context;}
static proc_t vfs_context_proc(vfs_context_t context){return context;}
static void *kalloc_data(size_t count,int flags){assert(count==4096&&flags==Z_WAITOK);if(scenario==ALLOC_FAIL)return NULL;allocations++;return calloc(1,count);}
static void kfree_data(void *buffer,size_t count){assert(buffer&&count==4096);frees++;free(buffer);}
static int copyout(const void *source,user_addr_t target,size_t count){if(scenario==COPYOUT_FAIL)return EFAULT;memcpy((void *)target,source,count);return 0;}
static int copyin(user_addr_t source,void *target,size_t count){if(scenario==COPYIN_FAIL)return EFAULT;memcpy(target,(void *)source,count);return 0;}
static int vnode_lookup(const char *path,int flags,vnode_t *result,vfs_context_t context){assert(flags==VNODE_LOOKUP_NOFOLLOW&&context==&expected_mount);if(scenario==LOOKUP_FAIL)return EIO;*result=find_node(path);if(!*result)return ENOENT;(*result)->refs++;acquired++;return 0;}
static enum vtype vnode_vtype(vnode_t node){return node->type;}
static mount_t vnode_mount(vnode_t node){return node->mount;}
static void vnode_put(vnode_t node){assert(node&&node->refs);node->refs--;released++;}
static int vnode_setattr(vnode_t node,struct vnode_attr *attributes,vfs_context_t context){assert(context==&expected_mount&&node->refs);if(scenario==SETATTR_FAIL)return EPERM;node->mode=attributes->va_mode;node->uid=attributes->va_uid;node->gid=attributes->va_gid;return 0;}
static int vnode_getattr(vnode_t node,struct vnode_attr *attributes,vfs_context_t context){assert(context==&expected_mount&&node->refs);if(scenario==GETATTR_FAIL)return EIO;attributes->va_mode=node->mode;attributes->va_uid=node->uid;attributes->va_gid=node->gid;attributes->va_data_size=node->size;return 0;}
static int mkdir(proc_t process,struct mkdir_args *request,int32_t *result){assert(process==&expected_mount&&result&&request->mode==0700);if(scenario==MKDIR_FAIL)return EROFS;const char *path=(char *)request->path;if(find_node(path))return EEXIST;new_node(path,VDIR);return 0;}
static int vnode_open(const char *path,int flags,int mode,int extra,vnode_t *result,vfs_context_t context){assert(flags==(O_CREAT|O_EXCL|FREAD|FWRITE|O_NOFOLLOW)&&mode==0600&&!extra&&context==&expected_mount);if(scenario==OPEN_FAIL)return EACCES;if(find_node(path))return EEXIST;*result=new_node(path,VREG);(*result)->mode=mode;(*result)->refs++;acquired++;if(scenario==WRONG_FILE_MOUNT)(*result)->mount=&wrong_mount;return 0;}
static int vnode_close(vnode_t node,int flags,vfs_context_t context){assert(flags==(FREAD|FWRITE)&&context==&expected_mount);vnode_put(node);return 0;}
static int vn_rdwr(int operation,vnode_t node,caddr_t bytes,int count,int64_t offset,int space,int flags,void *cred,int *residual,proc_t process){assert(node->refs&&node->mount==&expected_mount&&node->type==VREG&&space==UIO_SYSSPACE&&cred==&expected_mount&&process==&expected_mount);*residual=0;if(operation==UIO_WRITE){assert(!offset&&flags==(IO_NOAUTH|IO_UNIT)&&!node->data);writes++;node->data=malloc((size_t)count);assert(node->data);memcpy(node->data,bytes,(size_t)count);node->size=(size_t)count;if(scenario==SHORT_WRITE)*residual=1;}else{assert(flags==IO_NOAUTH&&offset>=0&&(uint64_t)offset+(unsigned)count<=node->size);memcpy(bytes,node->data+offset,(size_t)count);if(scenario==READ_CORRUPTION&&count)bytes[0]^=1;}return 0;}
static int VNOP_FSYNC(vnode_t node,int flags,vfs_context_t context){assert(node->refs&&flags==MNT_WAIT&&context==&expected_mount);return scenario==FSYNC_FAIL?EIO:0;}
static int symlink(proc_t process,struct symlink_args *request,int32_t *result){assert(process==&expected_mount&&result);const char *path=(char *)request->link;if(find_node(path))return EEXIST;vnode_t node=new_node(path,VLNK);strlcpy(node->target,(char *)request->path,sizeof(node->target));return 0;}
static int readlink(proc_t process,struct readlink_args *request,int32_t *result){assert(process==&expected_mount);vnode_t node=find_node((char *)request->path);assert(node&&node->type==VLNK&&request->count>=37);*result=(int)strlen(node->target);memcpy((void *)request->buf,node->target,(size_t)*result);if(scenario==READLINK_FAIL)(*result)--;return 0;}
#include "InitialVarSeed.h"
static void reset(void){for(unsigned index=0;index<nodes;index++){assert(!filesystem[index].refs);free(filesystem[index].data);}memset(filesystem,0,sizeof(filesystem));nodes=allocations=frees=acquired=released=writes=0;native_owner_initial_var_entries=0;vnode_t root=new_node("/private/var",VDIR);if(scenario==BAD_PARENT_MOUNT)root->mount=&wrong_mount;if(scenario==BAD_PARENT_TYPE)root->type=VLNK;}
int main(void){
 const int errors[]={0,EXDEV,ENOTDIR,EFAULT,EROFS,EIO,EPERM,EIO,EACCES,EIO,EIO,EIO,EIO,EFAULT,ENOMEM,EINVAL};
 for(scenario=0;scenario<sizeof(errors)/sizeof(errors[0]);scenario++){
  reset();unsigned char scratch[4096]={0};int result=native_owner_initial_var_prepare(&expected_mount,(uintptr_t)scratch,&expected_mount);
  assert(result==errors[scenario]&&acquired==released&&allocations==frees);
  if(scenario!=GOOD){assert(native_owner_initial_var_entries<197);if(scenario==BAD_PARENT_MOUNT||scenario==BAD_PARENT_TYPE)assert(!writes&&nodes==1);continue;}
  assert(native_owner_initial_var_entries==197&&nodes==198);
  for(unsigned index=0;index<FAIRLADY_INITIAL_VAR_COUNT;index++){
   const struct FairladyInitialVarEntry *entry=&fairlady_initial_var_entries[index];vnode_t node=find_node(entry->path);
   assert(node&&node->mode==entry->mode&&node->uid==entry->owner&&node->gid==entry->group&&!node->refs);
   if(entry->kind==2){assert(node->size==entry->size);if(entry->size)assert(!memcmp(node->data,fairlady_initial_var_bytes+entry->offset,entry->size));}
   if(entry->kind==3)assert(!strcmp(node->target,entry->target));
  }
  unsigned previous_writes=writes;assert(native_owner_initial_var_prepare(&expected_mount,(uintptr_t)scratch,&expected_mount)==EEXIST);
  assert(writes==previous_writes&&acquired==released&&allocations==frees);
  vnode_t existing=find_node(fairlady_initial_var_entries[0].path);existing->mode^=1;native_owner_initial_var_entries=0;
  assert(native_owner_initial_var_prepare(&expected_mount,(uintptr_t)scratch,&expected_mount)==EINVAL);
  assert(existing->mode!=fairlady_initial_var_entries[0].mode&&writes==previous_writes&&acquired==released&&allocations==frees);
 }
 scenario=GOOD;reset();puts("PASS: actual 197-entry bootstrap, complete original content/ownership/modes/link, readback, no overwrite, RAM mount/type guards, allocation and 15 VFS failure controls, balanced references");
}
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--input', type=Path, required=True)
    parser.add_argument('--xnu', type=Path)
    args = parser.parse_args()
    if args.xnu:
        source = (args.xnu / 'bsd/kern/kern_exec.c').read_text()
        call = source.index('if (!error) error = native_owner_initial_var_prepare(p, scratch, data_mount);')
        check = source.rindex('if (actual != device || (vfs_flags(data_mount) & MNT_RDONLY)', 0, call)
        skeleton = source.index('if (!error) error = native_owner_data_skeleton(p, scratch, data_mount);', call)
        assert check < call < skeleton < source.index('if (!error) native_owner_data_stage = 4;', call)
        assert 'initial-var=%u/%u' in source
    generator = runpy.run_path(str(ROOT / 'scripts/build-fairlady-initial-var.py'))
    audit = json.loads((ROOT / 'out/run77-analysis/initial-var-audit.json').read_text())
    files = ROOT / 'out/run77-analysis/initial-var-originals'
    for mutation in ('listing', 'content', 'link'):
        broken = copy.deepcopy(audit)
        if mutation == 'listing':
            broken['listing_sha256'] = '0' * 64
        elif mutation == 'content':
            next(entry for entry in broken['entries'] if entry['kind'] == 'file')['sha256'] = '0' * 64
        else:
            next(entry for entry in broken['entries'] if entry['kind'] == 'symlink')['target'] = '/other'
        try:
            generator['generate'](broken, files)
        except ValueError:
            continue
        raise AssertionError('Invalid original input accepted: ' + mutation)
    with tempfile.TemporaryDirectory(prefix='fairlady-initial-var-') as temporary:
        temporary = Path(temporary)
        source, binary = temporary / 'seed.c', temporary / 'seed'
        source.write_text(HARNESS)
        subprocess.run(['cc', '-std=c11', '-D_DEFAULT_SOURCE', '-Wall', '-Wextra', '-Werror',
                        '-fsanitize=address,undefined', '-I' + str(ROOT / 'drivers/BootProgress'),
                        '-I' + str(args.input.resolve().parent), str(source), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True)


if __name__ == '__main__':
    main()
