#define main console_test_main
#include "console.c"
#undef main

int main(void)
{
    enum { WIDTH = 1216, HEIGHT = 2640 };
    uint32_t *pixels = calloc(WIDTH * HEIGHT, sizeof(*pixels));
    assert(pixels);
    boot_args args = {.memSize = 0x20000000,
        .Video = {(uintptr_t)pixels, 1, WIDTH * 4, WIDTH, HEIGHT, 32}};
    early_boot_progress_init(&args);
    _Alignas(16) unsigned char stack[256] = {0};
    uint64_t slide = 0x356a8000, uuid_address = user_crash_cache_base + slide + 88;
    unsigned char uuid[16];
    memcpy(uuid, user_crash_cache_uuid, sizeof(uuid));
    uint64_t *pair = (uint64_t *)(void *)stack;
    pair[0] = (uintptr_t)(stack + 128); pair[1] = 0x18dd9eb00ULL + slide;
    ((uint64_t *)(void *)(stack + 128))[1] = 0x18dd9eba8ULL + slide;
    uint64_t error = 55;
    memcpy(stack + 128 - 0x48, &error, sizeof(error));
    test_regions[0].address = (uintptr_t)stack; test_regions[0].size = sizeof(stack);
    test_regions[1].address = uuid_address; test_regions[1].size = sizeof(uuid); test_regions[1].backing = uuid;
    test_task.task_shared_region_slide = slide;
    arm_saved_state_t saved = {.bits = 64, .sp = (uintptr_t)stack, .fp = (uintptr_t)stack};
    strcpy(test_process_name, "backboardd"); test_process_pid = 56;
    unsigned reads = test_copy_calls, barriers = test_barriers;
    test_interrupts_enabled = 0; boot_progress_container_call(&saved);
    assert(test_copy_calls == reads && !container_call.samples);
    test_interrupts_enabled = 1;
    boot_progress_container_call(&saved);
    assert(container_call.valid && container_call.error == 55 && container_call.matches == 1);
    assert(test_copy_calls == reads + 4 && test_barriers == barriers);
    char line[96];
    ui_progress_line(11, line, sizeof(line));
    assert(strstr(line, "error=55") && strlen(line) <= WIDTH / CELL);
    reads = test_copy_calls;
    boot_progress_container_call(&saved);
    assert(test_copy_calls > reads);
    container_xpc.complete = 1;
    reads = test_copy_calls;
    boot_progress_container_call(&saved);
    assert(test_copy_calls == reads);
    strcpy(test_process_name, "containermanagerd_system"); test_process_pid = 42;
    saved.registers[16] = (uint64_t)-47;
    boot_progress_container_call(&saved);
    assert(container_call.daemon_pid == 42 && container_call.daemon_trap == -47 && test_copy_calls == reads);
    container_call_reset(); uuid[0] ^= 1;
    strcpy(test_process_name, "backboardd"); test_process_pid = 56;
    boot_progress_container_call(&saved);
    assert(!container_call.valid && container_call.read_error == EINVAL);
    container_call_reset(); uuid[0] ^= 1;
    saved.lr = pair[1]; saved.fp = (uintptr_t)(stack + 128);
    boot_progress_container_call(&saved);
    assert(container_call.valid && container_call.error == 55);
    container_call_reset(); saved.fp += 8;
    reads = test_copy_calls; boot_progress_container_call(&saved);
    assert(!container_call.valid && test_copy_calls == reads);
    container_call.samples = CONTAINER_CALL_LIMIT;
    boot_progress_container_call(&saved);
    assert(test_copy_calls == reads);
    container_call_reset(); saved.fp = (uintptr_t)stack; saved.lr = 0;
    memcpy(stack + 128 - 0x48, &(uint64_t){1}, sizeof(uint64_t));
    boot_progress_container_call(&saved);
    assert(!container_call.valid);
    reads = test_copy_calls; panic_state = 1;
    boot_progress_container_call(&saved);
    assert(test_copy_calls == reads);
    free(pixels);
    puts("PASS: bounded syscall-entry stack reads, exact UUID, active original error local, IRQ/PID/budget bounds, daemon observation, no drawing and panic freeze");
    return 0;
}
