struct LsdStorageSnapshot {
    uint64_t total_kib, free_kib, available_kib;
    unsigned pass, valid;
    int error, readonly;
};
static struct LsdStorageSnapshot lsd_storage_snapshot;
static unsigned lsd_storage_lock, lsd_storage_started, lsd_storage_phase;
extern volatile int native_owner_data_stage __attribute__((weak));

static void lsd_storage_capture(void)
{
    struct LsdStorageSnapshot draft = {0};
    draft.pass = native_ui_passes;
    draft.error = EAGAIN;
    if (&native_owner_data_stage && native_owner_data_stage == 4) {
        vnode_t directory = NULLVP;
        vfs_context_t context = vfs_context_kernel();
        __atomic_store_n(&lsd_storage_phase, 2, __ATOMIC_RELEASE);
        draft.error = vnode_lookup("/private/var", VNODE_LOOKUP_NOFOLLOW, &directory, context);
        if (!draft.error) {
            mount_t mount = vnode_mount(directory);
            struct vfs_attr attributes;
            VFSATTR_INIT(&attributes);
            VFSATTR_WANTED(&attributes, f_bsize);
            VFSATTR_WANTED(&attributes, f_blocks);
            VFSATTR_WANTED(&attributes, f_bfree);
            VFSATTR_WANTED(&attributes, f_bavail);
            VFSATTR_WANTED(&attributes, f_uuid);
            __atomic_store_n(&lsd_storage_phase, 3, __ATOMIC_RELEASE);
            draft.error = vfs_getattr(mount, &attributes, context);
            if (!draft.error) {
                uuid_t expected;
                if (uuid_parse(XNU_OWNER_DATA_VOLUME_UUID, expected) ||
                    !VFSATTR_IS_SUPPORTED(&attributes, f_uuid) ||
                    memcmp(expected, attributes.f_uuid, sizeof(expected))) draft.error = EXDEV;
                else if (!VFSATTR_IS_SUPPORTED(&attributes, f_bsize) ||
                         !VFSATTR_IS_SUPPORTED(&attributes, f_blocks) ||
                         !VFSATTR_IS_SUPPORTED(&attributes, f_bfree) ||
                         !VFSATTR_IS_SUPPORTED(&attributes, f_bavail)) draft.error = ENOTSUP;
                else if (!attributes.f_bsize || attributes.f_blocks > UINT64_MAX / attributes.f_bsize ||
                         attributes.f_bfree > attributes.f_blocks ||
                         attributes.f_bavail > attributes.f_blocks) draft.error = EOVERFLOW;
                else {
                    draft.total_kib = attributes.f_blocks * attributes.f_bsize / 1024;
                    draft.free_kib = attributes.f_bfree * attributes.f_bsize / 1024;
                    draft.available_kib = attributes.f_bavail * attributes.f_bsize / 1024;
                    draft.readonly = vfs_isrdonly(mount);
                    draft.valid = 1;
                }
            }
            vnode_put(directory);
        }
    }
    draft.pass = native_ui_passes;
    if (!__atomic_exchange_n(&lsd_storage_lock, 1, __ATOMIC_ACQUIRE)) {
        lsd_storage_snapshot = draft;
        __atomic_store_n(&lsd_storage_lock, 0, __ATOMIC_RELEASE);
    }
    __atomic_store_n(&lsd_storage_phase, 4, __ATOMIC_RELEASE);
}

void native_lsd_storage_line(char *buffer, size_t capacity)
{
    if (__atomic_exchange_n(&lsd_storage_lock, 1, __ATOMIC_ACQUIRE)) {
        snprintf(buffer, capacity, "VAR snapshot busy"); return;
    }
    struct LsdStorageSnapshot snapshot = lsd_storage_snapshot;
    __atomic_store_n(&lsd_storage_lock, 0, __ATOMIC_RELEASE);
    unsigned phase = __atomic_load_n(&lsd_storage_phase, __ATOMIC_ACQUIRE);
    if (!snapshot.valid) snprintf(buffer, capacity, "VAR s=%u e=%d at=%u space=NA", phase,
                                  snapshot.error, snapshot.pass);
    else snprintf(buffer, capacity, "VAR s=%u e=%d f=%llu a=%llu/%lluK ro=%d age=%u", phase,
                  snapshot.error, (unsigned long long)snapshot.free_kib,
                  (unsigned long long)snapshot.available_kib, (unsigned long long)snapshot.total_kib,
                  snapshot.readonly, native_ui_passes - snapshot.pass);
}

static void lsd_storage_worker(void *unused, wait_result_t result)
{
    (void)unused; (void)result;
    thread_set_thread_name(current_thread(), "fairlady_var_probe");
    for (;;) {
        lsd_storage_capture();
        assert_wait_timeout((event_t)&lsd_storage_phase, THREAD_UNINT, 30000, NSEC_PER_MSEC);
        thread_block(THREAD_CONTINUE_NULL);
    }
}

void native_lsd_storage_start(void)
{
    if (lsd_storage_started) return;
    lsd_storage_started = 1;
    __atomic_store_n(&lsd_storage_phase, 1, __ATOMIC_RELEASE);
    thread_t worker = THREAD_NULL;
    if (kernel_thread_start(lsd_storage_worker, NULL, &worker) == KERN_SUCCESS) thread_deallocate(worker);
    else __atomic_store_n(&lsd_storage_phase, 5, __ATOMIC_RELEASE);
}
