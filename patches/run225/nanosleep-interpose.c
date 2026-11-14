#include <dlfcn.h>
#include <errno.h>
#include <stdint.h>
#include <time.h>

/* Rust's `thread::sleep` calls libSystem's nanosleep with the same timespec
 * passed as both the request and the remainder. That shape fails here
 * (SLP r=16, EBUSY) while the same request with no remainder succeeds
 * (SLP m=0, s=0).
 *
 * Run222's `__DATA,__interpose` tuple did not take effect (the probe still
 * measured r=16), so this file now *defines* `nanosleep` in the probe itself:
 * the probe's own references, including those of the Rust standard library
 * linked into it, resolve to this definition at link time. The real
 * implementation is still libSystem's, found with RTLD_NEXT. */

typedef int (*nanosleep_fn)(const struct timespec *, struct timespec *);

static nanosleep_fn real_nanosleep;

__attribute__((constructor)) static void resolve_nanosleep(void)
{
    real_nanosleep = (nanosleep_fn)(uintptr_t)dlsym(RTLD_NEXT, "nanosleep");
}

int nanosleep(const struct timespec *request, struct timespec *remaining)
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
