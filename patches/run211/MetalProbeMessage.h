#pragma once
#include <stddef.h>
#include <string.h>

static void fairlady_metal_message(char target[96], const char *message)
{
    const char *selected = message ? message : "loader returned no error text";
    const char *limit = NULL;
    const char *attempt = strstr(selected, "tried:");
    const char *reason = attempt ? strchr(attempt, '(') : NULL;
    if (reason) {
        selected = reason + 1;
        unsigned depth = 1;
        for (const char *cursor = selected; *cursor; cursor++) {
            if (*cursor == '(') depth++;
            else if (*cursor == ')' && !--depth) { limit = cursor; break; }
        }
    }
    const char *patterns[] = {"Symbol not found", "symbol not found", "Library not loaded:",
        "code signature", "Reason:"};
    for (unsigned index = 0; index < sizeof(patterns) / sizeof(patterns[0]); index++) {
        const char *found = strstr(selected, patterns[index]);
        if (found && (!limit || found < limit)) { selected = found; break; }
    }
    if (!strncmp(selected, "device: ", 8)) selected += 8;
    memset(target, 0, 96);
    for (size_t index = 0; index < 95 && selected[index] && (!limit || selected + index < limit); index++) {
        const unsigned char value = (unsigned char)selected[index];
        target[index] = value >= 32 && value < 127 ? (char)value : ' ';
    }
}

