import json
from functools import lru_cache
from pathlib import Path
import re


DEVICE = Path(__file__).resolve().parents[1]
LAYOUT = DEVICE / 'archive/maintenance/layout.json'


@lru_cache(maxsize=4)
def relocation_rules(path, modified):
    moves = json.loads(path.read_text())['moves']
    aliases = dict(moves)
    for original, destination in moves.items():
        try:
            aliases[str(Path(original).relative_to(DEVICE))] = str(Path(destination).relative_to(DEVICE))
        except ValueError:
            continue
    pattern = re.compile('(?:' + '|'.join(re.escape(name) for name in sorted(aliases, key=len, reverse=True)) +
                         r''')(?=$|[/\s'":,])''')
    return pattern, aliases


def relocate(value):
    if isinstance(value, list):
        return [relocate(entry) for entry in value]
    if isinstance(value, dict):
        return {key: relocate(entry) for key, entry in value.items()}
    if not isinstance(value, str) or not LAYOUT.exists():
        return value
    pattern, aliases = relocation_rules(LAYOUT, LAYOUT.stat().st_mtime_ns)
    return pattern.sub(lambda match: aliases[match[0]], value)


def resolve_path(value):
    path = Path(value)
    return Path(relocate(str(path if path.is_absolute() else DEVICE / path)))


def load_json(path):
    return relocate(json.loads(resolve_path(path).read_text()))
