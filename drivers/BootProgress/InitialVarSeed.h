#include "FairladyInitialVarInput.h"

unsigned native_owner_initial_var_entries;

static int
native_owner_initial_var_parent(const char *path, mount_t expected_mount, vfs_context_t context)
{
    char parent[MAXPATHLEN];
    if (strncmp(path, "/private/var/", 13) || strlcpy(parent, path, sizeof(parent)) >= sizeof(parent)) return EINVAL;
    char *separator = strrchr(parent, '/');
    if (!separator) return EINVAL;
    *separator = 0;
    vnode_t directory = NULLVP;
    int error = vnode_lookup(parent, VNODE_LOOKUP_NOFOLLOW, &directory, context);
    if (error) return error;
    if (vnode_vtype(directory) != VDIR) error = ENOTDIR;
    else if (vnode_mount(directory) != expected_mount) error = EXDEV;
    vnode_put(directory);
    return error;
}

static int
native_owner_initial_var_metadata(vnode_t node, const struct FairladyInitialVarEntry *entry,
    mount_t expected_mount, int created, vfs_context_t context)
{
    enum vtype type = entry->kind == 1 ? VDIR : entry->kind == 2 ? VREG : VLNK;
    if (vnode_vtype(node) != type || vnode_mount(node) != expected_mount) return EINVAL;
    struct vnode_attr attributes;
    if (created) {
        VATTR_INIT(&attributes);
        VATTR_SET(&attributes, va_mode, entry->mode);
        VATTR_SET(&attributes, va_uid, entry->owner);
        VATTR_SET(&attributes, va_gid, entry->group);
        int error = vnode_setattr(node, &attributes, context);
        if (error) return error;
    }
    VATTR_INIT(&attributes);
    VATTR_WANTED(&attributes, va_mode);
    VATTR_WANTED(&attributes, va_uid);
    VATTR_WANTED(&attributes, va_gid);
    VATTR_WANTED(&attributes, va_data_size);
    int error = vnode_getattr(node, &attributes, context);
    if (error) return error;
    if ((attributes.va_mode & 07777) != entry->mode || attributes.va_uid != entry->owner ||
        attributes.va_gid != entry->group) return EINVAL;
    if (entry->kind == 2 && attributes.va_data_size != entry->size) return EIO;
    return 0;
}

static int
native_owner_initial_var_directory(proc_t process, user_addr_t scratch,
    const struct FairladyInitialVarEntry *entry, mount_t expected_mount, vfs_context_t context)
{
    struct mkdir_args request = {.path = scratch + 0x800, .mode = 0700};
    int32_t result = 0;
    int error = copyout(entry->path, request.path, strlen(entry->path) + 1);
    if (!error) error = mkdir(process, &request, &result);
    int created = error == 0;
    if (error && error != EEXIST) return error;
    vnode_t directory = NULLVP;
    error = vnode_lookup(entry->path, VNODE_LOOKUP_NOFOLLOW, &directory, context);
    if (error) return error;
    error = native_owner_initial_var_metadata(directory, entry, expected_mount, created, context);
    vnode_put(directory);
    return error;
}

static int
native_owner_initial_var_file(const struct FairladyInitialVarEntry *entry,
    mount_t expected_mount, uint8_t *buffer, vfs_context_t context)
{
    if (entry->offset > sizeof(fairlady_initial_var_bytes) ||
        entry->size > sizeof(fairlady_initial_var_bytes) - entry->offset) return EINVAL;
    vnode_t node = NULLVP;
    int flags = O_CREAT | O_EXCL | FREAD | FWRITE | O_NOFOLLOW;
    int error = vnode_open(entry->path, flags, 0600, 0, &node, context);
    int created = error == 0;
#if defined(XNU_FAIRLADY_PERSIST_DATA) && XNU_FAIRLADY_PERSIST_DATA
    if (error == EEXIST) {
        flags = FREAD | O_NOFOLLOW;
        error = vnode_open(entry->path, flags, 0600, 0, &node, context);
    }
#endif
    if (error) return error;
    if (vnode_vtype(node) != VREG || vnode_mount(node) != expected_mount) error = EINVAL;
    const uint8_t *data = fairlady_initial_var_bytes + entry->offset;
    int residual = 0;
    if (!error && created && entry->size) {
        error = vn_rdwr(UIO_WRITE, node, (caddr_t)(uintptr_t)data, (int)entry->size, 0,
            UIO_SYSSPACE, IO_NOAUTH | IO_UNIT, vfs_context_ucred(context), &residual, vfs_context_proc(context));
        if (!error && residual) error = EIO;
    }
    if (!error) error = native_owner_initial_var_metadata(node, entry, expected_mount, created, context);
    if (!error && created) error = VNOP_FSYNC(node, MNT_WAIT, context);
    for (uint32_t offset = 0; !error && offset < entry->size;) {
        uint32_t count = entry->size - offset;
        if (count > 4096) count = 4096;
        error = vn_rdwr(UIO_READ, node, (caddr_t)buffer, (int)count, offset, UIO_SYSSPACE,
            IO_NOAUTH, vfs_context_ucred(context), &residual, vfs_context_proc(context));
        if (!error && (residual || memcmp(buffer, data + offset, count))) error = EIO;
        offset += count;
    }
    int close_error = vnode_close(node, flags & (FREAD | FWRITE), context);
    return error ? error : close_error;
}

static int
native_owner_initial_var_link(proc_t process, user_addr_t scratch,
    const struct FairladyInitialVarEntry *entry, mount_t expected_mount, uint8_t *buffer, vfs_context_t context)
{
    size_t size = strlen(entry->target);
    if (size >= 1024) return EINVAL;
    struct symlink_args request = {.path = scratch + 0xc00, .link = scratch + 0x800};
    int32_t result = 0;
    int error = copyout(entry->target, request.path, size + 1);
    if (!error) error = copyout(entry->path, request.link, strlen(entry->path) + 1);
    if (!error) error = symlink(process, &request, &result);
    int created = error == 0;
#if defined(XNU_FAIRLADY_PERSIST_DATA) && XNU_FAIRLADY_PERSIST_DATA
    if (error == EEXIST) error = 0;
#endif
    if (error) return error;
    vnode_t node = NULLVP;
    error = vnode_lookup(entry->path, VNODE_LOOKUP_NOFOLLOW, &node, context);
    if (error) return error;
    error = native_owner_initial_var_metadata(node, entry, expected_mount, created, context);
    vnode_put(node);
    if (error) return error;
    struct readlink_args read = {.path = request.link, .buf = request.path, .count = 1023};
    error = readlink(process, &read, &result);
    if (!error && result != (int)size) error = EIO;
    if (!error) error = copyin(read.buf, buffer, size);
    if (!error && memcmp(buffer, entry->target, size)) error = EIO;
    return error;
}

static int
native_owner_initial_var_prepare(proc_t process, user_addr_t scratch, mount_t expected_mount)
{
    vfs_context_t context = vfs_context_current();
    uint8_t *buffer = kalloc_data(4096, Z_WAITOK);
    if (!buffer) return ENOMEM;
    int error = 0;
    for (unsigned index = 0; !error && index < FAIRLADY_INITIAL_VAR_COUNT; index++) {
        const struct FairladyInitialVarEntry *entry = &fairlady_initial_var_entries[index];
        error = native_owner_initial_var_parent(entry->path, expected_mount, context);
        if (!error && entry->kind == 1)
            error = native_owner_initial_var_directory(process, scratch, entry, expected_mount, context);
        else if (!error && entry->kind == 2)
            error = native_owner_initial_var_file(entry, expected_mount, buffer, context);
        else if (!error && entry->kind == 3)
            error = native_owner_initial_var_link(process, scratch, entry, expected_mount, buffer, context);
        else if (!error) error = EINVAL;
        if (!error) native_owner_initial_var_entries++;
    }
    kfree_data(buffer, 4096);
    return error;
}
