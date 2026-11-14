enum { CONTAINER_XPC_REASON_BYTES = 192 };
static struct {
    unsigned valid, publish, complete, matches;
    int read_error, reason_error;
    unsigned source, state, receive, send, target_uid, peer, flags, cancel, status;
    uint64_t object;
    char service[40], reason[CONTAINER_XPC_REASON_BYTES];
} container_xpc;

static void container_xpc_reset(void)
{
    container_xpc.valid = 0; container_xpc.publish = 0; container_xpc.complete = 0;
    container_xpc.matches = 0; container_xpc.read_error = 0; container_xpc.reason_error = 0;
    container_xpc.source = 0; container_xpc.state = 0; container_xpc.receive = 0;
    container_xpc.send = 0; container_xpc.target_uid = 0; container_xpc.peer = 0;
    container_xpc.flags = 0; container_xpc.cancel = 0; container_xpc.status = 0;
    container_xpc.object = 0; container_xpc.service[0] = 0; container_xpc.reason[0] = 0;
}

static int container_xpc_address(uint64_t address, size_t size)
{
    return address >= 0x100000000ULL && address < 0x8000000000ULL &&
           size <= 0x8000000000ULL - address;
}

static int container_xpc_read(uint64_t address, void *destination, size_t size)
{
    int error = container_xpc_address(address, size) ?
        copyin((user_addr_t)address, destination, size) : EINVAL;
    if (error) __atomic_store_n(&container_xpc.read_error, error, __ATOMIC_RELAXED);
    return error;
}

static void container_xpc_capture(uint64_t frame, uint64_t stack, uint64_t caller, uint64_t slide)
{
    if (__atomic_load_n(&container_xpc.complete, __ATOMIC_ACQUIRE) || caller < slide) return;
    unsigned source = caller - slide == 0x1c4c3cc88ULL ? 1 :
                      caller - slide == 0x1d1bef2bcULL ? 2 :
                      caller - slide == 0x1d1bf0008ULL ? 3 : 0;
    if (!source || (frame & 15) || frame < stack || frame - stack > 0x100000 ||
        frame - stack < 16) return;
    __atomic_fetch_add(&container_xpc.matches, 1, __ATOMIC_RELAXED);
    unsigned char uuid[16];
    if (container_xpc_read(user_crash_cache_base + slide + 88, uuid, sizeof(uuid))) return;
    for (unsigned index = 0; index < sizeof(uuid); index++) {
        if (uuid[index] != user_crash_cache_uuid[index]) {
            __atomic_store_n(&container_xpc.read_error, EINVAL, __ATOMIC_RELAXED); return;
        }
    }
    uint64_t saved[2];
    if (container_xpc_read(frame - 16, saved, sizeof(saved))) return;
    uint64_t object = saved[source == 3 ? 0 : 1];
    uint64_t words[27];
    if ((object & 7) || container_xpc_read(object, words, sizeof(words))) return;
    if ((words[0] & 0xffffffff8ULL) != 0x1e1d397e0ULL + slide || (unsigned)words[3] != 0) return;
    uint64_t label = 0;
    if (!container_xpc_address(words[18], 0x50) ||
        container_xpc_read(words[18] + 0x48, &label, sizeof(label)) ||
        !container_xpc_address(label, sizeof(container_xpc.service))) return;
    char service[sizeof(container_xpc.service)];
    size_t copied = 0;
    int error = copyinstr((user_addr_t)label, service, sizeof(service), &copied);
    if (error) { __atomic_store_n(&container_xpc.read_error, error, __ATOMIC_RELAXED); return; }
    if (strcmp(service, "com.apple.containermanagerd") &&
        strcmp(service, "com.apple.containermanagerd.system")) return;
    uint64_t reason[2] = {0};
    char message[CONTAINER_XPC_REASON_BYTES];
    message[0] = 0;
    int reason_error = 0;
    if (words[11]) {
        reason_error = container_xpc_read(words[11], reason, sizeof(reason));
        if (!reason_error && container_xpc_address(reason[1], sizeof(message))) {
            reason_error = copyinstr((user_addr_t)reason[1], message, sizeof(message), &copied);
            if (reason_error && reason_error != ENAMETOOLONG) message[0] = 0;
            message[sizeof(message) - 1] = 0;
            for (unsigned index = 0; message[index]; index++) {
                if ((unsigned char)message[index] < 32 || (unsigned char)message[index] > 126) message[index] = ' ';
            }
        } else if (!reason_error) reason_error = EINVAL;
    }
    if (__atomic_exchange_n(&container_xpc.publish, 1, __ATOMIC_ACQUIRE)) return;
    if (!container_xpc.complete && (!container_xpc.valid || reason[0] || !container_xpc.cancel)) {
        container_xpc.source = source; container_xpc.object = object;
        container_xpc.state = (unsigned)words[8]; container_xpc.receive = (unsigned)(words[8] >> 32);
        container_xpc.send = (unsigned)words[9]; container_xpc.target_uid = (unsigned)words[10];
        container_xpc.peer = (unsigned)(words[14] >> 32); container_xpc.flags = (unsigned)((words[26] >> 8) & 0xffff);
        container_xpc.cancel = (unsigned)reason[0]; container_xpc.reason_error = reason_error;
        container_xpc.status = source == 2 ? (unsigned)saved[0] : source == 3 ? (unsigned)saved[1] : 0;
        copy_line(container_xpc.service, sizeof(container_xpc.service), service);
        copy_line(container_xpc.reason, sizeof(container_xpc.reason), message);
        __atomic_store_n(&container_xpc.valid, 1, __ATOMIC_RELEASE);
        if (reason[0] && message[0]) __atomic_store_n(&container_xpc.complete, 1, __ATOMIC_RELEASE);
    }
    __atomic_store_n(&container_xpc.publish, 0, __ATOMIC_RELEASE);
}

static void container_xpc_line(unsigned detail, char *buffer, size_t capacity)
{
    if (!__atomic_load_n(&container_xpc.valid, __ATOMIC_ACQUIRE) ||
        __atomic_load_n(&container_xpc.publish, __ATOMIC_ACQUIRE)) {
        if (!detail) snprintf(buffer, capacity, "XPC pending m=%u r=%d", container_xpc.matches, container_xpc.read_error);
        else if (capacity) buffer[0] = 0;
        return;
    }
    if (!detail) {
        snprintf(buffer, capacity, "XPC %s src=%u", container_xpc.service, container_xpc.source); return;
    }
    if (detail == 1) {
        snprintf(buffer, capacity, "state=%u uid=%u peer=%u ports=%x/%x", container_xpc.state,
                 container_xpc.target_uid, container_xpc.peer, container_xpc.receive, container_xpc.send); return;
    }
    if (detail == 2) {
        if (container_xpc.source == 1)
            snprintf(buffer, capacity, "cancel=%u status=NA flags=%x r=%d/%d", container_xpc.cancel,
                     container_xpc.flags, container_xpc.read_error, container_xpc.reason_error);
        else snprintf(buffer, capacity, "cancel=%u status=%u flags=%x r=%d/%d", container_xpc.cancel,
                      container_xpc.status, container_xpc.flags, container_xpc.read_error, container_xpc.reason_error);
        return;
    }
    unsigned columns = width / CELL;
    unsigned visible = columns > 3 ? columns - 3 : 0;
    if (visible >= capacity && capacity) visible = (unsigned)capacity - 1;
    unsigned offset = (detail - 3) * visible;
    size_t length = 0;
    while (container_xpc.reason[length]) length++;
    if (offset >= length) {
        if (!length && detail == 3) snprintf(buffer, capacity, "why not captured");
        else if (capacity) buffer[0] = 0;
    }
    else snprintf(buffer, capacity, "> %.*s%s", (int)visible, container_xpc.reason + offset,
                  detail == 5 && (length - offset > visible || container_xpc.reason_error == ENAMETOOLONG) ? "~" : "");
}
