from pathlib import Path
import subprocess
import tempfile


DEVICE = Path(__file__).resolve().parents[2]
source = (DEVICE / 'out/run69-build/fairlady/tree/.cache/xnu-work/iokit/Kernel/IOUserClient.cpp').read_text()
start = source.index('static bool\nnative_sandbox_grant(')
function = source[start:source.index('\n}\n', start) + 3]
assert '!native_sandbox_grant(service) && mac_iokit_check_open_service' in source
assert '!native_sandbox_grant(service)\n\t\t\t    && 0 != mac_iokit_check_open' in source
assert '&& !native_sandbox_grant(service)\n\t\t\t    && gIOUCFilterCallbacks' in source
program = r'''
#include <cassert>
#include <cstdio>
#include <cstring>
class OSObject { public: virtual ~OSObject() = default; };
class OSString : public OSObject {
    const char *text;
public:
    explicit OSString(const char *value) : text(value) {}
    const char *getCStringNoCopy() const { return text; }
};
#define OSDynamicCast(type, value) dynamic_cast<type *>(value)
class IOService {
public:
    OSObject *property = nullptr;
    OSObject *getProperty(const char *key) {
        assert(!strcmp(key, "NativeSandboxGrantProcess")); return property;
    }
};
static const char *current_name;
extern "C" void proc_selfname(char *name, int size) { snprintf(name, size, "%s", current_name); }
FUNCTION
int main() {
    IOService compatibility, unrelated;
    OSString grant("watchdogd");
    current_name = "watchdogd";
    assert(!native_sandbox_grant(&compatibility));
    compatibility.property = &grant;
    assert(native_sandbox_grant(&compatibility));
    assert(!native_sandbox_grant(&unrelated));
    for (const char *name : {"watchdog", "watchdogd_helper", "Watchdogd", "backboardd", "SpringBoard", ""}) {
        current_name = name; assert(!native_sandbox_grant(&compatibility));
    }
    OSObject wrong_type;
    compatibility.property = &wrong_type; current_name = "watchdogd";
    assert(!native_sandbox_grant(&compatibility));
    puts("PASS: actual upstream native grant resolver, exact watchdogd/service scope and non-string rejection");
}
'''.replace('FUNCTION', function).replace('#include <cstdio>', '#include <cstdio>\n#include <initializer_list>')
with tempfile.TemporaryDirectory(prefix='fairlady-native-grant-') as temporary:
    directory = Path(temporary)
    test = directory / 'grant.cpp'
    test.write_text(program)
    executable = directory / 'grant'
    subprocess.run(['c++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-g',
                    '-fsanitize=address,undefined', str(test), '-o', str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
