#include <kern/task.h>
#include <kern/thread.h>
#include <kern/simple_lock.h>
#include <kern/sched_prim.h>
#include <kern/clock.h>
#include <kern/misc_protos.h>
#include <machine/machine_routines.h>
#include <arm/thread.h>
#include <vm/vm_map.h>
#include <ipc/ipc_space.h>
#include <ipc/ipc_port.h>
#ifndef XNU_FAIRLADY_LSD_LONGRUN
#define XNU_FAIRLADY_LSD_LONGRUN 0
#endif
#if XNU_FAIRLADY_LSD_LONGRUN
extern void native_lsd_storage_start(void);
#endif
#include <string.h>

struct proc;
typedef struct proc *proc_t;
extern char *proc_best_name(proc_t);
extern int proc_pid(proc_t);
extern int proc_ppid(proc_t);
extern uint32_t proc_getuid(proc_t);
extern void proc_name(int, char *, int);
extern void proc_lock(proc_t);
extern void proc_unlock(proc_t);
extern thread_t proc_thread(proc_t);
extern void proc_iterate(unsigned, int (*)(proc_t, void *), void *, int (*)(proc_t, void *), void *);

#ifndef XNU_FAIRLADY_UI_ROLE_PROBE
#define XNU_FAIRLADY_UI_ROLE_PROBE 0
#endif
#ifndef XNU_FAIRLADY_LSD_TRACE
#define XNU_FAIRLADY_LSD_TRACE 0
#endif
#ifndef XNU_FAIRLADY_LSD_ACTIVITY
#define XNU_FAIRLADY_LSD_ACTIVITY 0
#endif
#ifndef XNU_FAIRLADY_UI_DISPLAY_CHAIN
#define XNU_FAIRLADY_UI_DISPLAY_CHAIN 0
#endif
#ifndef XNU_FAIRLADY_UI_PROFILED
#define XNU_FAIRLADY_UI_PROFILED 0
#endif
#ifndef XNU_FAIRLADY_UI_NETWORK_CHAIN
#define XNU_FAIRLADY_UI_NETWORK_CHAIN 0
#endif
#ifndef XNU_FAIRLADY_UI_POST_UUID
#define XNU_FAIRLADY_UI_POST_UUID 0
#endif
#ifndef XNU_FAIRLADY_UI_CHRONO_CHAIN
#define XNU_FAIRLADY_UI_CHRONO_CHAIN 0
#endif
#ifndef XNU_FAIRLADY_UI_MACH_PEER
#define XNU_FAIRLADY_UI_MACH_PEER 0
#endif
#ifndef XNU_FAIRLADY_UI_REPLY_PEER
#define XNU_FAIRLADY_UI_REPLY_PEER 0
#endif

enum { UI_PROCESSES = XNU_FAIRLADY_UI_ROLE_PROBE ? 6 : 3,
       UI_FRAMES = XNU_FAIRLADY_LSD_TRACE ? 16 : XNU_FAIRLADY_UI_ROLE_PROBE ? 12 : 8, UI_THREAD_LIMIT = 16 };
_Static_assert(!XNU_FAIRLADY_LSD_TRACE || XNU_FAIRLADY_UI_ROLE_PROBE, "LSD mode requires role slots");
_Static_assert(!XNU_FAIRLADY_UI_MACH_PEER || (XNU_FAIRLADY_UI_ROLE_PROBE && XNU_FAIRLADY_UI_DISPLAY_CHAIN), "Mach peers require paged role slots");
_Static_assert(!XNU_FAIRLADY_UI_REPLY_PEER || XNU_FAIRLADY_UI_MACH_PEER, "Reply peers require Mach peers");
struct UiProcessState {
    int pid, parent;
    unsigned uid, sampled, state, slide, image_error, frame_count, frame_error;
    uint64_t pc, lr, trap, continuation, image;
    uint64_t stack, frame, frames[UI_FRAMES];
    unsigned ordinal, scanned, normal_listeners, error_listeners, listener_error;
#if XNU_FAIRLADY_UI_MACH_PEER
    uint64_t mach_options;
    unsigned mach_remote, peer_error;
    int peer;
    char peer_name[16];
#if XNU_FAIRLADY_UI_REPLY_PEER
    unsigned mach_receive;
#endif
#endif
};

#if XNU_FAIRLADY_UI_CHRONO_CHAIN
static const char *uiLabels[UI_PROCESSES] = {"SB", "SW", "CH", "CW", "LA", "LW"};
static unsigned uiDisplayGeneration;
#elif XNU_FAIRLADY_UI_POST_UUID
static const char *uiLabels[UI_PROCESSES] = {"SB", "SW", "BB", "BW", "LS", "LW"};
static unsigned uiDisplayGeneration;
#elif XNU_FAIRLADY_UI_NETWORK_CHAIN
static const char *uiLabels[UI_PROCESSES] = {"PD", "PW", "NE", "NW", "CD", "DW"};
static unsigned uiDisplayGeneration;
#elif XNU_FAIRLADY_UI_PROFILED
static const char *uiLabels[UI_PROCESSES] = {"SB", "SW", "PD", "PW", "CF", "CW"};
static unsigned uiDisplayGeneration;
#elif XNU_FAIRLADY_UI_DISPLAY_CHAIN
static const char *uiLabels[UI_PROCESSES] = {"SB", "SW", "BB", "BW", "RB", "RW"};
static unsigned uiDisplayGeneration;
#elif XNU_FAIRLADY_LSD_ACTIVITY
static const char *uiLabels[UI_PROCESSES] = {"LS", "LW", "IN", "IW", "--", "--"};
#elif XNU_FAIRLADY_LSD_TRACE
static const char *uiLabels[UI_PROCESSES] = {"LS", "LW", "CM", "CW", "SB", "SW"};
#elif XNU_FAIRLADY_UI_ROLE_PROBE
static const char *uiLabels[UI_PROCESSES] = {"SB", "SW", "BB", "BW", "RB", "RW"};
#else
static const char *uiLabels[UI_PROCESSES] = {"CM", "C1", "C2"};
#endif
static struct UiProcessState uiDraft[UI_PROCESSES], uiPublished[UI_PROCESSES], uiSnapshot[UI_PROCESSES];
static vm_map_t uiMaps[UI_PROCESSES];
#if XNU_FAIRLADY_UI_MACH_PEER
static ipc_space_t uiSpaces[UI_PROCESSES];
#if XNU_FAIRLADY_UI_REPLY_PEER
static thread_t uiThreads[UI_PROCESSES];
#endif
#endif
static uint64_t uiImages[UI_PROCESSES];
static unsigned uiStarted, uiPublishLock;
static unsigned uiPublishedPasses, uiPublishedSeen;
volatile unsigned native_ui_passes, native_ui_seen, native_ui_worker, native_ui_target;
extern volatile uint32_t native_legacy_rpc_calls;
extern volatile int native_legacy_rpc_status;

static unsigned uiIndex(proc_t process)
{
    const char *name = proc_best_name(process);
#if XNU_FAIRLADY_UI_CHRONO_CHAIN
    if (!strcmp(name, "SpringBoard")) return 0;
    if (!strcmp(name, "chronod")) return 2;
    if (!strcmp(name, "liveactivitiesd")) return 4;
    return UI_PROCESSES;
#elif XNU_FAIRLADY_UI_POST_UUID
    if (!strcmp(name, "SpringBoard")) return 0;
    if (!strcmp(name, "backboardd")) return 2;
    if (!strcmp(name, "lsd")) return 4;
    return UI_PROCESSES;
#elif XNU_FAIRLADY_UI_NETWORK_CHAIN
    if (!strcmp(name, "profiled")) return 0;
    if (!strcmp(name, "nehelper")) return 2;
    if (!strcmp(name, "configd")) return 4;
    return UI_PROCESSES;
#elif XNU_FAIRLADY_UI_PROFILED
    if (!strcmp(name, "SpringBoard")) return 0;
    if (!strcmp(name, "profiled")) return 2;
    if (!strcmp(name, "cfprefsd") && proc_getuid(process) == ((uiPublishedPasses / 4) % 2 ? 501U : 0U)) return 4;
    return UI_PROCESSES;
#elif XNU_FAIRLADY_UI_DISPLAY_CHAIN
    if (!strcmp(name, "SpringBoard")) return 0;
    if (!strcmp(name, "backboardd")) return 2;
    if (!strcmp(name, "runningboardd")) return 4;
    return UI_PROCESSES;
#elif XNU_FAIRLADY_LSD_ACTIVITY
    if (!strcmp(name, "lsd")) return 0;
    if (!strcmp(name, "installd")) return 2;
    return UI_PROCESSES;
#elif XNU_FAIRLADY_LSD_TRACE
    if (!strcmp(name, "lsd")) return 0;
    if (!strcmp(name, "containermanagerd")) return 2;
    if (!strcmp(name, "SpringBoard")) return 4;
    return UI_PROCESSES;
#elif XNU_FAIRLADY_UI_ROLE_PROBE
    if (!strcmp(name, "SpringBoard")) return 0;
    if (!strcmp(name, "backboardd")) return 2;
    if (!strcmp(name, "runningboardd")) return 4;
    return UI_PROCESSES;
#else
    return strcmp(name, "containermanagerd") ? UI_PROCESSES : 0;
#endif
}

static int uiSelected(proc_t process, void *unused)
{
    (void)unused;
    return uiIndex(process) < UI_PROCESSES;
}

static int uiUserAddress(uint64_t address, size_t size)
{
    return address >= 0x100000000ULL && address < 0x8000000000ULL && size <= 0x8000000000ULL - address;
}

static void uiCaptureThread(thread_t thread, struct UiProcessState *record)
{
    bool interrupts = ml_set_interrupts_enabled(false);
    if (simple_lock_try(&thread->sched_lock, &thread_lck_grp)) {
        record->sampled = 1;
        record->state = thread->state;
        record->continuation = (uint64_t)thread->continuation;
        arm_saved_state_t *registers = thread->machine.upcb;
        if ((record->state & TH_WAIT) && !(record->state & TH_RUN) && registers && is_saved_state64(registers)) {
            record->pc = get_saved_state_pc(registers);
            record->lr = get_saved_state_lr(registers);
            record->trap = get_saved_state_reg(registers, 16);
            record->stack = get_saved_state_sp(registers);
            record->frame = get_saved_state_fp(registers);
#if XNU_FAIRLADY_UI_MACH_PEER
            record->mach_options = get_saved_state_reg(registers, 1);
            record->mach_remote = (unsigned)get_saved_state_reg(registers, 3);
#if XNU_FAIRLADY_UI_REPLY_PEER
            record->mach_receive = (unsigned)(get_saved_state_reg(registers, 5) >> 32);
#endif
#endif
        }
        thread_unlock(thread);
    }
    ml_set_interrupts_enabled(interrupts);
}

static int uiCaptureProcess(proc_t process, void *unused)
{
    (void)unused;
    unsigned index = uiIndex(process);
    if (index == UI_PROCESSES || uiDraft[index].pid) return 0;
    native_ui_target = index;
    struct UiProcessState *record = &uiDraft[index];
    record->pid = proc_pid(process);
    record->parent = proc_ppid(process);
    record->uid = proc_getuid(process);
    native_ui_worker = 2;
    proc_lock(process);
    thread_t thread = proc_thread(process);
    if (thread) thread_reference(thread);
    proc_unlock(process);
    if (!thread) return 0;
#if XNU_FAIRLADY_UI_REPLY_PEER
    uiThreads[index] = thread;
    thread_reference(thread);
#endif
    native_ui_worker = 3;
    uiCaptureThread(thread, record);
    task_t task = get_threadtask(thread);
    vm_map_t map = VM_MAP_NULL;
#if XNU_FAIRLADY_UI_MACH_PEER
    ipc_space_t space = IS_NULL;
#endif
    uint64_t images = 0;
    thread_t workers[UI_THREAD_LIMIT];
    unsigned count = 0;
    if (task && task_lock_try(task)) {
        record->slide = task->task_shared_region_slide;
        images = task_get_all_image_info_addr(task);
        map = task->map;
        if (map) vm_map_reference(map);
#if XNU_FAIRLADY_UI_MACH_PEER
        space = task->itk_space;
        if (space) is_reference(space);
#endif
        thread_t candidate;
        queue_iterate(&task->threads, candidate, thread_t, task_threads) {
            if (record->scanned == UI_THREAD_LIMIT) break;
            record->scanned++;
            if (candidate == thread) continue;
            thread_reference(candidate);
            workers[count++] = candidate;
        }
        task_unlock(task);
    }
    unsigned selected = XNU_FAIRLADY_UI_ROLE_PROBE ? index + 1 : 1;
    unsigned limit = XNU_FAIRLADY_UI_ROLE_PROBE ? index + 2 : UI_PROCESSES;
    for (unsigned worker = 0; worker < count; worker++) {
        unsigned ordinal = XNU_FAIRLADY_LSD_TRACE ? (worker + uiPublishedPasses / 4) % count : worker;
        if (selected < limit) {
            struct UiProcessState candidate = {0};
            uiCaptureThread(workers[ordinal], &candidate);
            if (candidate.pc && candidate.trap != 368) {
                candidate.pid = record->pid; candidate.parent = record->parent;
                candidate.uid = record->uid; candidate.slide = record->slide;
                candidate.ordinal = ordinal + 1;
                uiDraft[selected] = candidate;
#if XNU_FAIRLADY_UI_REPLY_PEER
                uiThreads[selected] = workers[ordinal];
                thread_reference(workers[ordinal]);
#endif
                uiMaps[selected] = map;
                if (map) vm_map_reference(map);
#if XNU_FAIRLADY_UI_MACH_PEER
                uiSpaces[selected] = space;
                if (space) is_reference(space);
#endif
                uiImages[selected++] = images;
            }
        }
    }
    for (unsigned worker = 0; worker < count; worker++) thread_deallocate(workers[worker]);
    thread_deallocate(thread);
    uiMaps[index] = map;
#if XNU_FAIRLADY_UI_MACH_PEER
    uiSpaces[index] = space;
#endif
    uiImages[index] = images;
    return 0;
}

#if XNU_FAIRLADY_UI_MACH_PEER
#if XNU_FAIRLADY_UI_REPLY_PEER
static int uiReadReplyPeer(struct UiProcessState *record, ipc_space_t space, thread_t thread)
{
    if (!space || !thread || !(record->mach_options & MACH_RCV_MSG) || !record->mach_receive) return 0;
    ipc_port_t reply = IP_NULL, destination = IP_NULL;
    if (ipc_port_translate_receive(space, record->mach_receive, &reply) != KERN_SUCCESS) return 0;
    int pid = 0;
    if (reply->ip_specialreply && reply->ip_messages.imq_srp_owner_thread == thread) {
        pid = ipc_special_reply_get_pid_locked(reply);
        if (pid <= 0 && reply->ip_sync_link_state == PORT_SYNC_LINK_PORT) {
            destination = reply->ip_sync_inheritor_port;
            if (IP_VALID(destination)) ip_reference(destination);
        }
    }
    ip_mq_unlock(reply);
    if (pid > 0) {
        record->peer = pid;
        record->peer_error = 6;
        return 1;
    }
    if (IP_VALID(destination)) {
        pid = ipc_port_get_receiver_task(destination, NULL);
        ip_release(destination);
        if (pid > 0) {
            record->peer = pid;
            record->peer_error = 7;
            return 1;
        }
    }
    return 0;
}
#endif

static void uiReadPeer(unsigned index)
{
    struct UiProcessState *record = &uiDraft[index];
    ipc_space_t space = uiSpaces[index];
    record->peer = -1;
    record->peer_error = 1;
    if (record->pc && record->trap == (uint64_t)-47) {
        record->peer_error = 2;
#if XNU_FAIRLADY_UI_REPLY_PEER
        if (uiReadReplyPeer(record, space, uiThreads[index])) goto complete;
#endif
        if (record->mach_remote) {
            record->peer_error = 3;
            if (space) {
                ipc_port_t port = IP_NULL;
                record->peer_error = 4;
                if (ipc_port_translate_send(space, record->mach_remote, &port) == KERN_SUCCESS) {
                    record->peer = ipc_port_get_receiver_task_locked(port, NULL);
                    record->peer_error = (record->mach_options & 1) ? 0 : 5;
#if XNU_FAIRLADY_UI_REPLY_PEER
                    if (record->peer_error == 5 &&
                        (record->mach_options & (MACH_RCV_MSG | MACH_RCV_SYNC_WAIT)) == (MACH_RCV_MSG | MACH_RCV_SYNC_WAIT))
                        record->peer_error = 8;
#endif
                    ip_mq_unlock(port);
                }
            }
        }
    }
#if XNU_FAIRLADY_UI_REPLY_PEER
complete:
    if (uiThreads[index]) thread_deallocate(uiThreads[index]);
    uiThreads[index] = THREAD_NULL;
#endif
    if (record->peer > 0) proc_name(record->peer, record->peer_name, sizeof(record->peer_name));
    if (space) is_release(space);
    uiSpaces[index] = IS_NULL;
}
#endif

#if !XNU_FAIRLADY_UI_ROLE_PROBE
static void uiReadListeners(struct UiProcessState *record, vm_map_t map)
{
    static const unsigned char expected[16] = {
        0x8f, 0x97, 0x04, 0x52, 0xc9, 0xe3, 0x3e, 0x88,
        0xb1, 0x14, 0xfe, 0xb1, 0x86, 0x4b, 0xc9, 0xe0
    };
    static const uint64_t addresses[] = {
        0x1e282dd48ULL, 0x1e282dda0ULL, 0x1de6341a8ULL, 0x1de6341a0ULL
    };
    record->listener_error = 1;
    unsigned char uuid[16];
    if (vm_map_read_user(map, 0x180000058ULL + record->slide, uuid, sizeof(uuid)) != KERN_SUCCESS) return;
    record->listener_error = 2;
    if (memcmp(uuid, expected, sizeof(uuid))) return;
    record->listener_error = 3;
    uint64_t listeners[4];
    for (unsigned index = 0; index < 4; index++) {
        if (vm_map_read_user(map, addresses[index] + record->slide,
                             &listeners[index], sizeof(listeners[index])) != KERN_SUCCESS) return;
    }
    record->normal_listeners = (listeners[0] != 0) | ((listeners[1] != 0) << 1);
    record->error_listeners = (listeners[2] != 0) | ((listeners[3] != 0) << 1);
    record->listener_error = 0;
}
#endif

static void uiReadImage(unsigned index)
{
    struct UiProcessState *record = &uiDraft[index];
    vm_map_t map = uiMaps[index];
    uint64_t images = uiImages[index];
    native_ui_worker = 4;
    native_ui_target = index;
    record->image_error = 1;
    record->listener_error = 1;
#if XNU_FAIRLADY_UI_MACH_PEER
    uiReadPeer(index);
#endif
    if (map) {
        struct { uint32_t version, count; uint64_t array; } info = {0};
        uint64_t image = 0;
        if (uiUserAddress(images, sizeof(info)) &&
            vm_map_read_user(map, images, &info, sizeof(info)) == KERN_SUCCESS &&
            info.count && info.count < 4096 && uiUserAddress(info.array, sizeof(image)) &&
            vm_map_read_user(map, info.array, &image, sizeof(image)) == KERN_SUCCESS &&
            uiUserAddress(image, 32)) {
            record->image = image;
            record->image_error = 0;
        }
#if !XNU_FAIRLADY_UI_ROLE_PROBE
        if (!index) uiReadListeners(record, map);
#endif
        uint64_t frame = record->frame;
        for (unsigned depth = 0; record->pc && frame && depth < UI_FRAMES; depth++) {
            if ((frame & 15) || !uiUserAddress(record->stack, 16) ||
                !uiUserAddress(frame, 16) || frame < record->stack || frame - record->stack > 0x100000) {
                record->frame_error = 1; break;
            }
            uint64_t pair[2];
            if (vm_map_read_user(map, frame, pair, sizeof(pair)) != KERN_SUCCESS) {
                record->frame_error = 2; break;
            }
            if (!uiUserAddress(pair[1], 4)) { record->frame_error = 3; break; }
            record->frames[record->frame_count++] = pair[1];
            if (!pair[0]) break;
            if (pair[0] <= frame) { record->frame_error = 4; break; }
            frame = pair[0];
        }
        vm_map_deallocate(map);
        uiMaps[index] = VM_MAP_NULL;
    }
}

static void uiCapture(void)
{
    native_ui_worker = 1;
    memset(uiDraft, 0, sizeof(uiDraft));
    proc_iterate(5, uiCaptureProcess, NULL, uiSelected, NULL);
    for (unsigned index = 0; index < UI_PROCESSES; index++) uiReadImage(index);
    unsigned seen = 0;
    for (unsigned index = 0; index < UI_PROCESSES; index++) seen += uiDraft[index].pid != 0;
    if (!__atomic_exchange_n(&uiPublishLock, 1, __ATOMIC_ACQUIRE)) {
        memcpy(uiPublished, uiDraft, sizeof(uiPublished));
        uiPublishedPasses++;
        uiPublishedSeen = seen;
        __atomic_store_n(&uiPublishLock, 0, __ATOMIC_RELEASE);
    }
    native_ui_worker = 0;
}

void native_ui_snapshot(void)
{
    if (__atomic_exchange_n(&uiPublishLock, 1, __ATOMIC_ACQUIRE)) return;
#if XNU_FAIRLADY_UI_DISPLAY_CHAIN
    if (!uiDisplayGeneration || uiPublishedPasses - uiDisplayGeneration >= 4) {
        memcpy(uiSnapshot, uiPublished, sizeof(uiSnapshot));
        uiDisplayGeneration = uiPublishedPasses;
    }
#else
    memcpy(uiSnapshot, uiPublished, sizeof(uiSnapshot));
#endif
    native_ui_passes = uiPublishedPasses;
    native_ui_seen = uiPublishedSeen;
    __atomic_store_n(&uiPublishLock, 0, __ATOMIC_RELEASE);
}

void native_ui_progress_line(unsigned line, char *buffer, size_t capacity)
{
#if XNU_FAIRLADY_UI_ROLE_PROBE
    unsigned index = line / 3 * 2;
    if (index >= UI_PROCESSES) { if (capacity) buffer[0] = 0; return; }
    const struct UiProcessState *record = &uiSnapshot[index];
    const struct UiProcessState *worker = &uiSnapshot[index + 1];
#if XNU_FAIRLADY_UI_DISPLAY_CHAIN
    unsigned start = ((native_ui_passes - uiDisplayGeneration) % 4) * 4;
    if (line % 3 == 0) {
        if (!record->pid)
            snprintf(buffer, capacity, "%s absent g=%u pass=%u w=%u:%s", uiLabels[index],
                     uiDisplayGeneration, native_ui_passes, native_ui_worker,
                     uiLabels[native_ui_target % UI_PROCESSES]);
        else {
#if XNU_FAIRLADY_UI_MACH_PEER
            snprintf(buffer, capacity, "%s p=%d u=%u b=%llx +=%x g=%u M=%x/%u to=%d/%.15s e=%u", uiLabels[index],
                     record->pid, record->uid, (unsigned long long)record->image, record->slide,
                     uiDisplayGeneration, record->state, record->sampled, record->peer,
                     record->peer_name[0] ? record->peer_name : "-", record->peer_error);
#else
            snprintf(buffer, capacity, "%s p=%d u=%u b=%llx +=%x g=%u M=%x/%u pc=%llx", uiLabels[index],
                     record->pid, record->uid, (unsigned long long)record->image, record->slide,
                     uiDisplayGeneration, record->state, record->sampled, (unsigned long long)record->pc);
#endif
        }
    } else if (line % 3 == 1) {
        snprintf(buffer, capacity, "%s M g=%u t=%lld n=%u e=%u/%u b%u %llx %llx %llx %llx", uiLabels[index],
                 uiDisplayGeneration, (long long)record->trap, record->frame_count,
                 record->image_error, record->frame_error, start,
                 (unsigned long long)record->frames[start], (unsigned long long)record->frames[start + 1],
                 (unsigned long long)record->frames[start + 2], (unsigned long long)record->frames[start + 3]);
    } else {
#if XNU_FAIRLADY_UI_MACH_PEER
        snprintf(buffer, capacity, "%s%u g=%u t=%lld n=%u e=%u to=%d/%u b%u %llx %llx %llx %llx", uiLabels[index + 1],
                 worker->ordinal, uiDisplayGeneration, (long long)worker->trap, worker->frame_count,
                 worker->frame_error, worker->peer, worker->peer_error, start,
                 (unsigned long long)worker->frames[start], (unsigned long long)worker->frames[start + 1],
                 (unsigned long long)worker->frames[start + 2], (unsigned long long)worker->frames[start + 3]);
#else
        snprintf(buffer, capacity, "%s%u g=%u s=%x/%u t=%lld n=%u e=%u b%u %llx %llx %llx %llx", uiLabels[index + 1],
                 worker->ordinal, uiDisplayGeneration, worker->state, worker->sampled,
                 (long long)worker->trap, worker->frame_count, worker->frame_error, start,
                 (unsigned long long)worker->frames[start], (unsigned long long)worker->frames[start + 1],
                 (unsigned long long)worker->frames[start + 2], (unsigned long long)worker->frames[start + 3]);
#endif
    }
    return;
#endif
    if (line % 3 == 0) {
        if (!record->pid) snprintf(buffer, capacity, "%s absent pass=%u w=%u:%s", uiLabels[index],
                                  native_ui_passes, native_ui_worker, uiLabels[native_ui_target % UI_PROCESSES]);
#if XNU_FAIRLADY_LSD_TRACE
        else snprintf(buffer, capacity, "%s p=%d/%d u=%u b=%llx +=%x M=%x/%u pc=%llx", uiLabels[index],
                      record->pid, record->parent, record->uid, (unsigned long long)record->image,
                      record->slide, record->state, record->sampled, (unsigned long long)record->pc);
#else
        else snprintf(buffer, capacity, "%s p=%d/%d b=%llx +=%x M=%x/%u pc=%llx", uiLabels[index],
                      record->pid, record->parent, (unsigned long long)record->image,
                      record->slide, record->state, record->sampled, (unsigned long long)record->pc);
#endif
    } else if (line % 3 == 1) {
        unsigned start = XNU_FAIRLADY_LSD_TRACE ? (native_ui_passes % 4) * 4 :
                         record->frame_count > 4 ? record->frame_count - 4 : 0;
        snprintf(buffer, capacity, "%s M t=%lld n=%u e=%u/%u b%u %llx %llx %llx %llx", uiLabels[index],
                 (long long)record->trap, record->frame_count, record->image_error, record->frame_error, start,
                 (unsigned long long)record->frames[start], (unsigned long long)record->frames[start + 1],
                 (unsigned long long)record->frames[start + 2], (unsigned long long)record->frames[start + 3]);
    } else {
#if XNU_FAIRLADY_LSD_TRACE
        unsigned start = (native_ui_passes % 4) * 4;
        snprintf(buffer, capacity, "%s%u s=%x/%u pc=%llx n=%u e=%u b%u %llx %llx %llx %llx", uiLabels[index + 1],
                 worker->ordinal, worker->state, worker->sampled, (unsigned long long)worker->pc,
                 worker->frame_count, worker->frame_error, start,
                 (unsigned long long)worker->frames[start], (unsigned long long)worker->frames[start + 1],
                 (unsigned long long)worker->frames[start + 2], (unsigned long long)worker->frames[start + 3]);
#else
        unsigned start = worker->frame_count > 3 ? worker->frame_count - 3 : 0;
        snprintf(buffer, capacity, "%s W%u s=%x/%u pc=%llx n=%u e=%u/%u b%u %llx %llx %llx", uiLabels[index],
                 worker->ordinal, worker->state, worker->sampled, (unsigned long long)worker->pc,
                 worker->frame_count, worker->image_error, worker->frame_error, start,
                 (unsigned long long)worker->frames[start], (unsigned long long)worker->frames[start + 1],
                 (unsigned long long)worker->frames[start + 2]);
#endif
    }
#else
    unsigned index = line / 3;
    if (index >= UI_PROCESSES) { if (capacity) buffer[0] = 0; return; }
    const struct UiProcessState *record = &uiSnapshot[index];
    if (line % 3 == 0) {
        if (!record->pid) snprintf(buffer, capacity, "%s absent pass=%u w=%u:%s", uiLabels[index],
                                  native_ui_passes, native_ui_worker, uiLabels[native_ui_target % UI_PROCESSES]);
        else snprintf(buffer, capacity, "%s p=%d/%d u=%u s=%x/%u b=%llx +=%x", uiLabels[index],
                      record->pid, record->parent, record->uid, record->state, record->sampled,
                      (unsigned long long)record->image, record->slide);
    } else if (!index && line % 3 == 1) {
        snprintf(buffer, capacity, "L normal=%x permanent=%x e=%u threads=%u pass=%u",
                 record->normal_listeners, record->error_listeners, record->listener_error,
                 record->scanned, native_ui_passes);
    } else if (!index) {
        snprintf(buffer, capacity, "main pc=%llx lr=%llx t=%lld",
                 (unsigned long long)record->pc, (unsigned long long)record->lr, (long long)record->trap);
    } else if (line % 3 == 1) {
        snprintf(buffer, capacity, "pc=%llx lr=%llx t=%lld n=%u e=%u/%u",
                 (unsigned long long)record->pc, (unsigned long long)record->lr,
                 (long long)record->trap, record->frame_count, record->image_error, record->frame_error);
    } else {
        unsigned start = record->frame_count > 4 ? record->frame_count - 4 : 0;
        snprintf(buffer, capacity, "B%u %llx %llx %llx %llx", start,
                 (unsigned long long)record->frames[start], (unsigned long long)record->frames[start + 1],
                 (unsigned long long)record->frames[start + 2], (unsigned long long)record->frames[start + 3]);
    }
#endif
}

static void uiWorker(void *unused, wait_result_t result)
{
    (void)unused; (void)result;
    thread_set_thread_name(current_thread(), "fairlady_ui_probe");
    for (;;) {
        uiCapture();
        assert_wait_timeout((event_t)&native_ui_worker, THREAD_UNINT, 5000, NSEC_PER_MSEC);
        thread_block(THREAD_CONTINUE_NULL);
    }
}

void native_ui_probe_start(void)
{
    if (uiStarted) return;
    uiStarted = 1;
#if XNU_FAIRLADY_LSD_LONGRUN
    native_lsd_storage_start();
#endif
    thread_t worker = THREAD_NULL;
    if (kernel_thread_start(uiWorker, NULL, &worker) == KERN_SUCCESS) thread_deallocate(worker);
    else native_ui_worker = 5;
}
