#include <sys/param.h>
#include <sys/systm.h>
#include <sys/vnode.h>
#include <sys/mount.h>
#include <sys/fcntl.h>
#include <sys/uio.h>
#include <sys/errno.h>
#include <sys/ubc.h>
#include <sys/ubc_internal.h>
#include <sys/kauth.h>
#include <sys/proc_internal.h>
#include <sys/imgact.h>
#include <sys/spawn_internal.h>
#include <sys/codesign.h>
#include <sys/reason.h>
#include <kern/task.h>
#include <sys/file_internal.h>
#include <sys/mman.h>
#include <mach/vm_prot.h>
#include <kern/cs_blobs.h>
#include <pexpert/pexpert.h>
#include <libkern/crypto/sha2.h>
#include "GpuProbeLaunch.h"
#include "ProbeIdentity.generated.h"
#include "TurnipIdentity.generated.h"
#include "GpuLibraryMmap.h"

extern volatile int native_owner_data_stage, native_owner_data_status, native_owner_data_readonly;
static const char probePath[] = "/usr/libexec/DumpPanic";
static mount_t probeMount;
static uint32_t launchAttempted;
static int32_t launchPid = -1;
static uint64_t launchRecord, userRecord, launchUniqueid, grantRecord;
static uint32_t reportError = EAGAIN;
static uint32_t metalErrorReady, probeLife, stderrTailReady, probeExitStatus, probeExitNamespace;
static uint32_t probeFootprintMaxMB, probeLimitMB;
static uint64_t probeExitCode;
static char metalErrorMessage[96], stderrTailText[68];
static proc_t launchProc;
int fairlady_gpu_probe_error_line(char *, size_t);
extern volatile int native_gpu_addon_files, native_gpu_addon_written, native_gpu_addon_same,
    native_gpu_addon_failed, native_gpu_addon_error;

static int dataReady(void)
{
    return native_owner_data_stage == 4 && !native_owner_data_status && !native_owner_data_readonly;
}

static int sameDataFile(vnode_t file, uint64_t bytes, unsigned mode, vfs_context_t context)
{
    vnode_t data = NULLVP;
    int error = vnode_lookup("/private/var", VNODE_LOOKUP_NOFOLLOW, &data, context);
    if (error) return error;
    const int same = vnode_mount(file) == vnode_mount(data);
    vnode_put(data);
    if (!same || vnode_vtype(file) != VREG) return EINVAL;
    struct vnode_attr attributes;
    VATTR_INIT(&attributes);
    VATTR_WANTED(&attributes, va_data_size);
    VATTR_WANTED(&attributes, va_mode);
    VATTR_WANTED(&attributes, va_uid);
    error = vnode_getattr(file, &attributes, context);
    if (error) return error;
    if (!VATTR_IS_SUPPORTED(&attributes, va_data_size) || !VATTR_IS_SUPPORTED(&attributes, va_mode) ||
        !VATTR_IS_SUPPORTED(&attributes, va_uid) || attributes.va_data_size != bytes ||
        (attributes.va_mode & 07777) != mode || attributes.va_uid) return EPERM;
    return 0;
}

static int sameExecFile(vnode_t file, vfs_context_t context)
{
    if (native_gpu_probe_alias_stage != 5 || native_gpu_probe_alias_status || vnode_vtype(file) != VREG) return EINVAL;
    mount_t mount = vnode_mount(file);
    if (!(vfs_flags(mount) & MNT_RDONLY) || strcmp(vfs_statfs(mount)->f_fstypename, "bindfs")) return EPERM;
    struct vnode_attr attributes;
    VATTR_INIT(&attributes);
    VATTR_WANTED(&attributes, va_data_size);
    VATTR_WANTED(&attributes, va_mode);
    VATTR_WANTED(&attributes, va_uid);
    int error = vnode_getattr(file, &attributes, context);
    if (error) return error;
    if (!VATTR_IS_SUPPORTED(&attributes, va_data_size) || !VATTR_IS_SUPPORTED(&attributes, va_mode) ||
        !VATTR_IS_SUPPORTED(&attributes, va_uid) || attributes.va_data_size != fairladyProbeBytes ||
        (attributes.va_mode & 07777) != 0755 || attributes.va_uid) return EPERM;
    return 0;
}

static int exactExecBytes(vnode_t file, vfs_context_t context)
{
    SHA256_CTX hash;
    SHA256_Init(&hash);
    uint8_t buffer[1024], digest[32];
    for (uint64_t offset = 0; offset < fairladyProbeBytes;) {
        const int bytes = (int)(fairladyProbeBytes - offset < sizeof(buffer) ? fairladyProbeBytes - offset : sizeof(buffer));
        int remaining = 0;
        int error = vn_rdwr(UIO_READ, file, (char *)buffer, bytes, (off_t)offset, UIO_SYSSPACE, 0,
            vfs_context_ucred(context), &remaining, vfs_context_proc(context));
        if (error || remaining) return error ? error : EIO;
        SHA256_Update(&hash, buffer, bytes);
        offset += bytes;
    }
    SHA256_Final(digest, &hash);
    return memcmp(digest, fairladyProbeFileSha256, sizeof(digest)) ? EAUTH : 0;
}

const char *fairlady_gpu_probe_target(const char *requested, struct image_params *image)
{
    if (!requested || !image || !dataReady() || strcmp(requested, "/usr/libexec/DumpPanic") ||
        __atomic_load_n(&launchAttempted, __ATOMIC_ACQUIRE)) return NULL;
    unsigned gpu = 0, addon = 0;
    PE_parse_boot_argn("fairlady-gpu", &gpu, sizeof(gpu));
    PE_parse_boot_argn("sheng-gpu-addon", &addon, sizeof(addon));
    if (gpu != 1 || addon != 1) return NULL;
    vfs_context_t context = image->ip_vfs_context;
    if (kauth_cred_getuid(vfs_context_ucred(context))) return NULL;
    proc_t caller = current_proc();
    if (strcmp(caller->p_name, "launchd") && strcmp(caller->p_name, "xpcproxy")) return NULL;
    vnode_t file = NULLVP;
    if (vnode_lookup(probePath, VNODE_LOOKUP_NOFOLLOW, &file, context)) return NULL;
    int error = sameExecFile(file, context);
    if (!error) error = exactExecBytes(file, context);
    mount_t mount = vnode_mount(file);
    vnode_put(file);
    if (error) return NULL;
    uint32_t expected = 0;
    if (!__atomic_compare_exchange_n(&launchAttempted, &expected, 1U, 0,
        __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) return NULL;
    __atomic_store_n(&probeMount, mount, __ATOMIC_RELEASE);
    __atomic_store_n(&launchUniqueid, proc_uniqueid(vfs_context_proc(context)), __ATOMIC_RELEASE);
    __atomic_store_n(&launchPid, proc_pid(vfs_context_proc(context)), __ATOMIC_RELEASE);
    __atomic_store_n(&launchRecord, (uint64_t)1 << 32, __ATOMIC_RELEASE);
    return probePath;
}

static int ownsImage(struct image_params *image)
{
    return image && __atomic_load_n(&launchAttempted, __ATOMIC_ACQUIRE) &&
        proc_pid(vfs_context_proc(image->ip_vfs_context)) == __atomic_load_n(&launchPid, __ATOMIC_ACQUIRE);
}

void fairlady_gpu_probe_exec_status(struct image_params *image, unsigned stage, int error)
{
    if (!ownsImage(image)) return;
    uint64_t previous = __atomic_load_n(&launchRecord, __ATOMIC_ACQUIRE);
    while (!(uint32_t)previous) {
        const uint64_t next = ((uint64_t)stage << 32) | (uint32_t)error;
        if (__atomic_compare_exchange_n(&launchRecord, &previous, next, 0,
            __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) break;
    }
}

int fairlady_gpu_probe_launch_policy(struct image_params *image)
{
    if (!ownsImage(image)) return 0;
    uint8_t hash[20];
    char path[128];
    int pathBytes = sizeof(path);
    int error = EAUTH;
    if (dataReady() && (image->ip_csflags & (CS_VALID | CS_SIGNED)) == (CS_VALID | CS_SIGNED) &&
        vnode_mount(image->ip_vp) == __atomic_load_n(&probeMount, __ATOMIC_ACQUIRE) &&
        !sameExecFile(image->ip_vp, vfs_context_current()) &&
        !vn_getpath(image->ip_vp, path, &pathBytes) && !strcmp(path, probePath) &&
        !ubc_cs_getcdhash(image->ip_vp, image->ip_arch_offset, hash) &&
        !memcmp(hash, fairladyProbeCdhash, sizeof(hash))) {
        struct _posix_spawnattr *attributes = (struct _posix_spawnattr *)image->ip_px_sa;
        if (attributes) attributes->psa_launch_type = CS_LAUNCH_TYPE_NONE;
        error = 0;
    }
    fairlady_gpu_probe_exec_status(image, 2, error);
    return error;
}

int fairlady_gpu_probe_authorized(void)
{
    proc_t process = current_proc();
    unsigned stage = 1;
    int error = EPERM;
    vnode_t file = NULLVP;
    if (!dataReady() || kauth_cred_getuid(kauth_cred_get()) ||
        __atomic_load_n(&launchRecord, __ATOMIC_ACQUIRE) != ((uint64_t)4 << 32)) goto done;
    stage = 2;
    if (proc_pid(process) != __atomic_load_n(&launchPid, __ATOMIC_ACQUIRE) ||
        proc_uniqueid(process) != __atomic_load_n(&launchUniqueid, __ATOMIC_ACQUIRE)) goto done;
    stage = 3;
    if ((proc_getcsflags(process) & (CS_VALID | CS_SIGNED)) != (CS_VALID | CS_SIGNED)) goto done;
    stage = 4;
    file = proc_getexecutablevnode(process);
    if (!file) goto done;
    stage = 5;
    if (vnode_mount(file) != __atomic_load_n(&probeMount, __ATOMIC_ACQUIRE) ||
        sameExecFile(file, vfs_context_current())) goto done;
    stage = 6;
    {
        uint8_t hash[20];
        char path[128];
        int pathBytes = sizeof(path);
        if (vn_getpath(file, path, &pathBytes) || strcmp(path, probePath) ||
            ubc_cs_getcdhash(file, process->p_textoff, hash) ||
            memcmp(hash, fairladyProbeCdhash, sizeof(hash))) goto done;
    }
    stage = 7;
    error = 0;
done:
    if (file) vnode_put(file);
    __atomic_store_n(&grantRecord, ((uint64_t)stage << 32) | (uint32_t)error, __ATOMIC_RELEASE);
    return !error;
}

int fairlady_gpu_library_mmap_grant(struct ucred *cred, struct fileglob *fileglob, int prot, int flags, uint64_t offset)
{
    if (!cred || !fileglob || kauth_cred_getuid(cred) ||
        proc_pid(current_proc()) != __atomic_load_n(&launchPid, __ATOMIC_ACQUIRE) ||
        FILEGLOB_DTYPE(fileglob) != DTYPE_VNODE || !(fileglob->fg_flag & FREAD) ||
        (fileglob->fg_flag & FWRITE) || !(flags & MAP_PRIVATE) ||
        (flags & ~(MAP_PRIVATE | MAP_FIXED | MAP_UNIX03)) ||
        (prot != VM_PROT_READ && prot != (VM_PROT_READ | VM_PROT_EXECUTE) &&
         prot != (VM_PROT_READ | VM_PROT_WRITE)) ||
        offset >= fairladyTurnipBytes || (offset & 4095) || !fairlady_gpu_probe_authorized()) return 0;
    vnode_t file = (vnode_t)fg_get_data(fileglob);
    if (!file || vnode_getwithref(file)) return 0;
    vfs_context_t context = vfs_context_current();
    const char *libraryPath = "/private/var/ngpu/libvulkan_freedreno.dylib";
    vnode_t expected = NULLVP;
    int grant = 0;
    if (!sameDataFile(file, fairladyTurnipBytes, 0755, context) &&
        !vnode_lookup(libraryPath, VNODE_LOOKUP_NOFOLLOW, &expected, context) && expected == file) {
        uint8_t hash[20];
        char path[128];
        int pathBytes = sizeof(path);
        struct cs_blob *signature = ubc_cs_blob_get(file, CPU_TYPE_ARM64, CPU_SUBTYPE_ARM64_ALL, 0);
        if (signature && (signature->csb_flags & CS_VALID) && !signature->csb_base_offset &&
            signature->csb_hash_pageshift == 12 &&
            !vn_getpath(file, path, &pathBytes) && !strcmp(path, libraryPath) &&
            !ubc_cs_getcdhash(file, 0, hash) && !memcmp(hash, fairladyTurnipCdhash, sizeof(hash))) grant = prot;
    }
    if (expected) vnode_put(expected);
    vnode_put(file);
    return grant;
}

void fairlady_gpu_probe_grant_get(uint32_t *stage, uint32_t *error)
{
    const uint64_t record = __atomic_load_n(&grantRecord, __ATOMIC_ACQUIRE);
    *stage = (uint32_t)(record >> 32);
    *error = (uint32_t)record;
}

static int parseReport(const char *message, uint64_t *record)
{
    if (memcmp(message, "FGPU stage=", 11) || memcmp(message + 19, " status=", 8) || message[35] != '\n') return EINVAL;
    uint32_t fields[2] = {0, 0};
    for (unsigned field = 0; field < 2; field++) {
        for (unsigned index = 0; index < 8; index++) {
            const unsigned value = (unsigned char)message[(field ? 27 : 11) + index];
            unsigned digit;
            if (value >= '0' && value <= '9') digit = value - '0';
            else if (value >= 'a' && value <= 'f') digit = value - 'a' + 10;
            else return EINVAL;
            fields[field] = fields[field] << 4 | digit;
        }
    }
    if (!fields[0] || (fields[0] > 95 && fields[0] < 0x6500) || fields[0] > 0x65ff) return EINVAL;
    *record = (uint64_t)fields[0] << 32 | fields[1];
    return 0;
}

static void metalErrorPoll(void)
{
    const uint64_t record = __atomic_load_n(&userRecord, __ATOMIC_ACQUIRE);
    if ((record >> 32) < 0x6500 || !dataReady()) return;
    vfs_context_t context = vfs_context_current();
    vnode_t file = NULLVP;
    int error = vnode_open("/private/var/ngpu/metal-error.txt", FREAD | O_NOFOLLOW, 0, 0, &file, context);
    if (error) return;
    error = sameDataFile(file, sizeof(metalErrorMessage), 0600, context);
    char message[96];
    int remaining = 0;
    if (!error) error = vn_rdwr(UIO_READ, file, message, sizeof(message), 0, UIO_SYSSPACE, 0,
        vfs_context_ucred(context), &remaining, vfs_context_proc(context));
    if (!error && (remaining || message[95])) error = EINVAL;
    if (!error) for (unsigned index = 0; index < 95 && message[index]; index++)
        if ((unsigned char)message[index] < 32 || (unsigned char)message[index] >= 127) { error = EINVAL; break; }
    const int closed = vnode_close(file, FREAD, context);
    if (error || closed) return;
    /* Re-read on every poll: the probe replaces a startup diagnostic with the
     * real error, and the HUD must follow the file rather than a stale copy. */
    memcpy(metalErrorMessage, message, sizeof(message));
    __atomic_store_n(&metalErrorReady, 1U, __ATOMIC_RELEASE);
}

/* Last printable line of a raw log tail: trailing newlines are skipped, the
 * line ends at the next newline before it, and any control byte cuts it short
 * so the HUD can never receive escapes or binary. */
static int tailLine(const char *raw, int bytes, char *out, size_t capacity)
{
    if (!out || capacity < 2) return EINVAL;
    out[0] = 0;
    if (!raw || bytes <= 0) return ENODATA;
    int end = bytes;
    while (end && (raw[end - 1] == '\n' || raw[end - 1] == '\r')) end--;
    if (!end) return ENODATA;
    int begin = end;
    while (begin && raw[begin - 1] != '\n') begin--;
    size_t written = 0;
    for (int index = begin; index < end && written + 1 < capacity; index++) {
        const unsigned char value = (unsigned char)raw[index];
        if (value < 32 || value >= 127) break;
        out[written++] = (char)value;
    }
    out[written] = 0;
    return written ? 0 : ENODATA;
}

/* The launchd job's stderr file: the only surviving text if the probe died
 * without reaching its own error report. Bounded to a small tail of a small
 * regular file under /private/var, owned by root. */
static int readStderrTail(char *out, size_t capacity)
{
    if (!out || capacity < 2) return EINVAL;
    vfs_context_t context = vfs_context_current();
    vnode_t file = NULLVP;
    int error = vnode_open("/private/var/ngpu/fgpu-stderr.log", FREAD | O_NOFOLLOW, 0, 0, &file, context);
    if (error) return error;
    vnode_t data = NULLVP;
    error = vnode_lookup("/private/var", VNODE_LOOKUP_NOFOLLOW, &data, context);
    const int same = !error && vnode_mount(file) == vnode_mount(data);
    if (data) vnode_put(data);
    if (!same || vnode_vtype(file) != VREG) { vnode_close(file, 0, context); return EINVAL; }
    struct vnode_attr attributes;
    VATTR_INIT(&attributes);
    VATTR_WANTED(&attributes, va_data_size);
    VATTR_WANTED(&attributes, va_mode);
    VATTR_WANTED(&attributes, va_uid);
    error = vnode_getattr(file, &attributes, context);
    if (error) { vnode_close(file, 0, context); return error; }
    const uint64_t size = attributes.va_data_size;
    if (!VATTR_IS_SUPPORTED(&attributes, va_data_size) || !VATTR_IS_SUPPORTED(&attributes, va_mode) ||
        !VATTR_IS_SUPPORTED(&attributes, va_uid) || attributes.va_uid ||
        ((attributes.va_mode & 07777) != 0600 && (attributes.va_mode & 07777) != 0644) ||
        size > (1U << 20)) { vnode_close(file, 0, context); return EPERM; }
    if (!size) { vnode_close(file, 0, context); return ENODATA; }
    char raw[2048];
    const uint64_t start = size > sizeof(raw) ? size - sizeof(raw) : 0;
    const int bytes = (int)(size - start);
    int remaining = 0;
    error = vn_rdwr(UIO_READ, file, raw, bytes, (off_t)start, UIO_SYSSPACE, 0,
        vfs_context_ucred(context), &remaining, vfs_context_proc(context));
    const int closed = vnode_close(file, 0, context);
    if (error || closed || remaining) return error ? error : EIO;
    return tailLine(raw, bytes, out, capacity);
}

static void probeLifePoll(void)
{
    if (__atomic_load_n(&launchRecord, __ATOMIC_ACQUIRE) != ((uint64_t)4 << 32)) return;
    proc_t process = __atomic_load_n(&launchProc, __ATOMIC_ACQUIRE);
    if (!process) {
        /* Hold one reference the first time the probe is seen, so its proc and
         * recorded wait status outlive the exit. Until then the liveness stays
         * unknown and no "exited" claim is made. */
        process = proc_find(__atomic_load_n(&launchPid, __ATOMIC_ACQUIRE));
        if (!process || proc_uniqueid(process) != __atomic_load_n(&launchUniqueid, __ATOMIC_ACQUIRE)) {
            if (process) proc_rele(process);
            return;
        }
        proc_t expected = NULL;
        if (__atomic_compare_exchange_n(&launchProc, &expected, process, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED))
            process = __atomic_load_n(&launchProc, __ATOMIC_ACQUIRE);
        else {
            proc_rele(process);
            process = expected;
        }
    }
    /* The reference taken while the probe ran keeps its proc past exit, so the
     * recorded status here is the kernel's own, not a lookup that can race. */
    const int exited = proc_is_zombie(process);
    if (!exited) {
        task_t task = proc_task(process);
        int limit = 0;
        if (task && task_get_phys_footprint_limit(task, &limit) == KERN_SUCCESS && limit > 0)
            __atomic_store_n(&probeLimitMB, (uint32_t)limit, __ATOMIC_RELEASE);
        if (task) {
            const uint32_t mb = (uint32_t)(get_task_phys_footprint(task) >> 20);
            if (mb > __atomic_load_n(&probeFootprintMaxMB, __ATOMIC_ACQUIRE))
                __atomic_store_n(&probeFootprintMaxMB, mb, __ATOMIC_RELEASE);
        }
    }
    if (exited) {
        os_reason_t reason = process->p_exit_reason;
        __atomic_store_n(&probeExitNamespace, reason ? reason->osr_namespace : 0U, __ATOMIC_RELEASE);
        __atomic_store_n(&probeExitCode, reason ? reason->osr_code : 0U, __ATOMIC_RELEASE);
    }
    __atomic_store_n(&probeExitStatus, exited ? (uint32_t)process->p_xstat : 0xffffffffU, __ATOMIC_RELEASE);
    __atomic_store_n(&probeLife, exited ? 2U : 1U, __ATOMIC_RELEASE);
}

int fairlady_gpu_probe_error_line(char *buffer, size_t capacity)
{
    if (!buffer || !capacity) return 0;
    if (!__atomic_load_n(&metalErrorReady, __ATOMIC_ACQUIRE)) {
        const unsigned stage = (unsigned)(__atomic_load_n(&userRecord, __ATOMIC_ACQUIRE) >> 32);
        if (__atomic_load_n(&probeLife, __ATOMIC_ACQUIRE) != 2 || stage < 0x6500 || stage == 0x650f) return 0;
        if (!__atomic_load_n(&stderrTailReady, __ATOMIC_ACQUIRE)) {
            stderrTailText[0] = 0;
            readStderrTail(stderrTailText, sizeof(stderrTailText));
            __atomic_store_n(&stderrTailReady, 1U, __ATOMIC_RELEASE);
        }
        const uint32_t status = __atomic_load_n(&probeExitStatus, __ATOMIC_ACQUIRE);
        const unsigned reasonNamespace = __atomic_load_n(&probeExitNamespace, __ATOMIC_ACQUIRE);
        const uint64_t reasonCode = __atomic_load_n(&probeExitCode, __ATOMIC_ACQUIRE);
        const unsigned footprint = __atomic_load_n(&probeFootprintMaxMB, __ATOMIC_ACQUIRE);
        const unsigned limit = __atomic_load_n(&probeLimitMB, __ATOMIC_ACQUIRE);
        if (stderrTailText[0])
            snprintf(buffer, capacity < 81 ? capacity : 81, "GPUE X=%x R=%u/%llx FP=%u/%uM S:%.28s", status,
                reasonNamespace, (unsigned long long)reasonCode, footprint, limit, stderrTailText);
        else
            snprintf(buffer, capacity < 81 ? capacity : 81, "GPUE X=%x R=%u/%llx FP=%u/%uM M=%x", status,
                reasonNamespace, (unsigned long long)reasonCode, footprint, limit, stage);
        return 1;
    }
    if (!strncmp(metalErrorMessage, "LIB ", 4))
        snprintf(buffer, capacity < 81 ? capacity : 81, "GPUE A=%d/%d/%d/%d/%d %.46s", native_gpu_addon_files,
            native_gpu_addon_written, native_gpu_addon_same, native_gpu_addon_failed, native_gpu_addon_error, metalErrorMessage);
    else snprintf(buffer, capacity < 81 ? capacity : 81, "GPUE %.74s", metalErrorMessage);
    return 1;
}

void fairlady_gpu_probe_report_poll(void)
{
    int error = EAGAIN;
    if (dataReady()) {
        vfs_context_t context = vfs_context_current();
        vnode_t file = NULLVP;
        error = vnode_open("/private/var/ngpu/fgpu-report.txt", FREAD | O_NOFOLLOW, 0, 0, &file, context);
        if (!error) {
            error = sameDataFile(file, 36, 0600, context);
            char message[36];
            int remaining = 0;
            uint64_t record = 0;
            if (!error) error = vn_rdwr(UIO_READ, file, message, sizeof(message), 0, UIO_SYSSPACE, 0,
                vfs_context_ucred(context), &remaining, vfs_context_proc(context));
            if (!error) error = remaining ? EIO : parseReport(message, &record);
            const int closeError = vnode_close(file, FREAD, context);
            if (!error) error = closeError;
            if (!error) __atomic_store_n(&userRecord, record, __ATOMIC_RELEASE);
        }
    }
    __atomic_store_n(&reportError, error, __ATOMIC_RELEASE);
    metalErrorPoll();
    probeLifePoll();
}

void fairlady_gpu_probe_report_get(uint32_t *stage, uint32_t *status, uint32_t *readError,
    uint32_t *execStage, uint32_t *execStatus)
{
    const uint64_t user = __atomic_load_n(&userRecord, __ATOMIC_ACQUIRE);
    const uint64_t launch = __atomic_load_n(&launchRecord, __ATOMIC_ACQUIRE);
    *stage = (uint32_t)(user >> 32);
    *status = (uint32_t)user;
    *readError = __atomic_load_n(&reportError, __ATOMIC_ACQUIRE);
    *execStage = (uint32_t)(launch >> 32);
    *execStatus = (uint32_t)launch;
}
