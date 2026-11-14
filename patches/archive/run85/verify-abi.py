from pathlib import Path


DEVICE = Path(__file__).resolve().parents[2]
previous = DEVICE / 'patches/run84/verify-abi.py'
source = previous.read_text().replace('out/run84', 'out/run85')
exec(compile(source, str(previous), 'exec'), {'__file__': str(previous)})
