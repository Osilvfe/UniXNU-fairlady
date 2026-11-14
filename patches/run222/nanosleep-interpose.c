#include <dlfcn.h>
#include <errno.h>
#include <stdint.h>
#include <time.h>

/* Rust's `thread::sleep` calls libSystem's nanosleep with the same timespec
 * passed as both the request and the remainder. That shape fails here
 * (SLP r=16, EBUSY) while the same request with no remainder succeeds
 * (SLP m=0, s=0). Interposing keeps every caller in this process, including
 * the Metal runtime's own threads, sleeping normally. */

typedef int (*nanosleep_fn)(const struct timespec *, struct timespec *);

static nanosleep_fn real_nanosleep;

__attribute__((constructor)) static void resolve_nanosleep(void)
{
    real_nanosleep = (nanosleep_fn)(uintptr_t)dlsym(RTLD_NEXT, "nanosleep");
}

int unixnu_nanosleep(const struct timespec *request, struct timespec *remaining)
{
    if (!real_nanosleep) {
        errno = ENOSYS;
        return -1;
    }
    if (!request) {
        errno = EFAULT;
        return -1;
    }
    const struct timespec wanted = *request;
    const int result = real_nanosleep(&wanted, 0);
    if (!remaining) return result;
    if (result == 0) {
        remaining->tv_sec = 0;
        remaining->tv_nsec = 0;
    } else if (errno == EINTR) {
        /* The remainder is not known without the native path; reporting the
         * full request only makes the caller oversleep, never wake early. */
        *remaining = wanted;
    }
    return result;
}

struct interpose_entry {
    const void *replacement;
    const void *replacee;
};

__attribute__((used, section("__DATA,__interpose")))
static const struct interpose_entry nanosleep_interposers[] = {
    { (const void *)(uintptr_t)unixnu_nanosleep, (const void *)(uintptr_t)nanosleep },
};
