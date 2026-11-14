from pathlib import Path
import subprocess
import tempfile


DEVICE = Path(__file__).resolve().parents[2]
source = (DEVICE / 'drivers/Display/FairladyDisplay.cpp').read_text()


def function(name):
    start = source.index('extern "C" void ' + name + '(')
    brace = source.index('{', start)
    depth, end = 1, brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


fixture = '''#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
using IOReturn = int32_t;
enum { kIOReturnSuccess = 0 };
static volatile uint32_t native_legacy_transfer_calls, native_legacy_retirement_calls;
static volatile int32_t native_legacy_transfer_status = -1;
static volatile uint64_t native_legacy_transfer_bytes, native_legacy_frame_pixels;
static volatile uint32_t native_legacy_frame_samples, native_legacy_frame_kind = 2;
static unsigned cancelled, completed;
static void boot_progress_cancel_scanout() { cancelled++; }
static void boot_progress_scanout_complete() { completed++; }
'''
fixture += '\n'.join(function(name) for name in (
    'native_legacy_transfer_observed', 'native_legacy_scanout_line', 'native_legacy_frame_observed'))
fixture += '''
int main() {
    char text[96];
    native_legacy_scanout_line(text, sizeof(text));
    assert(strstr(text, "copy=0/ffffffff") && strstr(text, "sample=?:0"));
    native_legacy_transfer_observed((IOReturn)0xe00002c2U, nullptr, 0);
    assert(cancelled == 1 && completed == 0 && native_legacy_transfer_calls == 1);
    assert(native_legacy_transfer_status == (IOReturn)0xe00002c2U);
    native_legacy_frame_observed(1, 0, 0, 0, 0, 0);
    native_legacy_transfer_observed(0, nullptr, 128);
    native_legacy_scanout_line(text, sizeof(text));
    assert(strstr(text, "copy=2/0") && strstr(text, "sample=B:0 n=1"));
    assert(cancelled == 1 && completed == 1 && native_legacy_transfer_bytes == 128);
    native_legacy_frame_observed(0, 123456789012ULL, 0, 0, 0, 0);
    native_legacy_retirement_calls = 7;
    native_legacy_scanout_line(text, sizeof(text));
    assert(strstr(text, "retire=7") && strstr(text, "sample=S:123456789012 n=2"));
    assert(native_legacy_frame_samples == 2 && native_legacy_frame_kind == 0);
    char guard[3] = {'A', 'B', 'C'};
    native_legacy_scanout_line(guard + 1, 1);
    assert(guard[0] == 'A' && guard[1] == 0 && guard[2] == 'C');
    puts("PASS: actual copy/sample hooks, original errors and bytes, success-only completion, B/S/unknown semantics, 64-bit samples and output bounds");
}
'''
with tempfile.TemporaryDirectory(prefix='fairlady-scanout-hooks-') as temporary:
    temporary = Path(temporary)
    program = temporary / 'observer.cpp'
    program.write_text(fixture)
    executable = temporary / 'observer'
    subprocess.run(['clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined',
                    str(program), '-o', str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
