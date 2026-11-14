from pathlib import Path


DEVICE = Path(__file__).resolve().parents[2]
previous = DEVICE / 'patches/run85/verify-abi.py'
source = previous.read_text().replace('out/run85', 'out/run89')
exec(compile(source, str(previous), 'exec'), {'__file__': str(previous)})
