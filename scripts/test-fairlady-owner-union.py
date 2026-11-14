#!/usr/bin/env python3
"""Test the applied owner-mount source with synthetic VFS and authorization failures."""
import argparse
from pathlib import Path
import subprocess
import tempfile


def function(source, name):
    start = source.index('\nstatic int\n' + name + '(') + 1
    opening = source.index('{', start)
    depth, position = 1, opening + 1
    while depth:
        depth += (source[position] == '{') - (source[position] == '}')
        position += 1
    return source[start:position]


HARNESS = r'''
#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define EAUTH 80
#define NODEV (-1)
#define NULLVP NULL
#define USER_ADDR_NULL 0
#define MNT_RDONLY 1
#define MNT_UNION 32
typedef int dev_t;
typedef uintptr_t user_addr_t;
typedef uintptr_t user64_addr_t;
struct process { int pid; const char *p_name; };
typedef struct process *proc_t;
struct mounted;
struct node { struct mounted *mount, *mountedhere; dev_t device; };
typedef struct node *vnode_t;
struct stats { const char *f_fstypename; };
struct mounted { uint64_t flags; vnode_t device; struct stats stats; };
typedef struct mounted *mount_t;
struct mount_args { user_addr_t type, path; int flags; user_addr_t data; };
static struct node root_device_node = {.device=1}, cache_device_node = {.device=2};
static struct mounted os_mount = {MNT_RDONLY, &root_device_node, {"apfs"}};
static struct mounted cache_mount = {MNT_RDONLY, &cache_device_node, {"apfs"}};
static struct node original_root = {.mount=&os_mount}, cache_root = {.mount=&cache_mount};
static vnode_t rootvnode = &original_root;
static int scenario, mounts, copies, root_checks, manifest_publications;
uint64_t dyld_flags;
volatile uint64_t native_owner_cache_dyld_flags;
static uint64_t commpage_flags;
static int proc_getpid(proc_t process) { return process->pid; }
static mount_t vnode_mount(vnode_t node) { return node->mount; }
static vnode_t vfs_devvp(mount_t mounted) { return mounted->device; }
static dev_t vnode_specrdev(vnode_t node) { return node->device; }
static void vnode_put(vnode_t node) { assert(node); }
static uint64_t vfs_flags(mount_t mounted) { return mounted->flags; }
static struct stats *vfs_statfs(mount_t mounted) { return &mounted->stats; }
static mount_t vnode_mountedhere(vnode_t node) { return node->mountedhere; }
static void *vfs_context_current(void) { return (void *)1; }
static int native_verified_block_root_authorized(dev_t device)
{
    if (device == 1) {
        root_checks++;
        return scenario != 1 && !(scenario == 10 && root_checks > 1);
    }
    return device == 2 && scenario != 9;
}
#if XNU_OWNER_BOOT_MANIFEST
static int native_owner_publish_boot_manifest(dev_t root, const char *root_uuid, dev_t cache, const char *cache_uuid)
{
    assert(root == 1 && cache == 2);
    assert(!strcmp(root_uuid, "DADD93F8-DBBF-4B17-A1DF-0F11E64172F7"));
    assert(!strcmp(cache_uuid, "96096B28-B6DC-4BC7-9D3A-2632A0FE53F1"));
    manifest_publications++;
    return scenario != 13;
}
#endif
static size_t strlcpy(char *destination, const char *source, size_t capacity)
{
    snprintf(destination, capacity, "%s", source);
    return strlen(source);
}
static int native_verified_block_volume_device(const char *uuid, dev_t *device, char *path, size_t capacity)
{
    assert(!strcmp(uuid, "96096B28-B6DC-4BC7-9D3A-2632A0FE53F1"));
    if (scenario == 2) return 0;
    *device = 2;
    strlcpy(path, "/dev/disk3s1", capacity);
    return 1;
}
static int copyout(const void *source, user_addr_t destination, size_t size)
{
    if (++copies == 1 && scenario == 3) return EFAULT;
    memcpy((void *)destination, source, size);
    return 0;
}
static int mount(proc_t process, struct mount_args *request, int32_t *result)
{
    assert(process->pid == 1 && result);
    assert(!strcmp((const char *)request->type, "apfs"));
    assert(!strcmp((const char *)request->path, XNU_OWNER_UNION_SYSTEMOS ? "/" : "/private/preboot"));
    assert(request->flags == (MNT_RDONLY | (XNU_OWNER_UNION_SYSTEMOS ? MNT_UNION : 0)));
    const uint8_t *payload = (const uint8_t *)request->data;
    user64_addr_t specification;
    uint64_t flags;
    memcpy(&specification, payload, 8);
    memcpy(&flags, payload + 8, 8);
    assert(!strcmp((const char *)specification, "/dev/disk3s1") && flags == MNT_RDONLY);
    mounts++;
    if (scenario == 4) return EBUSY;
    if (scenario == 6) cache_mount.flags = 0;
    if (scenario == 7) cache_device_node.device = 3;
    if (scenario == 8) cache_mount.stats.f_fstypename = "other";
    if (XNU_OWNER_UNION_SYSTEMOS) {
        cache_mount.flags |= MNT_UNION;
        rootvnode = &cache_root;
        if (scenario != 11) original_root.mountedhere = &cache_mount;
    }
    return 0;
}
static int vnode_lookup(const char *path, int flags, vnode_t *node, void *context)
{
    assert(path && !flags && context == (void *)1);
    if (scenario == 5) return ENOENT;
    *node = &cache_root;
    return 0;
}
static void commpage_update_dyld_flags(uint64_t flags) { commpage_flags = flags; }
static void native_owner_cache_checkpoint(int status, int authorized) { (void)status; (void)authorized; }
'''

FIXTURE = r'''
int main(int argc, char **argv)
{
    assert(argc == 2);
    assert(sscanf(argv[1], "%d", &scenario) == 1);
    if (scenario == 12) os_mount.flags = 0;
    struct process process = {1, "launchd"};
    uint8_t scratch[4096] = {0};
    user_addr_t environment = 0;
    int error = native_owner_cache_prepare(&process, (user_addr_t)scratch, &environment);
    if (scenario && !(scenario == 11 && !XNU_OWNER_UNION_SYSTEMOS)) {
        assert(error && !dyld_flags && !commpage_flags);
        if (scenario != 10 && scenario != 13) assert(!environment);
        assert(!native_owner_init_exec_policy_ready(&process));
        if (scenario == 3) assert(error == EFAULT);
        if (scenario == 4) assert(error == EBUSY);
        if (scenario == 5) assert(error == ENOENT);
        if (scenario <= 3 || scenario == 12) assert(!mounts);
        if (scenario == 10) assert(!native_owner_cache_root_recheck);
        if (scenario == 13) assert(error == EAUTH && manifest_publications == 1);
    } else {
        assert(!error && native_owner_cache_stage == 6);
        assert(manifest_publications == XNU_OWNER_BOOT_MANIFEST);
        assert(native_owner_cache_authorized && native_owner_cache_root_recheck);
        assert(native_owner_cache_native_union == XNU_OWNER_UNION_SYSTEMOS);
        assert(dyld_flags == 8 && commpage_flags == 8 && native_owner_cache_dyld_flags == 8);
        assert(native_owner_init_exec_policy_ready(&process));
        process.pid = 2;
        assert(!native_owner_init_exec_policy_ready(&process));
        process.pid = 1;
        process.p_name = "other";
        assert(!native_owner_init_exec_policy_ready(&process));
        if (XNU_OWNER_UNION_SYSTEMOS) assert(!environment);
        else {
            const user64_addr_t *vector = (const user64_addr_t *)environment;
            assert(vector[0] && !vector[1]);
            assert(!strcmp((const char *)vector[0],
                "DYLD_SHARED_CACHE_DIR=/private/preboot/System/Library/Caches/com.apple.dyld"));
        }
    }
    return 0;
}
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('xnu', type=Path)
    arguments = parser.parse_args()
    source = (arguments.xnu / 'bsd/kern/kern_exec.c').read_text()
    start = source.index('volatile int native_owner_cache_stage')
    end = source.index('void native_owner_cache_checkpoint(int, int);', start)
    extracted = source[start:end] + function(source, 'native_owner_cache_prepare')
    extracted += function(source, 'native_owner_init_exec_policy_ready')
    with tempfile.TemporaryDirectory(prefix='fairlady-owner-union-') as directory:
        path = Path(directory)
        fixture = path / 'union.c'
        fixture.write_text(HARNESS + extracted + FIXTURE)
        for union in (0, 1):
            for manifest in (0, 1):
                executable = path / f'union-{union}-manifest-{manifest}'
                subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined',
                                '-DXNU_OWNER_CACHE_STARTUP=1', '-DCONFIG_UNION_MOUNTS=1',
                                '-DXNU_OWNER_ROOT_VOLUME_UUID="DADD93F8-DBBF-4B17-A1DF-0F11E64172F7"',
                                '-DXNU_OWNER_CACHE_VOLUME_UUID="96096B28-B6DC-4BC7-9D3A-2632A0FE53F1"',
                                f'-DXNU_OWNER_BOOT_MANIFEST={manifest}', f'-DXNU_OWNER_UNION_SYSTEMOS={union}',
                                str(fixture), '-o', str(executable)], check=True)
                for scenario in range(14 if manifest else 13):
                    subprocess.run([str(executable), str(scenario)], check=True)
    print('PASS: union/nonunion, manifest on/off, RO device/graph checks, scoped init policy and publication failure refuses startup')


if __name__ == '__main__':
    main()
