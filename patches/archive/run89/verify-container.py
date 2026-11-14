from pathlib import Path


DEVICE = Path(__file__).resolve().parents[2]
previous = DEVICE / 'out/run74-analysis/verify-container.py'
source = previous.read_text().replace('run74', 'run89').replace('RUN74', 'RUN89')
source = source.replace('container-error-boot', 'store-fullscan-boot').replace('run73', 'run88')
source = source.replace('analysis = Path(__file__).resolve().parent', "analysis = device / 'out/run89-analysis'")
exec(compile(source, str(previous), 'exec'), {'__file__': str(previous)})
