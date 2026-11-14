enum { USER_CRASH_SOURCES = 3 };
static const unsigned char user_crash_cache_uuid[16] = {
    0x8f, 0x97, 0x04, 0x52, 0xc9, 0xe3, 0x3e, 0x88,
    0xb1, 0x14, 0xfe, 0xb1, 0x86, 0x4b, 0xc9, 0xe0
};
static const uint64_t user_crash_cache_base = 0x180000000ULL;
static const uint64_t user_crash_throw_buffer = 0x1dcdd48a8ULL;
static const uint64_t user_crash_sections[USER_CRASH_SOURCES] = {
    0x1dcd6a3a8ULL, 0x1dcdd68a8ULL, 0x1dee72e20ULL
};
static const char *const user_crash_labels[USER_CRASH_SOURCES] = {"FND", "CF", "CXX"};

static const char *user_crash_find(const char *message, const char *needle)
{
    for (size_t offset = 0; message[offset]; offset++) {
        size_t matched = 0;
        while (needle[matched] && message[offset + matched] == needle[matched]) matched++;
        if (!needle[matched]) return message + offset;
    }
    return NULL;
}

static void user_fault_throw_parse(struct UserTrapState *record, const char *message)
{
    record->throw_count = 0;
    while (*message && record->throw_count < 12) {
        if (message[0] != '0' || message[1] != 'x') { message++; continue; }
        message += 2;
        uint64_t address = 0;
        unsigned digits = 0, overflow = 0;
        while (*message) {
            unsigned char character = (unsigned char)*message;
            unsigned digit = character >= '0' && character <= '9' ? character - '0' :
                             character >= 'a' && character <= 'f' ? character - 'a' + 10 :
                             character >= 'A' && character <= 'F' ? character - 'A' + 10 : 16;
            if (digit == 16) break;
            if (digits++ >= 16) overflow = 1;
            address = (address << 4) | digit;
            message++;
        }
        if (digits && !overflow && address && address <= 0x0000ffffffffffffULL &&
            (*message == ' ' || *message == ')' || !*message)) record->throw_frames[record->throw_count++] = address;
    }
}

static void user_fault_crashinfo(struct UserTrapState *record)
{
    record->reason_error = EINVAL;
    if (record->slide > UINT64_MAX - user_crash_sections[USER_CRASH_SOURCES - 1]) return;
    unsigned char uuid[16];
    record->reason_error = copyin((user_addr_t)(user_crash_cache_base + record->slide + 88), uuid, sizeof(uuid));
    if (record->reason_error) return;
    for (unsigned index = 0; index < sizeof(uuid); index++) {
        if (uuid[index] != user_crash_cache_uuid[index]) { record->reason_error = EINVAL; return; }
    }
    char throw_text[512] __attribute__((uninitialized));
    size_t throw_bytes = 0;
    record->throw_error = copyinstr((user_addr_t)(user_crash_throw_buffer + record->slide),
                                  throw_text, sizeof(throw_text), &throw_bytes);
    if (!record->throw_error || record->throw_error == ENAMETOOLONG) {
        throw_text[sizeof(throw_text) - 1] = 0;
        user_fault_throw_parse(record, throw_text);
    }
    unsigned best = 0;
    record->reason_error = ENOENT;
    for (unsigned source = 0; source < USER_CRASH_SOURCES; source++) {
        uint64_t annotation[5] = {0};
        int error = copyin((user_addr_t)(user_crash_sections[source] + record->slide), annotation, sizeof(annotation));
        if (error || annotation[0] != 5) continue;
        for (unsigned index = 0; index < 2; index++) {
            uint64_t address = annotation[index ? 4 : 1];
            if (!address || address > 0x0000ffffffffffffULL - sizeof(record->reason)) continue;
            char message[sizeof(record->reason)] __attribute__((uninitialized));
            size_t copied = 0;
            error = copyinstr((user_addr_t)address, message, sizeof(message), &copied);
            if (error && error != ENAMETOOLONG) continue;
            message[sizeof(message) - 1] = 0;
            for (unsigned offset = 0; message[offset]; offset++) {
                unsigned char value = (unsigned char)message[offset];
                if (value < 32 || value > 126) message[offset] = ' ';
            }
            unsigned rank = user_crash_find(message, "reason:") ? 3 : user_crash_find(message, "exception") ? 2 : message[0] ? 1 : 0;
            if (rank > best) {
                copy_line(record->reason, sizeof(record->reason), message);
                record->reason_source = source; record->reason_error = error; best = rank;
            }
        }
    }
}

static void user_fault_reason_line(const struct UserTrapState *record, unsigned detail, char *buffer, size_t capacity)
{
    if (!capacity) return;
    unsigned columns = width / CELL;
    if (columns >= capacity) columns = (unsigned)capacity - 1;
    if (columns < 16) { buffer[0] = 0; return; }
    const char *message = record->reason;
    const char *reason = user_crash_find(message, "reason:");
    if (reason) {
        message = reason + 7;
        while (*message == ' ') message++;
    }
    unsigned prefix = 11, first = columns - prefix;
    unsigned length = 0;
    while (message[length]) length++;
    const char *label = record->reason_source < USER_CRASH_SOURCES ? user_crash_labels[record->reason_source] : "?";
    if (detail == 2) snprintf(buffer, capacity, "BB why %s %.*s", label, (int)first, message);
    else if (length <= first) snprintf(buffer, capacity, "BB why end e%d", record->reason_error);
    else {
        unsigned remaining = length - first;
        unsigned visible = remaining < columns - 3 ? remaining : columns - 3;
        snprintf(buffer, capacity, "> %.*s%s", (int)visible, message + first, remaining > visible ? "~" : "");
    }
}
