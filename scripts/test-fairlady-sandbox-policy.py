#!/usr/bin/env python3
import argparse
from pathlib import Path
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--source', type=Path, required=True)
    arguments = parser.parse_args()
    source = arguments.source.read_text()
    start = source.index('void\nmac_policy_initmach(void)')
    end = source.index('\n/*', start)
    function = source[start:end]
    assert function.index('load_security_extensions_function();') < function.index('sandbox_registered')
    assert function.index('sandbox_registered') < function.index('mac_late = 1;')
    harness = r'''
#include <assert.h>
#include <stdbool.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned u_int;
enum { MPC_RUNTIME_FLAG_REGISTERED = 1 };
struct mac_policy_ops { void *mpo_policy_syscall; };
struct mac_policy_conf {
    const char *mpc_name;
    unsigned mpc_runtime_flags;
    struct mac_policy_ops *mpc_ops;
};
static struct { unsigned maxindex; struct { struct mac_policy_conf *mpc; } entries[8]; } mac_policy_list;
static int mac_late, load_calls;
static void (*load_security_extensions_function)(void);
static jmp_buf panic_jump;
static char panic_text[128];
static void panic(const char *message) __attribute__((unused));
static void panic(const char *message) { snprintf(panic_text, sizeof(panic_text), "%s", message); longjmp(panic_jump, 1); }
static struct mac_policy_ops ops = {(void *)1};
static struct mac_policy_conf sandbox = {"Sandbox", MPC_RUNTIME_FLAG_REGISTERED, &ops};
static struct mac_policy_conf amfi = {"AMFI", MPC_RUNTIME_FLAG_REGISTERED, &ops};
static void load(void) {
    assert(!mac_late);
    load_calls++;
    mac_policy_list.maxindex = 3;
    mac_policy_list.entries[0].mpc = &amfi;
    mac_policy_list.entries[3].mpc = &sandbox;
}
FUNCTION
static void reset(void) {
    memset(&mac_policy_list, 0, sizeof(mac_policy_list));
    mac_late = 0; load_calls = 0; panic_text[0] = 0;
    load_security_extensions_function = NULL;
}
static void expect_failure(void) __attribute__((unused));
static void expect_failure(void) {
    if (!setjmp(panic_jump)) { mac_policy_initmach(); assert(!"Missing Sandbox incorrectly accepted"); }
    assert(!mac_late && strstr(panic_text, "required Sandbox policy not registered"));
}
int main(void) {
    reset(); load_security_extensions_function = load;
    mac_policy_initmach(); assert(mac_late == 1 && load_calls == 1);
#if defined(XNU_FAIRLADY_REQUIRE_SANDBOX) && XNU_FAIRLADY_REQUIRE_SANDBOX
    reset(); expect_failure();
    reset(); mac_policy_list.entries[0].mpc = &amfi; expect_failure();
    reset(); sandbox.mpc_name = "sandbox"; load_security_extensions_function = load; expect_failure();
    sandbox.mpc_name = "Sandbox";
    reset(); sandbox.mpc_runtime_flags = 0; load_security_extensions_function = load; expect_failure();
    sandbox.mpc_runtime_flags = MPC_RUNTIME_FLAG_REGISTERED;
    reset(); ops.mpo_policy_syscall = NULL; load_security_extensions_function = load; expect_failure();
    ops.mpo_policy_syscall = (void *)1;
    reset(); mac_policy_list.maxindex = 7; mac_policy_list.entries[7].mpc = &sandbox;
    mac_policy_initmach(); assert(mac_late == 1 && !load_calls);
#else
    reset(); mac_policy_initmach(); assert(mac_late == 1 && !load_calls);
#endif
    puts("PASS: actual MAC-init guard, original loader order, registered name/syscall requirements, fail-closed and disabled/default paths");
    return 0;
}
'''.replace('FUNCTION', function)
    with tempfile.TemporaryDirectory(prefix='fairlady-sandbox-policy-') as temporary:
        directory = Path(temporary)
        program = directory / 'test.c'
        program.write_text(harness)
        for option in ([], ['-DXNU_FAIRLADY_REQUIRE_SANDBOX=0'], ['-DXNU_FAIRLADY_REQUIRE_SANDBOX=1']):
            output = directory / ('test-' + str(len(option)) + ('-off' if option and option[0].endswith('0') else ''))
            subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-g',
                            '-fsanitize=address,undefined', *option, str(program), '-o', str(output)], check=True)
            subprocess.run([str(output)], check=True)


if __name__ == '__main__':
    main()
