from pathlib import Path


source = Path(__file__).parents[1] / 'run103/native-dispatch-test.py'
namespace = {'__file__': str(source), '__name__': '__main__'}
exec(compile(source.read_text().replace('out/current/run103', 'out/current/run104'), str(source), 'exec'), namespace)
