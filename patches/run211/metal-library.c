#include "MetalLibraryCheck.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#if defined(FAIRLADY_METAL_LIBRARY_HOST)
#include <openssl/sha.h>
typedef SHA256_CTX LibraryHash;
#define library_hash_init SHA256_Init
#define library_hash_update SHA256_Update
#define library_hash_final SHA256_Final
#else
#include <CommonCrypto/CommonDigest.h>
typedef CC_SHA256_CTX LibraryHash;
#define library_hash_init CC_SHA256_Init
#define library_hash_update CC_SHA256_Update
#define library_hash_final CC_SHA256_Final
#endif

int fairlady_metal_library_check(const char *path, uint64_t bytes, const uint8_t expected[32], char message[96])
{
    const int descriptor = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (descriptor < 0) { snprintf(message, 96, "LIB open e=%d", errno); return 1; }
    int failed = 1;
    struct stat attributes;
    LibraryHash hash;
    uint8_t buffer[8192], digest[32], initial[16] = {0};
    uint64_t total = 0;
    if (fstat(descriptor, &attributes)) {
        snprintf(message, 96, "LIB stat e=%d", errno);
    } else if (!S_ISREG(attributes.st_mode) || attributes.st_uid != geteuid() || (attributes.st_mode & 07777) != 0755) {
        snprintf(message, 96, "LIB identity uid=%u mode=%o", (unsigned)attributes.st_uid, (unsigned)attributes.st_mode);
    } else if (attributes.st_size < 32 || (uint64_t)attributes.st_size != bytes) {
        snprintf(message, 96, "LIB size=%llu/%llu", (unsigned long long)attributes.st_size, (unsigned long long)bytes);
    } else if (!library_hash_init(&hash)) {
        snprintf(message, 96, "LIB hash init failed");
    } else {
        while (total < bytes) {
            const size_t wanted = bytes - total < sizeof(buffer) ? (size_t)(bytes - total) : sizeof(buffer);
            const ssize_t count = read(descriptor, buffer, wanted);
            if (count < 0 && errno == EINTR) continue;
            if (count <= 0) { snprintf(message, 96, "LIB read e=%d at=%llu", count < 0 ? errno : 0, (unsigned long long)total); break; }
            if (total < sizeof(initial)) {
                const size_t remaining = sizeof(initial) - (size_t)total;
                memcpy(initial + total, buffer, (size_t)count < remaining ? (size_t)count : remaining);
                if (total + (uint64_t)count >= sizeof(initial)) {
                    uint32_t header[4];
                    memcpy(header, initial, sizeof(header));
                    if (header[0] != 0xfeedfacf || header[1] != 0x100000c || header[2] || header[3] != 6) {
                        snprintf(message, 96, "LIB format magic=%x cpu=%x/%x type=%u", header[0], header[1], header[2], header[3]);
                        break;
                    }
                }
            }
            if (!library_hash_update(&hash, buffer, (unsigned)count)) { snprintf(message, 96, "LIB hash update failed"); break; }
            total += (uint64_t)count;
        }
        if (total == bytes) {
            const ssize_t extra = read(descriptor, buffer, 1);
            if (extra != 0) snprintf(message, 96, "LIB changed during read e=%d", extra < 0 ? errno : 0);
            else if (!library_hash_final(digest, &hash) || memcmp(digest, expected, sizeof(digest)))
                snprintf(message, 96, "LIB hash mismatch");
            else { message[0] = 0; failed = 0; }
        }
    }
    if (close(descriptor) && !failed) { snprintf(message, 96, "LIB close e=%d", errno); failed = 1; }
    return failed;
}

