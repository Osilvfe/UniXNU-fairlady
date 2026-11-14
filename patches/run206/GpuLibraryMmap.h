#pragma once
#include <stdint.h>
#include <string.h>
#include <sys/errno.h>

struct ucred;
struct fileglob;
int fairlady_gpu_library_mmap_grant(struct ucred *, struct fileglob *, int, int, uint64_t);

static inline int fairlady_gpu_library_mmap_result(const char *policy, int grant, int error,
    int previous, int *maximum)
{
    if (!grant || !policy || strcmp(policy, "Sandbox") || (error != EPERM && error != EACCES)) return error;
    *maximum = previous & grant;
    return 0;
}
