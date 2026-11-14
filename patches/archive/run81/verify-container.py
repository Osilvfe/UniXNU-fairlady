from pathlib import Path


DEVICE = Path(__file__).resolve().parents[2]
previous = DEVICE / 'out/run74-analysis/verify-container.py'
source = previous.read_text().replace('run74', 'run81').replace('RUN74', 'RUN81')
source = source.replace('container-error-boot', 'native-services-boot').replace('run73', 'run80')
source = source.replace("analysis = Path(__file__).resolve().parent", "analysis = device / 'out/run81-analysis'")
source = source.replace("assert b'NativeWatchdogCompat\\0' in kernel",
                        "assert b'NativeWatchdogCompat\\0' in kernel\n"
                        "    assert b'Native keystore event-only service\\0' in kernel\n"
                        "    assert b'NativePrelink: required Sandbox policy not registered @%s:%d\\0' in kernel")
exec(compile(source, str(previous), 'exec'))
