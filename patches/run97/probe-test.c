static void *capture_worker(void *unused)
{
    (void)unused;
    uiCapture();
    return NULL;
}

int main(void)
{
    assert(UI_PROCESSES == 6 && UI_FRAMES == 16);
    struct map maps[4] = {{0}};
    struct task tasks[4] = {{0}};
    struct saved registers[8] = {{0}};
    struct thread threads[8] = {{0}};
    const char *names[] = {"SpringBoard", "profiled", "cfprefsd", "cfprefsd"};
    const int pids[] = {27, 55, 60, 61};
    for (unsigned role = 0; role < 4; role++) {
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
        processes[role] = (struct proc){names[role], pids[role], false, &threads[role * 2], 1};
    }
    processes[4] = (struct proc){"backboardd", 57, false, &threads[0], 1};
    processes[5] = (struct proc){"cfprefsd_helper", 62, false, &threads[0], 1};
    processCount = 6;
    struct saved original[8]; memcpy(original, registers, sizeof(original));
    for (unsigned group = 0; group < 4; group++) {
        unsigned generation = 1 + 4 * group;
        unsigned preferences = group % 2 ? 3 : 2;
        for (unsigned page = 0; page < 4; page++) {
            uiCapture(); native_ui_snapshot();
            assert(uiDisplayGeneration == generation && native_ui_passes == generation + page && native_ui_seen == 6);
            assert(uiSnapshot[0].pid == 27 && uiSnapshot[2].pid == 55 && uiSnapshot[4].pid == pids[preferences]);
            assert(uiSnapshot[4].uid == (preferences == 2 ? 0U : 501U));
            assert(uiSnapshot[4].pc == registers[preferences * 2].pc);
            assert(uiSnapshot[5].pc == registers[preferences * 2 + 1].pc);
            char line[96], expected[24];
            native_ui_progress_line(3, line, sizeof(line)); assert(strstr(line, "PD p=55"));
            native_ui_progress_line(6, line, sizeof(line));
            assert(strstr(line, preferences == 2 ? "CF p=60 u=0" : "CF p=61 u=501"));
            snprintf(expected, sizeof(expected), "b%u ", page * 4);
            native_ui_progress_line(7, line, sizeof(line)); assert(strstr(line, expected) && strstr(line, "n=16"));
            for (unsigned role = 0; role < 4; role++)
                assert(!maps[role].references && !tasks[role].busy && !threads[role * 2].references && !threads[role * 2 + 1].references);
        }
    }
    assert(!memcmp(original, registers, sizeof(original)) && readCalls == 16 * 108);
    tasks[1].busy = true; maps[2].fail = true;
    uiCapture(); native_ui_snapshot();
    assert(uiDisplayGeneration == 17 && uiSnapshot[2].pid == 55 && !uiSnapshot[2].image);
    assert(uiSnapshot[4].pid == 60 && uiSnapshot[4].image_error);
    tasks[1].busy = false; maps[2].fail = false;
    struct UiProcessState snapshot[UI_PROCESSES]; memcpy(snapshot, uiSnapshot, sizeof(snapshot));
    assert(!pthread_mutex_lock(&gate)); hold = true; entered = false; assert(!pthread_mutex_unlock(&gate));
    pthread_t worker; assert(!pthread_create(&worker, NULL, capture_worker, NULL));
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
    native_ui_snapshot(); assert(uiDisplayGeneration == 17 && native_ui_passes == 18);
    processCount = 0;
    for (unsigned attempt = 0; attempt < 3; attempt++) { uiCapture(); native_ui_snapshot(); }
    assert(uiDisplayGeneration == 21 && !native_ui_seen);
    char line[96]; native_ui_progress_line(3, line, sizeof(line)); assert(strstr(line, "PD absent"));
    native_ui_progress_line(6, line, sizeof(line)); assert(strstr(line, "CF absent"));
    native_ui_probe_start(); native_ui_probe_start(); assert(spawnCalls == 1 && !kernelWorker.references);
    puts("PASS: actual SB/profiled/CF role selection, UID0/501 alternation, coherent pages, truthful failures and nonblocking publication");
}
