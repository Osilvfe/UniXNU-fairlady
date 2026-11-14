#include <cassert>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <sys/mman.h>
#include "GpuLibraryMmap.h"
#define VM_PROT_READ 1
#define VM_PROT_WRITE 2
#define VM_PROT_EXECUTE 4
#define MAP_UNIX03 0x40000
#define FREAD 1
#define FWRITE 2
#define DTYPE_VNODE 1
#define VNODE_LOOKUP_NOFOLLOW 1
#define NULLVP nullptr
#define CS_VALID 1
#define CPU_TYPE_ARM64 0x100000c
#define CPU_SUBTYPE_ARM64_ALL 0
struct ucred { unsigned uid; };
struct vnode { unsigned unused; };
struct fileglob { unsigned fg_flag; int type; vnode *data; };
struct cs_blob { unsigned csb_flags; uint64_t csb_base_offset; unsigned csb_hash_pageshift; };
using vnode_t = vnode *;
using vfs_context_t = void *;
static int launchPid = 42, currentPid = 42, authorized = 1, fileError, lookupError, refError, pathError, hashError;
static vnode library, other;
static vnode *lookedUp = &library;
static cs_blob signature{CS_VALID, 0, 12};
static bool signatureMissing, changedHash, changedPath;
static unsigned references, authorizations, callbacks;
static constexpr uint64_t fairladyTurnipBytes = 0x8000;
static const uint8_t fairladyTurnipCdhash[20] = {9};
static unsigned kauth_cred_getuid(ucred *cred) { return cred->uid; }
static void *current_proc() { return nullptr; }
static int proc_pid(void *) { return currentPid; }
static int FILEGLOB_DTYPE(fileglob *file) { return file->type; }
static int fairlady_gpu_probe_authorized() { ++authorizations; return authorized; }
static vnode *fg_get_data(fileglob *file) { return file->data; }
static int vnode_getwithref(vnode *) { if (!refError) ++references; return refError; }
static void vnode_put(vnode *) { assert(references); --references; }
static vfs_context_t vfs_context_current() { return nullptr; }
static int sameDataFile(vnode *, uint64_t bytes, unsigned mode, vfs_context_t)
{ assert(bytes == fairladyTurnipBytes && mode == 0755); return fileError; }
static int vnode_lookup(const char *path, int flags, vnode **result, vfs_context_t)
{
    assert(!strcmp(path, "/private/var/ngpu/libvulkan_freedreno.dylib") && flags == VNODE_LOOKUP_NOFOLLOW);
    if (!lookupError) { *result = lookedUp; ++references; }
    return lookupError;
}
static cs_blob *ubc_cs_blob_get(vnode *, int cpu, int subtype, int offset)
{ assert(cpu == CPU_TYPE_ARM64 && subtype == CPU_SUBTYPE_ARM64_ALL && !offset); return signatureMissing ? nullptr : &signature; }
static int vn_getpath(vnode *, char *path, int *bytes)
{
    const char *actual = changedPath ? "/private/var/ngpu/other.dylib" : "/private/var/ngpu/libvulkan_freedreno.dylib";
    assert(*bytes > static_cast<int>(strlen(actual)));
    strcpy(path, actual); return pathError;
}
static int ubc_cs_getcdhash(vnode *, int offset, uint8_t *hash)
{ assert(!offset); memcpy(hash, fairladyTurnipCdhash, 20); if (changedHash) ++hash[0]; return hashError; }
@IDENTITY@
struct policy_ops { int (*mpo_file_check_mmap)(ucred *, fileglob *, void *, int, int, uint64_t, int *); };
struct mac_policy_conf { const char *mpc_name; policy_ops *mpc_ops; };
static int sandboxError = EPERM, otherError, sandboxMaximum = 1, otherMaximum = 7;
static int sandboxCheck(ucred *, fileglob *, void *label, int, int, uint64_t, int *maximum)
{ assert(!label); ++callbacks; *maximum &= sandboxMaximum; return sandboxError; }
static int otherCheck(ucred *, fileglob *, void *label, int, int, uint64_t, int *maximum)
{ assert(!label); ++callbacks; *maximum &= otherMaximum; return otherError; }
static policy_ops sandboxOps{sandboxCheck}, otherOps{otherCheck}, nullOps{nullptr};
static mac_policy_conf sandboxPolicy{"Sandbox", &sandboxOps}, amfiPolicy{"AMFI", &otherOps}, emptyPolicy{"Empty", &nullOps};
static mac_policy_conf *policies[] = {&amfiPolicy, &sandboxPolicy, &emptyPolicy};
#define MAC_POLICY_ITERATE(...) do { for (mac_policy_conf *mpc : policies) { __VA_ARGS__ } } while (0)
#define DTRACE_MACF3(...) do {} while (0)
#define DTRACE_MACF2(...) do {} while (0)
static int mac_error_select(int next, int previous) { return previous ? previous : next; }
static void panic(const char *) { assert(false); }
@DISPATCH@
int main()
{
    ucred root{0}, user{501};
    fileglob file{FREAD, DTYPE_VNODE, &library};
    auto grant = [&](int prot = 5, int flags = MAP_PRIVATE, uint64_t offset = 0) {
        const int result = fairlady_gpu_library_mmap_grant(&root, &file, prot, flags, offset);
        assert(!references);
        return result;
    };
    assert(grant() == 5 && grant(1) == 1 && grant(3) == 3);
    assert(grant(5, MAP_PRIVATE | MAP_FIXED | MAP_UNIX03, 4096) == 5);
    for (int prot : {0, 2, 4, 6, 7, 8, -1}) assert(!grant(prot));
    for (int flags : {0, MAP_SHARED, MAP_PRIVATE | MAP_SHARED, MAP_PRIVATE | MAP_ANON,
        MAP_PRIVATE | 0x0800, MAP_PRIVATE | 0x2000, MAP_PRIVATE | 0x4000, -1}) assert(!grant(5, flags));
    for (uint64_t offset : {uint64_t(1), fairladyTurnipBytes, UINT64_MAX}) assert(!grant(5, MAP_PRIVATE, offset));
    assert(!fairlady_gpu_library_mmap_grant(nullptr, &file, 5, MAP_PRIVATE, 0));
    assert(!fairlady_gpu_library_mmap_grant(&user, &file, 5, MAP_PRIVATE, 0));
    assert(!fairlady_gpu_library_mmap_grant(&root, nullptr, 5, MAP_PRIVATE, 0));
    currentPid = 99; const unsigned calls = authorizations; assert(!grant() && calls == authorizations); currentPid = 42;
    authorized = 0; assert(!grant()); authorized = 1;
    file.type = 2; assert(!grant()); file.type = DTYPE_VNODE;
    file.fg_flag = FREAD | FWRITE; assert(!grant()); file.fg_flag = 0; assert(!grant()); file.fg_flag = FREAD;
    file.data = nullptr; assert(!grant()); file.data = &library;
    refError = EIO; assert(!grant()); refError = 0;
    for (int error : {EPERM, EIO, EINVAL}) { fileError = error; assert(!grant()); } fileError = 0;
    lookupError = ENOENT; assert(!grant()); lookupError = 0;
    lookedUp = &other; assert(!grant()); lookedUp = &library;
    changedPath = true; assert(!grant()); changedPath = false;
    pathError = EIO; assert(!grant()); pathError = 0;
    signatureMissing = true; assert(!grant()); signatureMissing = false;
    signature.csb_flags = 0; assert(!grant()); signature.csb_flags = CS_VALID;
    signature.csb_base_offset = 4096; assert(!grant()); signature.csb_base_offset = 0;
    signature.csb_hash_pageshift = 14; assert(!grant()); signature.csb_hash_pageshift = 12;
    hashError = EAUTH; assert(!grant()); hashError = 0;
    changedHash = true; assert(!grant()); changedHash = false;
    auto map = [&](int prot, int expectedError, int expectedMaximum) {
        int maximum = 7; callbacks = 0;
        assert(mac_file_check_mmap(&root, &file, prot, MAP_PRIVATE, 0, &maximum) == expectedError);
        assert(maximum == expectedMaximum && callbacks == 2 && !references);
    };
    map(5, 0, 5); map(3, 0, 3); map(1, 0, 1);
    sandboxError = EACCES; map(5, 0, 5);
    sandboxError = EIO; map(5, EIO, 1);
    sandboxError = 0; map(5, 0, 1);
    sandboxError = EPERM;
    authorized = 0; map(5, EPERM, 1); authorized = 1;
    sandboxPolicy.mpc_name = "OtherSandbox"; map(5, EPERM, 1); sandboxPolicy.mpc_name = "Sandbox";
    otherError = EPERM; map(5, EPERM, 5);
    otherError = EACCES; map(5, EACCES, 5); otherError = 0;
    otherMaximum = 1; map(5, 0, 1); otherMaximum = 7;
    policies[0] = &sandboxPolicy; policies[1] = &amfiPolicy;
    otherError = EACCES; map(5, EACCES, 5); otherError = 0;
    otherMaximum = 1; map(5, 0, 1); otherMaximum = 7;
    map(7, EPERM, 1);
    int maximum = 1;
    assert(!fairlady_gpu_library_mmap_result("Sandbox", 5, EPERM, 1, &maximum) && maximum == 1);
    maximum = 7;
    assert(fairlady_gpu_library_mmap_result(nullptr, 5, EPERM, 7, &maximum) == EPERM && maximum == 7);
    puts("PASS: exact signed probe/library mmap, file identity/flags/protection rejection, all MAC callbacks, non-Sandbox errors/maxprot and no W+X");
}
