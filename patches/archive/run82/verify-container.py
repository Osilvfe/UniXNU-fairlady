from pathlib import Path


DEVICE = Path(__file__).resolve().parents[2]
previous = DEVICE / 'patches/run81/verify-container.py'
source = previous.read_text().replace('run81', 'run82').replace('RUN81', 'RUN82')
source = source.replace('native-services-boot', 'display-wire-boot').replace('run80', 'run81')
exec(compile(source, str(previous), 'exec'), {'__file__': str(previous)})
