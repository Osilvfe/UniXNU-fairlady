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
    _Alignas(16) uint64_t stack[128] = {0};
    uint64_t words[27] = {0}, dispatch[10] = {0}, reason[2] = {3, 0x110004000ULL};
    char service[40] = "com.apple.containermanagerd";
    char message[256] = "failed at lookup with error 3 - No such process";
    uint64_t slide = 0x3da0000, stack_base = 0x16fc00000ULL;
    unsigned char uuid[16];
    memcpy(uuid, user_crash_cache_uuid, sizeof(uuid));
    test_regions[0].address = stack_base; test_regions[0].size = sizeof(stack); test_regions[0].backing = stack;
    test_regions[1].address = user_crash_cache_base + slide + 88;
    test_regions[1].size = sizeof(uuid); test_regions[1].backing = uuid;
    test_regions[2].address = 0x110000000ULL; test_regions[2].size = sizeof(words); test_regions[2].backing = words;
    test_regions[3].address = 0x110001000ULL; test_regions[3].size = sizeof(dispatch); test_regions[3].backing = dispatch;
    test_regions[4].address = 0x110002000ULL; test_regions[4].size = sizeof(service); test_regions[4].backing = service;
    test_regions[5].address = 0x110003000ULL; test_regions[5].size = sizeof(reason); test_regions[5].backing = reason;
    test_regions[6].address = 0x110004000ULL; test_regions[6].size = sizeof(message); test_regions[6].backing = message;
    words[0] = 0x1e1d397e0ULL + slide; words[8] = 0x123400000002ULL;
    words[9] = 0x4567; words[10] = (unsigned)-2; words[14] = 64ULL << 32;
    words[18] = test_regions[3].address; words[26] = 0x10100;
    dispatch[9] = test_regions[4].address;
    stack[4] = stack_base + 128; stack[5] = 0x18dba5790ULL + slide;
    stack[15] = test_regions[2].address;
    stack[16] = stack_base + 256; stack[17] = 0x1c4c3cc88ULL + slide;
    test_task.task_shared_region_slide = slide;
    arm_saved_state_t saved = {.bits = 64, .sp = stack_base, .fp = stack_base + 32};
    strcpy(test_process_name, "backboardd"); test_process_pid = 56;
    unsigned barriers = test_barriers;
    boot_progress_container_call(&saved);
    assert(container_xpc.valid && !container_xpc.complete && !container_xpc.cancel);
    assert(container_xpc.source == 1 && container_xpc.state == 2 && container_xpc.receive == 0x1234);
    assert(container_xpc.send == 0x4567 && container_xpc.peer == 64 && container_xpc.target_uid == (unsigned)-2);
    assert(container_xpc.flags == 0x101 && test_barriers == barriers);
    char line[96];
    ui_progress_line(5, line, sizeof(line)); assert(strstr(line, "status=NA"));
    words[11] = test_regions[5].address;
    container_call.valid = 1;
    boot_progress_container_call(&saved);
    assert(container_xpc.complete && container_xpc.cancel == 3 && !strcmp(container_xpc.reason, message));
    for (unsigned index = 3; index < 9; index++) {
        ui_progress_line(index, line, sizeof(line));
        assert(strlen(line) <= WIDTH / CELL);
    }
    unsigned reads = test_copy_calls;
    boot_progress_container_call(&saved); assert(test_copy_calls == reads);
    container_call_reset();
    stack[14] = 1102; stack[17] = 0x1d1bef2bcULL + slide;
    boot_progress_container_call(&saved);
    assert(container_xpc.complete && container_xpc.source == 2 && container_xpc.status == 1102);
    container_call_reset();
    stack[14] = test_regions[2].address; stack[15] = 0x10000003;
    stack[17] = 0x1d1bf0008ULL + slide;
    boot_progress_container_call(&saved);
    assert(container_xpc.complete && container_xpc.source == 3 && container_xpc.status == 0x10000003);
    container_call_reset();
    stack[15] = test_regions[2].address; stack[17] = 0x1c4c3cc88ULL + slide;
    uuid[0] ^= 1;
    boot_progress_container_call(&saved);
    assert(!container_xpc.valid && container_xpc.read_error == EINVAL);
    uuid[0] ^= 1; container_call_reset();
    words[0] ^= 0x100;
    boot_progress_container_call(&saved); assert(!container_xpc.valid);
    words[0] ^= 0x100; container_call_reset(); words[3] = 1;
    boot_progress_container_call(&saved); assert(!container_xpc.valid);
    words[3] = 0; container_call_reset(); strcpy(service, "unrelated.service");
    boot_progress_container_call(&saved); assert(!container_xpc.valid);
    strcpy(service, "com.apple.containermanagerd.system"); container_call_reset();
    reason[1] = 0x8000000000ULL;
    boot_progress_container_call(&saved);
    assert(container_xpc.valid && !container_xpc.complete && container_xpc.reason_error == EINVAL);
    reason[1] = test_regions[6].address; container_call_reset();
    memset(message, 'x', sizeof(message));
    boot_progress_container_call(&saved);
    assert(container_xpc.complete && container_xpc.reason_error == ENAMETOOLONG);
    ui_progress_line(8, line, sizeof(line)); assert(strlen(line) <= WIDTH / CELL && strchr(line, '~'));
    container_call_reset();
    strcpy(message, "failure\nnew line\001");
    boot_progress_container_call(&saved); assert(!strcmp(container_xpc.reason, "failure new line "));
    container_call_reset();
    stack[15] = 0xfffffff007000000ULL;
    boot_progress_container_call(&saved); assert(!container_xpc.valid && container_xpc.read_error == EINVAL);
    container_call_reset();
    reads = test_copy_calls;
    container_xpc_capture(stack_base + 128, stack_base, slide + 0x1c4c3cc8cULL, slide);
    container_xpc_capture(stack_base + 136, stack_base, slide + 0x1c4c3cc88ULL, slide);
    container_xpc_capture(stack_base, stack_base, slide + 0x1c4c3cc88ULL, slide);
    assert(test_copy_calls == reads && !container_xpc.matches);
    strcpy(test_process_name, "unrelated"); boot_progress_container_call(&saved); assert(test_copy_calls == reads);
    strcpy(test_process_name, "backboardd"); test_interrupts_enabled = 0;
    boot_progress_container_call(&saved); assert(test_copy_calls == reads);
    test_interrupts_enabled = 1; panic_state = 1;
    boot_progress_container_call(&saved); assert(test_copy_calls == reads);
    free(pixels);
    puts("PASS: actual active-frame connection/cancel slots, exact UUID and type/name guards, live reason updates after MCM error, bounded text, PID/IRQ/panic gates, no drawing");
    return 0;
}
