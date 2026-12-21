"""Small input lists for the 64-bit Windows player and standalone C checks."""
from hashlib import sha256
from pathlib import Path
import re
import sys

TOOLS = Path(__file__).resolve().parent
ROOT = TOOLS.parent
sys.path.insert(0, str(ROOT/'src'))
import entry_points
from startup import require


def names(filename, pattern):
    items = (TOOLS/filename).read_text(encoding='ascii').splitlines()
    require(items and len(items) == len(set(items)) and all(re.fullmatch(pattern, n) for n in items),
            'Invalid input list '+filename)
    return items


def windows():
    return names('windows.txt', r'[A-Za-z0-9_]+\.c')


def includes():
    return names('includes.txt', r'[A-Za-z0-9_]+\.h')


def runtime():
    return names('runtime.txt', r'(win32hle|recomp32)/[A-Za-z0-9_]+\.[ch]')


# Changing the callback set requires a coordinated
# review of the engine ABI. Reject a partial list before compiling anything.
CALLBACKS = '010b4ad601004ccc1b291e8df5861e32e4fc8b377c79c2b606847f238256d313'


def entries():
    """The address is a stable callback identifier, never an executable offset."""
    table = (TOOLS/'entries.txt').read_text(encoding='ascii')
    rows = entry_points.parse_entries(table)
    require(sha256(table.encode('ascii')).hexdigest() == CALLBACKS, 'Changed callback registry')
    return rows


def adapters():
    """Group small adapters for parallel compilation. One public entry per callback."""
    rows = entries()
    pcs = sorted(rows)
    files = {'recomp_funcs.h': entry_points.named_declarations(rows)}
    by_unit = [[] for _ in range(42)]
    for pc in pcs:
        unit, name = rows[pc]
        by_unit[unit].append((pc, name))
    for unit, names in enumerate(by_unit):
        files[f'recomp_{unit:04d}.c'] = entry_points.unit_source(unit, names)
    files['recomp_dispatch.c'] = entry_points.dispatch(pcs)
    return files


def options(name):
    return entry_points.compiler_options(name)
