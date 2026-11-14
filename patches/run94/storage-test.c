#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef unsigned char uuid_t[16];
typedef void *vfs_context_t;
typedef struct vnode { unsigned references; } *vnode_t;
typedef void *mount_t;
typedef void *thread_t;
typedef void *event_t;
typedef int wait_result_t;
#define NULLVP NULL
#define THREAD_NULL NULL
#define XNU_OWNER_DATA_VOLUME_UUID "D066CE9B-05DF-501F-A66E-BD25A79AFD11"
enum { VNODE_LOOKUP_NOFOLLOW = 1, THREAD_UNINT = 1, NSEC_PER_MSEC = 1000000,
       THREAD_CONTINUE_NULL = 0, KERN_SUCCESS = 0 };
enum { VFSATTR_f_bsize = 1, VFSATTR_f_blocks = 2, VFSATTR_f_bfree = 4,
       VFSATTR_f_bavail = 8, VFSATTR_f_uuid = 16 };
struct vfs_attr {
    uint64_t f_supported, f_active, f_blocks, f_bfree, f_bavail;
    uint32_t f_bsize;
    uuid_t f_uuid;
};
#define VFSATTR_INIT(attributes) memset(attributes, 0, sizeof(*(attributes)))
#define VFSATTR_WANTED(attributes, field) ((attributes)->f_active |= VFSATTR_ ## field)
#define VFSATTR_IS_SUPPORTED(attributes, field) ((attributes)->f_supported & VFSATTR_ ## field)

volatile unsigned native_ui_passes;
volatile int native_owner_data_stage;
static struct vnode directory;
static struct vfs_attr attributes = {.f_supported = 31, .f_bsize = 4096,
    .f_blocks = 8192, .f_bfree = 2048, .f_bavail = 1024};
static int lookup_error, getattr_error, readonly, spawn_error;
static unsigned calls, spawn_calls, thread_references;
static pthread_mutex_t gate = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
static bool held, entered;
static vfs_context_t vfs_context_kernel(void) { return &directory; }
static int vnode_lookup(const char *path, int flags, vnode_t *output, vfs_context_t context)
{
    assert(!strcmp(path, "/private/var") && flags == VNODE_LOOKUP_NOFOLLOW && context == &directory);
    calls++;
    if (lookup_error) return lookup_error;
    directory.references++; *output = &directory; return 0;
}
static mount_t vnode_mount(vnode_t node) { assert(node->references); return node; }
static int vnode_put(vnode_t node) { assert(node->references); node->references--; return 0; }
static int vfs_getattr(mount_t mount, struct vfs_attr *output, vfs_context_t context)
{
    assert(mount == &directory && directory.references && context == &directory && output->f_active == 31);
    assert(!pthread_mutex_lock(&gate));
    if (held) { entered = true; assert(!pthread_cond_broadcast(&changed)); }
    while (held) assert(!pthread_cond_wait(&changed, &gate));
    assert(!pthread_mutex_unlock(&gate));
    if (getattr_error) return getattr_error;
    *output = attributes; return 0;
}
static int vfs_isrdonly(mount_t mount) { assert(mount == &directory); return readonly; }
static int uuid_parse(const char *text, uuid_t output)
{
    assert(!strcmp(text, XNU_OWNER_DATA_VOLUME_UUID));
    memset(output, 0xa5, 16); return 0;
}
static thread_t current_thread(void) { return &thread_references; }
static void thread_set_thread_name(thread_t thread, const char *name)
{ assert(thread == &thread_references && !strcmp(name, "fairlady_var_probe")); }
static void assert_wait_timeout(event_t event, int state, int count, int unit)
{ assert(event && state == THREAD_UNINT && count == 30000 && unit == NSEC_PER_MSEC); }
static void thread_block(int continuation) { assert(continuation == THREAD_CONTINUE_NULL); }
static int kernel_thread_start(void (*worker)(void *, wait_result_t), void *argument, thread_t *output)
{
    assert(worker && !argument); spawn_calls++;
    if (spawn_error) return spawn_error;
    thread_references++; *output = &thread_references; return 0;
}
static void thread_deallocate(thread_t thread)
{ assert(thread == &thread_references && thread_references); thread_references--; }

#include "LsdStorageProbe.h"

static void *capture_worker(void *unused) { (void)unused; lsd_storage_capture(); return NULL; }

int main(void)
{
    memset(attributes.f_uuid, 0xa5, 16);
    lsd_storage_capture();
    assert(!calls && lsd_storage_snapshot.error == EAGAIN && !lsd_storage_snapshot.valid);
    native_owner_data_stage = 4; native_ui_passes = 10;
    lsd_storage_capture();
    assert(!directory.references && lsd_storage_snapshot.valid);
    assert(lsd_storage_snapshot.total_kib == 32768 && lsd_storage_snapshot.free_kib == 8192);
    assert(lsd_storage_snapshot.available_kib == 4096);
    char line[96]; native_lsd_storage_line(line, sizeof(line));
    assert(strstr(line, "f=8192 a=4096/32768K ro=0 age=0"));
    lookup_error = EACCES; lsd_storage_capture();
    assert(lsd_storage_snapshot.error == EACCES && !lsd_storage_snapshot.valid && !directory.references);
    lookup_error = 0; getattr_error = EIO; lsd_storage_capture();
    assert(lsd_storage_snapshot.error == EIO && !directory.references); getattr_error = 0;
    attributes.f_uuid[0] ^= 1; lsd_storage_capture();
    assert(lsd_storage_snapshot.error == EXDEV && !lsd_storage_snapshot.valid);
    native_lsd_storage_line(line, sizeof(line)); assert(strstr(line, "space=NA"));
    attributes.f_uuid[0] ^= 1; attributes.f_supported &= ~VFSATTR_f_bfree;
    lsd_storage_capture(); assert(lsd_storage_snapshot.error == ENOTSUP);
    attributes.f_supported = 31; attributes.f_bfree = 8193;
    lsd_storage_capture(); assert(lsd_storage_snapshot.error == EOVERFLOW);
    attributes.f_bfree = 0; attributes.f_bavail = 0; readonly = 1;
    lsd_storage_capture(); native_lsd_storage_line(line, sizeof(line));
    assert(strstr(line, "f=0 a=0/32768K ro=1")); readonly = 0;
    assert(!pthread_mutex_lock(&gate)); held = true; entered = false;
    assert(!pthread_mutex_unlock(&gate));
    pthread_t worker; assert(!pthread_create(&worker, NULL, capture_worker, NULL));
    assert(!pthread_mutex_lock(&gate));
    while (!entered) assert(!pthread_cond_wait(&changed, &gate));
    assert(!pthread_mutex_unlock(&gate));
    native_ui_passes = 100;
    unsigned before_calls = calls;
    for (unsigned index = 0; index < 1000; index++) {
        native_lsd_storage_line(line, sizeof(line));
        assert(strstr(line, "VAR s=3") && strstr(line, "age=90"));
    }
    assert(calls == before_calls);
    assert(!pthread_mutex_lock(&gate)); held = false;
    assert(!pthread_cond_broadcast(&changed)); assert(!pthread_mutex_unlock(&gate));
    assert(!pthread_join(worker, NULL) && !directory.references);
    lsd_storage_lock = 1; native_lsd_storage_line(line, sizeof(line));
    assert(strstr(line, "snapshot busy")); lsd_storage_lock = 0;
    native_lsd_storage_start(); native_lsd_storage_start();
    assert(spawn_calls == 1 && !thread_references);
    lsd_storage_started = 0; spawn_error = 1; native_lsd_storage_start();
    assert(lsd_storage_phase == 5 && spawn_calls == 2);
    puts("PASS: actual UUID-bound VFS query, honest unsupported/error/zero/readonly state, vnode lifetime, blocked-backend render isolation, age and spawn control");
}
