from pathlib import Path


DEVICE = Path(__file__).resolve().parents[2]
previous = DEVICE / 'patches/run82/verify-services.py'
source = previous.read_text().replace('out/run82', 'out/run83')
source = source.replace("(ANALYSIS / 'userclient-compile-command.json')",
                        "(DEVICE / 'out/run82-analysis/userclient-compile-command.json')")
source = source.replace('out/run83-build/fairlady/xnu-source/iokit/Kernel/IOUserClient.cpp',
                        'out/run82-build/fairlady/xnu-source/iokit/Kernel/IOUserClient.cpp')
exec(compile(source, str(previous), 'exec'), {'__file__': str(previous)})
