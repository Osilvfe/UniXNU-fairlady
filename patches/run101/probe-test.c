static void *capture_worker(void *unused)
{
    (void)unused;
    uiCapture();
    return NULL;
}

int main(void)
{
    assert(UI_PROCESSES == 6 && UI_FRAMES == 16);
    struct map maps[3] = {{0}};
    struct task tasks[3] = {{0}};
    struct saved registers[6] = {{0}};
    struct thread threads[6] = {{0}};
    const char *names[] = {"SpringBoard", "chronod", "liveactivitiesd"};
    const char *labels[] = {"SB p=", "CH p=", "LA p="};
    for (unsigned role = 0; role < 3; role++) {
        tasks[role] = (struct task){.task_shared_region_slide = 0x362000,
            .map = &maps[role], .images = 0x100000100ULL};
        for (unsigned slot = 0; slot < 2; slot++) {
            unsigned index = role * 2 + slot;
            registers[index] = (struct saved){.pc = 0x180000100ULL + index * 16,
                .lr = 0x180000200ULL + index * 16, .trap = slot ? (uint64_t)-36 : (uint64_t)-47,
                .sp = 0x100002000ULL, .fp = 0x100002000ULL};
            threads[index] = (struct thread){.state = TH_WAIT, .machine = {&registers[index]}, .task = &tasks[role]};
            tasks[role].threads[slot] = &threads[index];
        }
        processes[role] = (struct proc){names[role], 25 + (int)role, false, &threads[role * 2], 1};
    }
    processes[3] = (struct proc){"backboardd", 97, false, &threads[0], 1};
    processes[4] = (struct proc){"lsd", 180, false, &threads[0], 1};
    processes[5] = (struct proc){"chronod_helper", 181, false, &threads[0], 1};
    processes[6] = (struct proc){"liveactivitiesd_helper", 182, false, &threads[0], 1};
    processes[7] = (struct proc){"profiled", 183, false, &threads[0], 1};
    processCount = 8;
    struct saved original[6];
    memcpy(original, registers, sizeof(original));
    uiCapture();
    native_ui_snapshot();
    assert(native_ui_passes == 1 && uiDisplayGeneration == 1 && native_ui_seen == 6 && readCalls == 108);
    assert(!memcmp(original, registers, sizeof(original)));
    for (unsigned index = 0; index < 6; index++) registers[index].pc += 0x1000;
    for (unsigned page = 0; page < 4; page++) {
        if (page) { uiCapture(); native_ui_snapshot(); }
        assert(uiDisplayGeneration == 1 && native_ui_passes == page + 1);
        for (unsigned role = 0; role < 3; role++) {
            assert(!maps[role].references && !tasks[role].busy);
            for (unsigned slot = 0; slot < 2; slot++) {
                unsigned index = role * 2 + slot;
                assert(uiSnapshot[index].pid == 25 + (int)role && uiSnapshot[index].pc == original[index].pc);
                assert(uiSnapshot[index].frame_count == 16 && !threads[index].references);
            }
            char line[96], expected[20];
            native_ui_progress_line(role * 3, line, sizeof(line));
            assert(strstr(line, labels[role]) && strstr(line, "g=1 M=1/1 pc="));
            snprintf(expected, sizeof(expected), "b%u ", page * 4);
            native_ui_progress_line(role * 3 + 1, line, sizeof(line));
            assert(strstr(line, "M g=1 t=-47 n=16") && strstr(line, expected));
            native_ui_progress_line(role * 3 + 2, line, sizeof(line));
            assert(strstr(line, "g=1 s=1/1 t=-36 n=16") && strstr(line, expected));
        }
    }
    uiCapture(); native_ui_snapshot();
    assert(uiDisplayGeneration == 5 && uiSnapshot[0].pc == registers[0].pc);
    struct UiProcessState snapshot[UI_PROCESSES];
    memcpy(snapshot, uiSnapshot, sizeof(snapshot));
    assert(!pthread_mutex_lock(&gate)); hold = true; entered = false; assert(!pthread_mutex_unlock(&gate));
    pthread_t worker;
    assert(!pthread_create(&worker, NULL, capture_worker, NULL));
    assert(!pthread_mutex_lock(&gate));
    while (!entered) assert(!pthread_cond_wait(&changed, &gate));
    assert(!pthread_mutex_unlock(&gate));
    unsigned before_reads = readCalls;
    for (unsigned attempt = 0; attempt < 1000; attempt++) {
        native_ui_snapshot();
        char line[96]; native_ui_progress_line(attempt % 9, line, sizeof(line));
        assert(!memcmp(snapshot, uiSnapshot, sizeof(snapshot)) && readCalls == before_reads);
    }
    assert(!pthread_mutex_lock(&gate)); hold = false; assert(!pthread_cond_broadcast(&changed));
    assert(!pthread_mutex_unlock(&gate)); assert(!pthread_join(worker, NULL));
    native_ui_snapshot(); assert(native_ui_passes == 6 && uiDisplayGeneration == 5);
    maps[1].fail = true; tasks[2].busy = true; threads[0].sched_lock = true;
    for (unsigned attempt = 0; attempt < 3; attempt++) { uiCapture(); native_ui_snapshot(); }
    assert(uiDisplayGeneration == 9 && !uiSnapshot[0].sampled && uiSnapshot[2].image_error && !uiSnapshot[4].image);
    for (unsigned role = 0; role < 3; role++)
        assert(!maps[role].references && !threads[role * 2].references && !threads[role * 2 + 1].references);
    threads[0].sched_lock = false; tasks[2].busy = false; maps[1].fail = false;
    processCount = 0;
    for (unsigned attempt = 0; attempt < 4; attempt++) { uiCapture(); native_ui_snapshot(); }
    assert(uiDisplayGeneration == 13 && !native_ui_seen);
    char line[96];
    native_ui_progress_line(0, line, sizeof(line)); assert(strstr(line, "SB absent g=13"));
    native_ui_progress_line(3, line, sizeof(line)); assert(strstr(line, "CH absent g=13"));
    native_ui_progress_line(6, line, sizeof(line)); assert(strstr(line, "LA absent g=13"));
    native_ui_progress_line(9, line, sizeof(line)); assert(!line[0]);
    native_ui_probe_start(); native_ui_probe_start();
    assert(spawnCalls == 1 && !kernelWorker.references);
    puts("PASS: actual SB/chronod/liveactivitiesd selection, inherited-mode priority, coherent 16-frame generations, references and blocked-backend isolation");
}
