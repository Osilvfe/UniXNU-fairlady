#define _XOPEN_SOURCE 600
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <string.h>
#include <ucontext.h>
#include <unistd.h>

#ifndef O_NOFOLLOW
#define O_NOFOLLOW 0x100
#endif

/* Last stage the probe reported, updated before every report write so a fatal
 * signal handler can say where the process was when it died. */
volatile unsigned fgpuStage;

static char crashStack[64 * 1024] __attribute__((aligned(16)));

struct Writer { char *cursor; char *end; };

static void put(struct Writer *writer, const char *text)
{
    while (*text && writer->cursor < writer->end) *writer->cursor++ = *text++;
}

static void putHex(struct Writer *writer, uint64_t value)
{
    static const char digits[] = "0123456789abcdef";
    for (unsigned index = 0; index < 8; index++)
        if (writer->cursor < writer->end) *writer->cursor++ = digits[(value >> ((7 - index) * 4)) & 15];
}

static void crashHandler(int signal, siginfo_t *info, void *context)
{
    uint64_t pc = 0, lr = 0, sp = 0, fp = 0;
    if (context) {
        const ucontext_t *state = (const ucontext_t *)context;
        pc = state->uc_mcontext->__ss.__pc;
        lr = state->uc_mcontext->__ss.__lr;
        sp = state->uc_mcontext->__ss.__sp;
        fp = state->uc_mcontext->__ss.__fp;
    }
    char message[96];
    memset(message, 0, sizeof(message));
    struct Writer writer = {message, message + sizeof(message) - 1};
    put(&writer, "CRASH s="); putHex(&writer, (uint64_t)signal);
    put(&writer, "/"); putHex(&writer, (uint64_t)(info ? info->si_code : 0));
    put(&writer, " m="); putHex(&writer, fgpuStage);
    put(&writer, " pc="); putHex(&writer, pc);
    put(&writer, " lr="); putHex(&writer, lr);
    put(&writer, " sp="); putHex(&writer, sp);
    put(&writer, " fp="); putHex(&writer, fp);
    const int descriptor = open("/private/var/ngpu/metal-error.txt", O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0600);
    if (descriptor >= 0) {
        if (write(descriptor, message, sizeof(message)) != (ssize_t)sizeof(message)) { }
        close(descriptor);
    }
    _exit(128 + signal);
}

void fairlady_install_crash_handler(void)
{
    stack_t stack;
    memset(&stack, 0, sizeof(stack));
    stack.ss_sp = crashStack;
    stack.ss_size = sizeof(crashStack);
    sigaltstack(&stack, 0);
    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_sigaction = crashHandler;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigemptyset(&action.sa_mask);
    const int signals[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT, SIGTRAP};
    for (unsigned index = 0; index < sizeof(signals) / sizeof(signals[0]); index++)
        sigaction(signals[index], &action, 0);
}
