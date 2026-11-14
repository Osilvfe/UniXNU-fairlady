from pathlib import Path


DEVICE = Path(__file__).resolve().parents[2]
for name in ('verify-abi.py', 'test-timestamps.py'):
    previous = DEVICE / 'patches/run83' / name
    source = previous.read_text().replace('out/run83', 'out/run84')
    exec(compile(source, str(previous), 'exec'), {'__file__': str(previous)})
