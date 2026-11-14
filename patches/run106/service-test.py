from pathlib import Path


DEVICE = Path(__file__).resolve().parents[2]
CURRENT = DEVICE / 'out/current/run106'
source = Path(__file__).with_name('upstream').joinpath('test_closed_boundary.py').read_text()
source = source.replace('#include <cassert>', '#include <cassert>\n#include <cstdint>')
source = source.replace('root = Path(__file__).resolve().parent',
    'root = Path(' + repr(str(CURRENT / 'build/fairlady/keystore')) + ')')
source = source.replace('static unsigned refused, opened, calls;',
    'static unsigned refused, opened, calls, starts;\nextern "C" void native_keyevents_service_started() { ++starts; }')
source = source.replace('size_t length = 512;', 'size_t length = 512; bool shortWrite = false;')
source = source.replace('return n; }\n};\nstruct IOExternalMethodArguments',
    'return shortWrite ? n - 1 : n; }\n};\nstruct IOExternalMethodArguments')
source = source.replace('for (unsigned which : {1u, 2u})', 'for (unsigned which : {1u, 2u, 3u, 4u})')
before = '    assert(client->clientClose() == kIOReturnSuccess'
extra = '''    enabled = false;
    assert(client->externalMethod(7, &a) == kIOReturnNotReady);
    enabled = true;
    for (uint32_t kind : {1u, 7u, 0xffffffffu}) {
        IOUserClient *invalid = client;
        assert(base->newUserClient(nullptr, nullptr, kind, &invalid) == kIOReturnNotReady && !invalid);
    }
    IOMemoryDescriptor shortWrite;
    shortWrite.shortWrite = true;
    IOExternalMethodArguments shortArgs{in, 1, nullptr, 0, nullptr, 0, &shortWrite, 0};
    assert(client->externalMethod(17, &shortArgs) == kIOReturnError && shortArgs.structureOutputDescriptorSize == 0);
    IOExternalMethodArguments missingInput{nullptr, 1, outScalar, 1, nullptr, 0};
    assert(client->externalMethod(7, &missingInput) == kIOReturnBadArgument);
    assert(starts == 1);
'''
assert source.count(before) == 1
source = source.replace(before, extra + before)
source = source.replace('["c++", "-std=c++17",', '["clang++", "-fsanitize=address,undefined", "-g", "-std=c++17",')
namespace = {'__file__': __file__, '__name__': 'run106_actual_service_test'}
exec(compile(source, str(Path(__file__).with_name('upstream') / 'test_closed_boundary.py'), 'exec'), namespace)
