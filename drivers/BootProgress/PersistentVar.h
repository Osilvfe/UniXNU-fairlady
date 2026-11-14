unsigned native_owner_persistent_init;
unsigned native_owner_persistent_error;

static const char fairlady_var_marker_path[] = "/private/var/db/.fairlady-initial-var-v1";
static const char fairlady_var_marker[] =
    "Fairlady initial-var v1\nd9b1c572f40306dc3ec4e7e97001dde588c3d901e1bc3a1b87a25ede6cf00363\n";

static int
native_owner_persistent_marker(mount_t expected_mount, int create)
{
    vfs_context_t context = vfs_context_current();
    struct FairladyInitialVarEntry entry = {
        .path = fairlady_var_marker_path, .mode = 0600, .owner = 0, .group = 0,
        .size = sizeof(fairlady_var_marker) - 1, .kind = 2
    };
    int parent_error = native_owner_initial_var_parent(entry.path, expected_mount, context);
    if (parent_error) return parent_error;
    vnode_t node = NULLVP;
    int flags = FREAD | O_NOFOLLOW;
    if (create) flags |= O_CREAT | O_EXCL | FWRITE;
    int error = vnode_open(entry.path, flags, 0600, 0, &node, context);
    if (error) return error;
    if (vnode_vtype(node) != VREG || vnode_mount(node) != expected_mount) error = EINVAL;
    int residual = 0;
    if (!error && create) {
        error = vn_rdwr(UIO_WRITE, node, (caddr_t)(uintptr_t)fairlady_var_marker, entry.size, 0,
            UIO_SYSSPACE, IO_NOAUTH | IO_UNIT, vfs_context_ucred(context), &residual, vfs_context_proc(context));
        if (!error && residual) error = EIO;
    }
    if (!error) error = native_owner_initial_var_metadata(node, &entry, expected_mount, create, context);
    if (!error && create) error = VNOP_FSYNC(node, MNT_WAIT, context);
    char buffer[sizeof(fairlady_var_marker)];
    if (!error) {
        error = vn_rdwr(UIO_READ, node, buffer, entry.size, 0, UIO_SYSSPACE, IO_NOAUTH,
            vfs_context_ucred(context), &residual, vfs_context_proc(context));
        if (!error && (residual || memcmp(buffer, fairlady_var_marker, entry.size))) error = EIO;
    }
    int close_error = vnode_close(node, flags & (FREAD | FWRITE), context);
    return error ? error : close_error;
}

static int
native_owner_persistent_prepare(proc_t process, user_addr_t scratch, mount_t expected_mount)
{
    native_owner_persistent_init = 1;
    int error = native_owner_persistent_marker(expected_mount, 0);
    if (!error) {
        native_owner_persistent_init = 3;
        return 0;
    }
    if (error == ENOENT) {
        error = native_owner_initial_var_prepare(process, scratch, expected_mount);
        if (!error) error = native_owner_data_skeleton(process, scratch, expected_mount);
        if (!error) error = VFS_SYNC(expected_mount, MNT_WAIT, vfs_context_current());
        if (!error) error = native_owner_persistent_marker(expected_mount, 1);
        if (!error) error = VFS_SYNC(expected_mount, MNT_WAIT, vfs_context_current());
        if (!error) {
            native_owner_persistent_init = 2;
            return 0;
        }
    }
    native_owner_persistent_error = (unsigned)error;
    native_owner_persistent_init = 4;
    return error;
}
