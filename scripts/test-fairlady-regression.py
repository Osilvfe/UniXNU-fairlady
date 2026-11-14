#!/usr/bin/env python3
"""Host-only checks of the source regression mount path and binary exceptions."""

import json
from pathlib import Path
import runpy
import subprocess
import tempfile
import unittest


DEVICE = Path(__file__).resolve().parents[1]
PRELINK = runpy.run_path(str(DEVICE / 'scripts/prelink-fairlady-regression.py'))
HARNESS = r'''
#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define MAXPATHLEN 1024
#define USER_ADDR_NULL 0
#define NULLVP NULL
#define VREG 1
#define VBLK 2
#define VDIR 3
#define MNT_RDONLY 1
typedef uintptr_t user_addr_t;
typedef uintptr_t user64_addr_t;
typedef void *proc_t;
struct node { int type; };
typedef struct node *vnode_t;
struct stats { const char *f_mntfromname; };
struct mount_args { user_addr_t type, path; int flags; user_addr_t data; };
static struct node root_node, cache_node = {VREG}, block_node = {VBLK};
static vnode_t rootvnode = &root_node;
static struct stats root_stats = {"/dev/disk0s1"};
static const char *cache_path, *available_device;
static unsigned version = 37, present = 1, mount_calls, copy_calls, fail_copy;
static int mount_error, publish_cache = 1;
static int PE_parse_boot_argn(const char *name, void *value, size_t length)
{ assert(!strcmp(name,"fairlady-regression") && length == 4); memcpy(value,&version,4); return present; }
static void *vfs_context_current(void) { return (void *)1; }
static void *vnode_mount(vnode_t node) { assert(node == rootvnode); return &root_stats; }
static struct stats *vfs_statfs(void *mounted) { return mounted; }
static int vnode_vtype(vnode_t node) { return node->type; }
static void vnode_put(vnode_t node) { assert(node == &cache_node || node == &block_node); }
static int vnode_lookup(const char *path, int flags, vnode_t *node, void *context)
{
    assert(!flags && context == (void *)1);
    if (cache_path && !strcmp(path,cache_path)) { *node = &cache_node; return 0; }
    if (available_device && !strcmp(path,available_device)) { *node = &block_node; return 0; }
    return ENOENT;
}
static int copyout(const void *source, user_addr_t destination, size_t size)
{
    if (++copy_calls == fail_copy) return EFAULT;
    memcpy((void *)destination,source,size);
    return 0;
}
static int mount(proc_t process, struct mount_args *request, int32_t *result)
{
    (void)process; (void)result;
    ++mount_calls;
    assert(request->flags == MNT_RDONLY);
    assert(!strcmp((const char *)request->type,"apfs"));
    assert(!strcmp((const char *)request->path,"/private/preboot"));
    const uint8_t *payload = (const uint8_t *)request->data;
    user64_addr_t specification; uint64_t flags; uint16_t mode; uint32_t owner;
    memcpy(&specification,payload,8); memcpy(&flags,payload+8,8); memcpy(&mode,payload+16,2);
    assert(!strcmp((const char *)specification,available_device));
    assert(flags == MNT_RDONLY && mode == 1);
    memcpy(&owner,payload+0x144,4); assert(owner == 99);
    memcpy(&owner,payload+0x148,4); assert(owner == 99);
    if (!mount_error && publish_cache)
        cache_path = "/private/preboot/System/Library/Caches/com.apple.dyld/dyld_shared_cache_arm64";
    return mount_error;
}
#include "fairlady_regression.h"
int main(int argc, char **argv)
{
    assert(argc == 2);
    const char *scenario = argv[1];
    if (!strcmp(scenario,"gate")) {
        assert(fairlady_regression_enabled());
        version = 36; assert(!fairlady_regression_enabled());
        version = 37; present = 0; assert(!fairlady_regression_enabled());
        return 0;
    }
    if (!strcmp(scenario,"release")) { assert(!fairlady_regression_enabled()); return 0; }
    const char *directory = "/private/preboot";
    int expected = 0;
    if (!strcmp(scenario,"existing-root")) {
        directory = "";
        cache_path = "/System/Library/Caches/com.apple.dyld/dyld_shared_cache_arm64";
    } else if (!strcmp(scenario,"existing-mnt1")) {
        directory = "/mnt1";
        cache_path = "/mnt1/System/Library/Caches/com.apple.dyld/dyld_shared_cache_arm64";
    } else if (!strncmp(scenario,"existing",8) || !strncmp(scenario,"copy",4)) {
        cache_path = "/private/preboot/System/Library/Caches/com.apple.dyld/dyld_shared_cache_arm64";
    } else {
        available_device = "/dev/disk3s1";
    }
    if (!strcmp(scenario,"copy-first")) { fail_copy = 1; expected = EFAULT; }
    if (!strcmp(scenario,"copy-vector")) { fail_copy = 2; expected = EFAULT; }
    if (!strcmp(scenario,"mount-copy")) { fail_copy = 1; expected = EFAULT; }
    if (!strcmp(scenario,"mount-error")) { mount_error = EBUSY; expected = EBUSY; }
    if (!strcmp(scenario,"mount-no-cache")) { publish_cache = 0; expected = ENOENT; }
    if (!strcmp(scenario,"skip-root")) { root_stats.f_mntfromname = available_device; expected = ENOENT; }
    if (!strcmp(scenario,"skip-container")) {
        root_stats.f_mntfromname = "/dev/disk3s1"; available_device = "/dev/disk3"; expected = ENOENT;
    }
    if (!strcmp(scenario,"existing-directory")) { cache_node.type = VDIR; expected = ENOENT; }
    uint8_t scratch[4096] = {};
    user_addr_t environment = 0;
    int error = fairlady_regression_cache_prepare(NULL,(user_addr_t)scratch,&environment);
    assert(error == expected);
    if (error) { assert(environment == 0); }
    else {
        assert(environment == (user_addr_t)scratch + 0x600);
        const user64_addr_t *vector = (const user64_addr_t *)environment;
        assert(vector[0] == (user_addr_t)scratch + 0x400 && vector[1] == 0);
        char expected_value[256];
        snprintf(expected_value,sizeof(expected_value),"DYLD_SHARED_CACHE_DIR=%s/System/Library/Caches/com.apple.dyld",directory);
        assert(!strcmp((const char *)vector[0],expected_value));
    }
    if (!strncmp(scenario,"skip",4) || !strncmp(scenario,"existing",8) || !strncmp(scenario,"copy",4) || !strcmp(scenario,"mount-copy"))
        assert(mount_calls == 0);
    else assert(mount_calls == 1);
    return 0;
}
'''


class SourceRegressionTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temporary = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.temporary.cleanup)
        cls.directory = Path(cls.temporary.name)
        patch = (DEVICE / 'patches/run37/xnu.patch').read_text()
        addition = patch.split('+++ b/bsd/kern/fairlady_regression.h\n', 1)[1].split('\n--- ', 1)[0]
        header = '\n'.join(line[1:] for line in addition.splitlines() if line.startswith('+')) + '\n'
        (cls.directory / 'fairlady_regression.h').write_text(header)
        (cls.directory / 'harness.c').write_text(HARNESS)
        for mode in (0, 1):
            subprocess.run(['cc', '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function',
                            '-fsanitize=address,undefined', f'-DDEVELOPMENT={mode}', '-DDEBUG=0',
                            str(cls.directory / 'harness.c'), '-o', str(cls.directory / f'harness-{mode}')], check=True)

    def execute(self, scenario, mode=1):
        subprocess.run([str(self.directory / f'harness-{mode}'), scenario], check=True,
                       stdout=subprocess.PIPE, stderr=subprocess.PIPE)

    def test_development_gate(self):
        self.execute('gate')

    def test_release_cannot_enable_regression(self):
        self.execute('release', 0)

    def test_existing_cache_locations(self):
        for scenario in ('existing-root', 'existing-preboot', 'existing-mnt1'):
            with self.subTest(scenario=scenario): self.execute(scenario)

    def test_readonly_mount_payload(self):
        self.execute('mount')

    def test_mount_does_not_imply_cache_success(self):
        self.execute('mount-no-cache')

    def test_actual_mount_errno_is_preserved(self):
        self.execute('mount-error')

    def test_copy_failures_never_publish_environment(self):
        for scenario in ('copy-first', 'copy-vector', 'mount-copy'):
            with self.subTest(scenario=scenario): self.execute(scenario)

    def test_root_and_its_container_are_not_remounted(self):
        for scenario in ('skip-root', 'skip-container'):
            with self.subTest(scenario=scenario): self.execute(scenario)

    def test_directory_is_not_accepted_as_a_cache_file(self):
        self.execute('existing-directory')

    def test_config_uses_upstream_crypto_and_trust_runtime(self):
        config = (DEVICE / 'configs/fairlady_regression_defconfig').read_text()
        for value in ('CONFIG_XNU_CRYPTO_BOOTSTRAP="prelinked"', 'CONFIG_XNU_TRUST_CACHE_RUNTIME=y',
                      'CONFIG_XNU_NATIVE_PAN=y', 'CONFIG_XNU_NATIVE_CS_HASH_CACHE=y'):
            self.assertIn(value, config)


class BinaryExceptionTest(unittest.TestCase):
    def fixture(self):
        modules = {}
        data = bytearray(0x50000)
        for identifier, relative, before, after, reason in PRELINK['COMPATIBILITY']:
            if identifier not in modules:
                modules[identifier] = {'fileoff': len(modules) * 0x25000, 'filesize': 0x25000,
                                       'initprot': 5, 'maxprot': 5}
            offset = modules[identifier]['fileoff'] + relative
            data[offset:offset + len(bytes.fromhex(before))] = bytes.fromhex(before)
        return bytes(data), modules

    def test_only_four_module_relative_sites_change(self):
        original, modules = self.fixture()
        patched, report = PRELINK['apply_compatibility'](original, modules)
        reconstructed = bytearray(patched)
        self.assertEqual(len(report), 4)
        for site in report:
            offset = site['file_offset']
            reconstructed[offset:offset + len(bytes.fromhex(site['before']))] = bytes.fromhex(site['before'])
        self.assertEqual(bytes(reconstructed), original)

    def test_unknown_bytes_are_rejected_before_returning_a_candidate(self):
        original, modules = self.fixture()
        with self.assertRaisesRegex(ValueError, 'unknown original'):
            PRELINK['apply_compatibility'](bytes(len(original)), modules)

    def test_writable_or_truncated_module_is_rejected(self):
        original, modules = self.fixture()
        for field, value in (('maxprot', 7), ('filesize', 4)):
            with self.subTest(field=field):
                changed = json.loads(json.dumps(modules))
                changed[next(iter(changed))][field] = value
                with self.assertRaises(ValueError): PRELINK['apply_compatibility'](original, changed)

    def test_unknown_kernelcache_is_rejected(self):
        with self.assertRaisesRegex(ValueError, 'unknown original kernelcache'):
            PRELINK['prelink'](b'unknown', b'unknown', DEVICE)

    def test_unloadable_prelink_report_is_rejected(self):
        complete = {name: True for name in PRELINK['REQUIRED_PRELINK_QUALIFICATIONS']}
        PRELINK['require_loadable_prelink'](complete)
        for name in PRELINK['REQUIRED_PRELINK_QUALIFICATIONS']:
            with self.subTest(name=name):
                report = dict(complete)
                report[name] = False
                with self.assertRaisesRegex(ValueError, name):
                    PRELINK['require_loadable_prelink'](report)

    def test_missing_prelink_qualification_is_rejected(self):
        with self.assertRaisesRegex(ValueError, 'instruction_relocation_complete'):
            PRELINK['require_loadable_prelink']({})

    def test_trust_cache_null_bypass_and_crypto_post_bypasses_are_absent(self):
        sites = PRELINK['COMPATIBILITY']
        self.assertNotIn(0x11e50, [site[1] for site in sites])
        self.assertNotIn('com.apple.kec.corecrypto', [site[0] for site in sites])


if __name__ == '__main__':
    unittest.main()
