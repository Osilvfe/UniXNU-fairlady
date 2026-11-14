#!/usr/bin/env python3
"""Exercise the actual directory initializer with explicit VFS test doubles."""
import argparse
from pathlib import Path
import subprocess
import tempfile


HARNESS = r'''
#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef unsigned uid_t;
typedef unsigned gid_t;
typedef uintptr_t user_addr_t;
typedef void *proc_t;
struct mount { int value; };
typedef struct mount *mount_t;
struct node { unsigned mode, uid, gid; };
typedef struct node *vnode_t;
struct vnode_attr { unsigned va_mode, va_uid, va_gid; };
#define NULLVP NULL
#define VDIR 2
#define VNODE_LOOKUP_NOFOLLOW 1
#define VATTR_INIT(attributes) memset(attributes, 0, sizeof(*(attributes)))
#define VATTR_SET(attributes, name, value) ((attributes)->name = (value))
struct mkdir_args { user_addr_t path; unsigned mode; };
static struct mount expected_mount, wrong_mount;
static struct node node;
static unsigned scenario, creates, attributes_set, acquired, released;
static char last_path[128];
unsigned native_owner_data_directories;
static void *vfs_context_current(void) { return &expected_mount; }
static int copyout(const void *source, user_addr_t destination, size_t size)
{
    assert(size <= 128);
    if (scenario == 1) return EFAULT;
    memcpy((void *)destination, source, size);
    return 0;
}
static int mkdir(proc_t process, struct mkdir_args *request, int32_t *result)
{
    assert(process == &expected_mount && result);
    assert(!strncmp((char *)request->path, "/private/var/", 13));
    assert(!strstr((char *)request->path, ".."));
    snprintf(last_path, sizeof(last_path), "%s", (char *)request->path);
    creates++;
    if (scenario == 2) return EROFS;
    return scenario == 3 ? EEXIST : 0;
}
static int vnode_lookup(const char *path, int flags, vnode_t *directory, void *context)
{
    assert(!strcmp(path, last_path) && flags == VNODE_LOOKUP_NOFOLLOW && context == &expected_mount);
    if (scenario == 4) return EIO;
    acquired++;
    *directory = &node;
    return 0;
}
static int vnode_vtype(vnode_t directory) { assert(directory == &node); return scenario == 5 ? 5 : VDIR; }
static mount_t vnode_mount(vnode_t directory) { assert(directory == &node); return scenario == 6 ? &wrong_mount : &expected_mount; }
static int vnode_setattr(vnode_t directory, struct vnode_attr *attributes, void *context)
{
    assert(directory == &node && context == &expected_mount);
    attributes_set++;
    if (scenario == 7) return EPERM;
    unsigned mobile = !strncmp(last_path, "/private/var/mobile", 19);
    unsigned install_home = !strcmp(last_path, "/private/var/installd");
    unsigned owner = mobile ? 501 : install_home ? 33 : 0;
    unsigned group = !strcmp(last_path, "/private/var/empty") ? 3 : owner;
    assert(attributes->va_uid == owner && attributes->va_gid == group);
    if (install_home || group == 3) assert(attributes->va_mode == 0755);
    if (!strcmp(last_path, "/private/var/tmp")) assert(attributes->va_mode == 01777);
    if (!strcmp(last_path, "/private/var/db/timezone")) assert(attributes->va_mode == 0755 && !attributes->va_uid && !attributes->va_gid);
    if (!strcmp(last_path, "/private/var/keybags") || !strcmp(last_path, "/private/var/mobile/tmp"))
        assert(attributes->va_mode == 0700);
    return 0;
}
static void vnode_put(vnode_t directory) { assert(directory == &node); released++; }
'''


CASES = r'''
int main(void)
{
    const int errors[] = {0, EFAULT, EROFS, 0, EIO, EINVAL, EINVAL, EPERM};
    for (scenario = 0; scenario < sizeof(errors) / sizeof(errors[0]); scenario++) {
        unsigned char scratch[4096] = {0};
        creates = 0; attributes_set = 0; acquired = 0; released = 0; native_owner_data_directories = 0;
        int error = native_owner_data_skeleton(&expected_mount, (uintptr_t)scratch, &expected_mount);
        assert(error == errors[scenario] && acquired == released);
        if (!error) {
            assert(creates == 34 && native_owner_data_directories == 34);
            assert(attributes_set == (scenario == 3 ? 0 : 34));
        } else {
            assert(!native_owner_data_directories && creates <= 1);
        }
    }
    puts("PASS: actual 34-directory RAM initializer including original service homes; ownership/modes, existing directories, copy/mkdir/lookup/type/mount/setattr refusal and balanced vnode puts");
}
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--xnu', required=True, type=Path)
    args = parser.parse_args()
    source = (args.xnu / 'bsd/kern/kern_exec.c').read_text()
    start = source.index('static int\nnative_owner_data_skeleton(')
    end = source.index('\n#endif', start)
    initializer = source[start:end]
    assert initializer.count('{"/private/var/db/timezone", 0755, 0, 0}') == 1
    assert initializer.count('{"/private/var/empty", 0755, 0, 3}') == 1
    assert initializer.count('{"/private/var/installd", 0755, 33, 33}') == 1
    call = source.index('if (!error) error = native_owner_data_skeleton(p, scratch, data_mount);')
    check = source.rindex('if (actual != device || (vfs_flags(data_mount) & MNT_RDONLY)', 0, call)
    assert check < call < source.index('if (!error) native_owner_data_stage = 4;', call)
    with tempfile.TemporaryDirectory(prefix='fairlady-ram-data-') as directory:
        path = Path(directory)
        fixture = path / 'directories.c'
        executable = path / 'directories'
        fixture.write_text(HARNESS + initializer + CASES)
        subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined',
                        str(fixture), '-o', str(executable)], check=True)
        subprocess.run([str(executable)], check=True)


if __name__ == '__main__':
    main()
