struct ipc_port { bool locked; ipc_space_t space; };
typedef struct ipc_port *ipc_port_t;
struct ipc_space { unsigned references, remote; bool fail; int pid; ipc_port_t port; };
#define IP_NULL NULL
#define IS_NULL NULL
static unsigned peerLookups, peerNames, portLocks;

static void is_reference(ipc_space_t space)
{
    assert(interrupts);
    space->references++;
}

static void is_release(ipc_space_t space)
{
    assert(interrupts && space->references && !portLocks);
    space->references--;
}

static int ipc_port_translate_send(ipc_space_t space, unsigned name, ipc_port_t *port)
{
    assert(interrupts && !inCallback && space->references && name == space->remote);
    peerLookups++;
    if (space->fail) return 1;
    assert(!space->port->locked);
    space->port->locked = true;
    portLocks++;
    *port = space->port;
    return KERN_SUCCESS;
}

static int ipc_port_get_receiver_task_locked(ipc_port_t port, void *task)
{
    assert(interrupts && port->locked && portLocks == 1 && !task);
    return port->space->pid;
}

static void ip_mq_unlock(ipc_port_t port)
{
    assert(interrupts && port->locked && portLocks == 1);
    port->locked = false;
    portLocks--;
}

void proc_name(int pid, char *buffer, int capacity)
{
    assert(interrupts && !inCallback && !portLocks && pid > 0);
    peerNames++;
    snprintf(buffer, (size_t)capacity, "receiver%d", pid);
}

@PROBE_SOURCE@

static void *capture_worker(void *unused)
{
    (void)unused;
    uiCapture();
    return NULL;
}

int main(void)
{
    struct map maps[3] = {{0}};
    struct task tasks[3] = {{0}};
    struct saved registers[6] = {{0}};
    struct thread threads[6] = {{0}};
    struct ipc_space spaces[3] = {{0}};
    struct ipc_port ports[3] = {{0}};
    const char *names[] = {"SpringBoard", "chronod", "liveactivitiesd"};
    for (unsigned role = 0; role < 3; role++) {
        spaces[role] = (struct ipc_space){.remote = 0x1234 + role, .pid = 600 + (int)role, .port = &ports[role]};
        ports[role].space = &spaces[role];
        tasks[role] = (struct task){.itk_space = &spaces[role], .task_shared_region_slide = 0x362000,
            .map = &maps[role], .images = 0x100000100ULL};
        for (unsigned slot = 0; slot < 2; slot++) {
            unsigned index = role * 2 + slot;
            registers[index] = (struct saved){.pc = 0x180000100ULL + index * 16,
                .lr = 0x180000200ULL + index * 16, .trap = (uint64_t)-47,
                .sp = 0x100002000ULL, .fp = 0x100002000ULL,
                .options = 0x8000000000000003ULL, .remote = 0xabcdef0000000000ULL | spaces[role].remote};
            threads[index] = (struct thread){.state = TH_WAIT, .machine = {&registers[index]}, .task = &tasks[role]};
            tasks[role].threads[slot] = &threads[index];
        }
        processes[role] = (struct proc){names[role], 25 + (int)role, false, &threads[role * 2], 1};
    }
    processCount = 3;
    struct saved original[6];
    memcpy(original, registers, sizeof(original));
    for (unsigned page = 0; page < 4; page++) {
        uiCapture(); native_ui_snapshot();
        assert(uiDisplayGeneration == 1 && native_ui_seen == 6 && !portLocks);
        for (unsigned index = 0; index < 6; index++) {
            const struct UiProcessState *record = &uiSnapshot[index];
            assert(record->peer == spaces[index / 2].pid && !record->peer_error);
            assert(record->mach_remote == spaces[index / 2].remote && record->mach_options == original[index].options);
            assert(record->frame_count == 16 && !threads[index].references && !uiSpaces[index]);
        }
        for (unsigned line = 0; line < 9; line++) {
            char output[128], expected[32];
            native_ui_progress_line(line, output, sizeof(output));
            assert(strlen(output) < 96);
            if (line % 3 == 0) {
                snprintf(expected, sizeof(expected), "to=%u/receiver%u e=0", 600 + line / 3, 600 + line / 3);
                assert(strstr(output, expected));
            } else if (line % 3 == 2) {
                snprintf(expected, sizeof(expected), "to=%u/0 b%u ", 600 + line / 3, page * 4);
                assert(strstr(output, expected));
            }
        }
        for (unsigned role = 0; role < 3; role++)
            assert(!spaces[role].references && !ports[role].locked && !maps[role].references && !tasks[role].busy);
    }
    assert(!memcmp(original, registers, sizeof(original)) && peerLookups == 24 && peerNames == 24);
    registers[0].trap = 375;
    registers[2].remote = 0;
    tasks[2].itk_space = IS_NULL;
    uiCapture();
    assert(uiPublished[0].peer == -1 && uiPublished[0].peer_error == 1);
    assert(uiPublished[2].peer == -1 && uiPublished[2].peer_error == 2);
    assert(uiPublished[4].peer == -1 && uiPublished[4].peer_error == 3);
    memcpy(registers, original, sizeof(original)); tasks[2].itk_space = &spaces[2];
    spaces[0].fail = true;
    registers[2].options = 2;
    spaces[2].pid = -1;
    uiCapture();
    assert(uiPublished[0].peer == -1 && uiPublished[0].peer_error == 4);
    assert(uiPublished[2].peer == 601 && uiPublished[2].peer_error == 5);
    assert(uiPublished[4].peer == -1 && !uiPublished[4].peer_error && !uiPublished[4].peer_name[0]);
    spaces[0].fail = false; registers[2].options = original[2].options; spaces[2].pid = 602;
    maps[0].fail = true; tasks[1].busy = true; threads[4].sched_lock = true;
    uiCapture(); native_ui_snapshot();
    assert(uiPublished[0].peer == 600 && !uiPublished[0].peer_error && uiPublished[0].image_error);
    assert(uiPublished[2].peer_error == 3 && uiPublished[4].peer_error == 1);
    maps[0].fail = false; tasks[1].busy = false; threads[4].sched_lock = false;
    struct UiProcessState snapshot[UI_PROCESSES];
    memcpy(snapshot, uiSnapshot, sizeof(snapshot));
    assert(!pthread_mutex_lock(&gate)); hold = true; entered = false; assert(!pthread_mutex_unlock(&gate));
    pthread_t worker;
    assert(!pthread_create(&worker, NULL, capture_worker, NULL));
    assert(!pthread_mutex_lock(&gate));
    while (!entered) assert(!pthread_cond_wait(&changed, &gate));
    assert(!pthread_mutex_unlock(&gate));
    unsigned beforeLookups = peerLookups, beforeReads = readCalls;
    for (unsigned attempt = 0; attempt < 1000; attempt++) {
        native_ui_snapshot();
        char output[96]; native_ui_progress_line(attempt % 9, output, sizeof(output));
        assert(!memcmp(snapshot, uiSnapshot, sizeof(snapshot)) && readCalls == beforeReads && peerLookups == beforeLookups);
    }
    assert(!pthread_mutex_lock(&gate)); hold = false; assert(!pthread_cond_broadcast(&changed));
    assert(!pthread_mutex_unlock(&gate)); assert(!pthread_join(worker, NULL));
    processCount = 0;
    uiCapture();
    for (unsigned index = 0; index < UI_PROCESSES; index++)
        assert(!uiPublished[index].pid && uiPublished[index].peer == -1 && uiPublished[index].peer_error == 1 && !uiSpaces[index]);
    for (unsigned role = 0; role < 3; role++)
        assert(!spaces[role].references && !ports[role].locked && !maps[role].references && !tasks[role].busy);
    assert(!memcmp(original, registers, sizeof(original)) && !portLocks);
    native_ui_probe_start(); native_ui_probe_start();
    assert(spawnCalls == 1 && !kernelWorker.references);
    puts("PASS: actual Mach2 peer lookup, low32 remote ABI, all six status codes, receive-only distinction, balanced space/port lifetimes, four pages and no frontend IPC work");
}
