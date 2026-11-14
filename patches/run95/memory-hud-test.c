#define main console_test_main
#include "console.c"
#undef main

static void decode_memory_row(char *buffer)
{
    unsigned columns = width / CELL;
    for (unsigned character = 0; character < columns; character++) {
        uint64_t signature = 0;
        for (unsigned vertical = 0; vertical < 12; vertical++)
            for (unsigned horizontal = 0; horizontal < 5; horizontal++) {
                uint32_t pixel = ((uint32_t *)framebuffer)[
                    (LINE + vertical * SCALE) * stride + character * CELL + horizontal * SCALE];
                if (pixel == 0xffffffff)
                    signature |= 1ULL << ((vertical < 6 ? 32 : 0) + (vertical % 6) * 5 + horizontal);
            }
        buffer[character] = '?';
        for (unsigned candidate = 32; candidate <= 126; candidate++)
            if ((font[candidate - 32] & 0x3fffffff3fffffffULL) == signature) {
                buffer[character] = (char)candidate;
                break;
            }
    }
    buffer[columns] = 0;
}

int main(void)
{
    enum { WIDTH = 1216, HEIGHT = 1260 };
    uint32_t *pixels = calloc(WIDTH * HEIGHT, sizeof(uint32_t));
    assert(pixels);
    boot_args args = {.memSize = 4ULL * 1024 * 1024 * 1024,
        .Video = {(uintptr_t)pixels, 1, WIDTH * 4, WIDTH, HEIGHT, 32}};
    early_boot_progress_init(&args);
    mem_size = 3584ULL * 1024 * 1024;
    poll(NULL, NULL);
    char text[128];
    decode_memory_row(text);
    assert(strstr(text, "alive=1 RAM=4096/3584M p=0"));
    mem_size = args.memSize;
    poll(NULL, NULL);
    decode_memory_row(text);
    assert(strstr(text, "alive=2 RAM=4096/4096M p=0"));
    free(pixels);
    puts("PASS: actual renderer shows separate handoff/kernel RAM, not requested constants");
}
