#define main console_test_main
#include "console.c"
#undef main

int main(void)
{
    struct UserTrapState record = {0};
    user_fault_throw_parse(&record, "(0x186eec000 0x1ABCDEF00 0x10007fd20 )");
    assert(record.throw_count == 3 && record.throw_frames[0] == 0x186eec000ULL);
    assert(record.throw_frames[1] == 0x1abcdef00ULL && record.throw_frames[2] == 0x10007fd20ULL);
    user_fault_throw_parse(&record, "(0x 0x0 0x10000000000000000 0x1000000000000 0x123z 0x1234)");
    assert(record.throw_count == 1 && record.throw_frames[0] == 0x1234);
    char trace[] = "(0x186eec000 0x1948ee000 0x187110000 0x10002abcd 0x10007fd20 0x100080000 "
                   "0x1948ee111 0x1948ee222 0x1948ee333 0x1948ee444 0x1948ee555 0x1948ee666 0x1234)";
    unsigned char uuid[16];
    memcpy(uuid, user_crash_cache_uuid, sizeof(uuid));
    memset(test_regions, 0, sizeof(test_regions));
    uint64_t slide = 0x122b4000;
    test_regions[0].address = user_crash_cache_base + slide + 88;
    test_regions[0].size = sizeof(uuid); test_regions[0].backing = uuid;
    test_regions[1].address = user_crash_throw_buffer + slide;
    test_regions[1].size = sizeof(trace); test_regions[1].backing = trace;
    record = (struct UserTrapState){.slide = slide};
    user_fault_crashinfo(&record);
    assert(!record.throw_error && record.throw_count == 12);
    assert(record.throw_frames[11] == 0x1948ee666ULL);
    ui_faults[0] = record; ui_faults[0].valid = 1;
    width = 1216;
    char line[96];
    for (unsigned detail = 0; detail < 4; detail++) {
        user_fault_line(detail + 4, line, sizeof(line));
        assert(strlen(line) <= width / CELL && strstr(line, detail ? "t" : "BB throw"));
    }
    unsigned reads = test_copy_calls;
    uuid[0] ^= 1;
    record = (struct UserTrapState){.slide = slide};
    user_fault_crashinfo(&record);
    assert(!record.throw_count && test_copy_calls == reads + 1);
    puts("PASS: original fixed throw-stack buffer, UUID gate, bounded pointer parsing and four-row layout");
    return 0;
}
