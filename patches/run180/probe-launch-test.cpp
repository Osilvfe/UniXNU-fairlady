#include <cassert>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#define OPENSSL_SUPPRESS_DEPRECATED 1
#include <openssl/sha.h>
#include "GpuProbeLaunch.h"

#define EAUTH 80
#define NULLVP nullptr
#define VNODE_LOOKUP_NOFOLLOW 1
#define VREG 1
#define FREAD 1
#define O_NOFOLLOW 0x100
#define UIO_READ 0
#define UIO_SYSSPACE 2
#define MNT_RDONLY 1
#define CS_VALID 1
#define CS_SIGNED 0x20000
#define CS_LAUNCH_TYPE_NONE 0
#define ATTR_va_data_size 1
#define ATTR_va_mode 2
#define ATTR_va_uid 4
#define VATTR_INIT(attributes) std::memset(attributes, 0, sizeof(*(attributes)))
#define VATTR_WANTED(attributes, field) ((void)(attributes))
#define VATTR_IS_SUPPORTED(attributes, field) (((attributes)->supported & ATTR_##field) != 0)

struct proc { char p_name[20]; int pid; };
using proc_t = proc *;
struct vfs_context { proc_t process; unsigned uid; };
using vfs_context_t = vfs_context *;
struct vnode_attr { uint64_t va_data_size; unsigned va_mode, va_uid, supported; };
struct vnode { int mount, type; vnode_attr attributes; };
using vnode_t = vnode *;
using mount_t = int;
struct FakeStatfs { char f_fstypename[8]; };
struct _posix_spawnattr { unsigned psa_launch_type; };
struct image_params {
    vfs_context_t ip_vfs_context;
    vnode_t ip_vp;
    unsigned ip_csflags;
    uint64_t ip_arch_offset;
    void *ip_px_sa;
};

volatile int native_owner_data_stage = 4, native_owner_data_status = 0, native_owner_data_readonly = 0;
volatile int native_gpu_probe_alias_stage = 5, native_gpu_probe_alias_status = 0;
static const unsigned char fairladyProbeCdhash[20] = {1, 2, 3};
static const unsigned long long fairladyProbeBytes = 68016;
static unsigned char executableBytes[68016], fairladyProbeFileSha256[32];
static proc caller = {"xpcproxy", 90}, child = {"DumpPanic", 91};
static vfs_context context = {&child, 0};
static vnode data = {1, 2, {}}, executable = {3, VREG, {68016, 0755, 0, 7}}, reportFile = {1, VREG, {36, 0600, 0, 7}};
static unsigned gpuArg = 1, addonArg = 1, opens, closes, vnodePuts, reads;
static int lookupError, openError, readError, closeError, shortRead;
static int execReadError, execShortRead;
static bool correctHash = true, correctPath = true;
static char reportBytes[37] = "FGPU stage=00000001 status=00000000\n";

static vfs_context_t vfs_context_current() { return &context; }
static unsigned vfs_context_ucred(vfs_context_t value) { return value->uid; }
static unsigned kauth_cred_getuid(unsigned value) { return value; }
static proc_t vfs_context_proc(vfs_context_t value) { return value->process; }
static proc_t current_proc() { return &caller; }
static int proc_pid(proc_t value) { return value->pid; }
static void PE_parse_boot_argn(const char *name, unsigned *value, size_t bytes)
{
    assert(bytes == sizeof(*value));
    *value = !std::strcmp(name, "fairlady-gpu") ? gpuArg : addonArg;
}
static int vnode_lookup(const char *path, int flags, vnode_t *output, vfs_context_t)
{
    assert(flags == VNODE_LOOKUP_NOFOLLOW);
    if (!std::strcmp(path, "/private/var")) { *output = &data; return 0; }
    assert(!std::strcmp(path, "/usr/libexec/DumpPanic"));
    if (lookupError) return lookupError;
    *output = &executable; return 0;
}
static int vnode_mount(vnode_t value) { return value->mount; }
static unsigned vfs_flags(mount_t value) { return value == 3 ? MNT_RDONLY : 0; }
static FakeStatfs *vfs_statfs(mount_t value)
{
    static FakeStatfs alias = {"bindfs"}, other = {"apfs"};
    return value == 3 ? &alias : &other;
}
static int vnode_vtype(vnode_t value) { return value->type; }
static void vnode_put(vnode_t) { vnodePuts++; }
static int vnode_getattr(vnode_t value, vnode_attr *attributes, vfs_context_t)
{
    *attributes = value->attributes; return 0;
}
static int vn_getpath(vnode_t, char *path, int *bytes)
{
    const char *value = correctPath ? "/usr/libexec/DumpPanic" : "/private/var/other";
    assert(size_t(*bytes) > std::strlen(value)); std::strcpy(path, value); return 0;
}
static int ubc_cs_getcdhash(vnode_t, uint64_t, uint8_t *hash)
{
    std::memcpy(hash, fairladyProbeCdhash, 20); if (!correctHash) hash[0] ^= 1; return 0;
}
static int vnode_open(const char *path, int mode, int creation, int flags, vnode_t *output, vfs_context_t)
{
    assert(!std::strcmp(path, "/private/var/ngpu/fgpu-report.txt"));
    assert(mode == (FREAD | O_NOFOLLOW) && !creation && !flags);
    opens++; if (openError) return openError;
    *output = &reportFile; return 0;
}
static int vnode_close(vnode_t value, int mode, vfs_context_t)
{
    assert(value == &reportFile && mode == FREAD); closes++; return closeError;
}
static int vn_rdwr(int operation, vnode_t value, char *buffer, int bytes, int offset,
    int segment, int flags, unsigned uid, int *remaining, proc_t process)
{
    assert(operation == UIO_READ);
    assert(segment == UIO_SYSSPACE && !flags && !uid && process == &child);
    if (value == &executable) {
        assert(bytes > 0 && bytes <= 1024 && offset >= 0 && unsigned(offset + bytes) <= sizeof(executableBytes));
        std::memcpy(buffer, executableBytes + offset, bytes);
        *remaining = execShortRead;
        return execReadError;
    }
    assert(value == &reportFile && bytes == 36 && !offset);
    reads++; std::memcpy(buffer, reportBytes, 36); *remaining = shortRead; return readError;
}

#include "ProbeLaunch.inc"

int main()
{
    SHA256(executableBytes, sizeof(executableBytes), fairladyProbeFileSha256);
    _posix_spawnattr attributes = {1};
    image_params image = {&context, &executable, CS_VALID | CS_SIGNED, 0, &attributes};
    assert(!fairlady_gpu_probe_target("/bin/launchctl", &image));
    const char *request = "/usr/libexec/DumpPanic";
    native_owner_data_readonly = 1; assert(!fairlady_gpu_probe_target(request, &image));
    native_owner_data_readonly = 0; gpuArg = 0; assert(!fairlady_gpu_probe_target(request, &image));
    gpuArg = 1; context.uid = 501; assert(!fairlady_gpu_probe_target(request, &image));
    context.uid = 0; lookupError = ENOENT; assert(!fairlady_gpu_probe_target(request, &image));
    lookupError = 0; executable.mount = 2; assert(!fairlady_gpu_probe_target(request, &image));
    executable.mount = 3; executable.attributes.va_uid = 501; assert(!fairlady_gpu_probe_target(request, &image));
    executable.attributes.va_uid = 0; executable.attributes.va_mode = 0777; assert(!fairlady_gpu_probe_target(request, &image));
    executable.attributes.va_mode = 0755; executable.attributes.supported = 3; assert(!fairlady_gpu_probe_target(request, &image));
    executable.attributes.supported = 7;
    native_gpu_probe_alias_stage = 4; assert(!fairlady_gpu_probe_target(request, &image));
    native_gpu_probe_alias_stage = 5;
    execReadError = EIO; assert(!fairlady_gpu_probe_target(request, &image));
    execReadError = 0; execShortRead = 1; assert(!fairlady_gpu_probe_target(request, &image));
    execShortRead = 0; executableBytes[1023] ^= 1; assert(!fairlady_gpu_probe_target(request, &image));
    executableBytes[1023] ^= 1;
    assert(fairlady_gpu_probe_target(request, &image) == probePath);
    assert(!fairlady_gpu_probe_target(request, &image) && launchPid == child.pid);
    correctHash = false;
    assert(fairlady_gpu_probe_launch_policy(&image) == EAUTH && attributes.psa_launch_type == 1);
    correctHash = true; correctPath = false;
    assert(fairlady_gpu_probe_launch_policy(&image) == EAUTH && attributes.psa_launch_type == 1);
    correctPath = true; image.ip_csflags = CS_SIGNED;
    assert(fairlady_gpu_probe_launch_policy(&image) == EAUTH && attributes.psa_launch_type == 1);
    image.ip_csflags |= CS_VALID;
    launchRecord = 0;
    assert(!fairlady_gpu_probe_launch_policy(&image) && !attributes.psa_launch_type);
    fairlady_gpu_probe_exec_status(&image, 12, EPERM);
    fairlady_gpu_probe_exec_status(&image, 1, EPERM);
    fairlady_gpu_probe_exec_status(&image, 4, 0);
    assert(launchRecord == (((uint64_t)12 << 32) | EPERM));
    launchRecord = 0;
    child.pid++;
    attributes.psa_launch_type = 1;
    assert(!fairlady_gpu_probe_launch_policy(&image) && attributes.psa_launch_type == 1);
    child.pid--;
    fairlady_gpu_probe_exec_status(&image, 4, 0);
    uint32_t stage, status, error, execStage, execStatus;
    openError = ENOENT; fairlady_gpu_probe_report_poll();
    assert(reportError == ENOENT && opens == 1 && !closes);
    openError = 0; reportFile.type = 2; fairlady_gpu_probe_report_poll();
    assert(reportError == EINVAL && closes == 1 && !reads);
    reportFile.type = VREG; reportFile.mount = 2; fairlady_gpu_probe_report_poll();
    assert(reportError == EINVAL && closes == 2 && !reads);
    reportFile.mount = 1; reportFile.attributes.va_mode = 0644; fairlady_gpu_probe_report_poll();
    assert(reportError == EPERM && closes == 3 && !reads);
    reportFile.attributes.va_mode = 0600; shortRead = 1; fairlady_gpu_probe_report_poll();
    assert(reportError == EIO && closes == 4 && reads == 1 && !userRecord);
    shortRead = 0; closeError = EIO; fairlady_gpu_probe_report_poll();
    assert(reportError == EIO && !userRecord);
    closeError = 0;
    for (unsigned index = 0; index < 36; index++) {
        const char saved = reportBytes[index];
        reportBytes[index] = '!'; fairlady_gpu_probe_report_poll();
        assert(reportError == EINVAL && !userRecord);
        reportBytes[index] = saved;
    }
    std::strcpy(reportBytes, "FGPU stage=0000000c status=00000000\n");
    fairlady_gpu_probe_report_poll(); assert(reportError == EINVAL);
    std::strcpy(reportBytes, "FGPU stage=00000003 status=e00002c2\n");
    fairlady_gpu_probe_report_poll();
    fairlady_gpu_probe_report_get(&stage, &status, &error, &execStage, &execStatus);
    assert(stage == 3 && status == 0xe00002c2 && !error && execStage == 4 && !execStatus);
    std::strcpy(reportBytes, "FGPU stage=0000000b status=00000000\n");
    fairlady_gpu_probe_report_poll();
    const unsigned before = opens;
    fairlady_gpu_probe_report_poll();
    assert(opens == before && userRecord == ((uint64_t)11 << 32) && closes + 1 == opens);
    assert(vnodePuts > 10);
    std::puts("probe launch: readonly cached-path alias, exact SHA256 bytes, CDHash/class policy, first error and RAM parser passed");
}
