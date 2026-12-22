"""Shared source lists for the 64-bit desktop players and standalone checks."""
from hashlib import sha256
from pathlib import Path
import re
import sys

TOOLS = Path(__file__).resolve().parent
ROOT = TOOLS.parent
sys.path.insert(0, str(ROOT/'tools'))
import entry_points
from startup import require


def names(filename, pattern):
    items = (TOOLS/filename).read_text(encoding='ascii').splitlines()
    # Object names omit the directory. Reject collisions even on a case-sensitive host.
    leaves = {Path(n).name.casefold() for n in items}
    require(items and len(items) == len(leaves) and all(re.fullmatch(pattern, n) for n in items),
            'Invalid input list '+filename)
    return items


# Engine and test paths are relative to the checkout. The runtime list
# is relative to the separate runtime tree in vendor/pcrecomp.
MODULE = r'src/(?:[a-z0-9_]+/)*[a-z0-9_]+'


def engine():
    """Common desktop player modules, excluding platform services and tests."""
    files = names('engine.txt', MODULE + r'\.c')
    require(not any(n.endswith('_test.c') for n in files), 'Test in engine source list')
    return files


def includes():
    files = names('includes.txt', MODULE + r'\.h|vendor/pl_mpeg/pl_mpeg\.h')
    require(all(Path(p).name != 'pl_mpeg.h' or p == 'vendor/pl_mpeg/pl_mpeg.h' for p in files),
            'Unexpected MPEG decoder path')
    return files


def checks():
    """Keep test IDs unique and support files in their declared link order."""
    modules = set(engine())
    seen = set()
    lines = (TOOLS/'checks.txt').read_text(encoding='ascii').splitlines()
    require(lines, 'Empty checks.txt')
    for line in lines:
        test, *support = line.split(' ')
        leaf = Path(test).name.casefold()
        require(re.fullmatch(r'tests/(?:[a-z0-9_]+/)*[a-z0-9_]+_test\.c', test)
                and leaf not in seen and len(support) == len(set(support))
                and set(support) <= modules, 'Invalid test specification '+line)
        seen.add(leaf)
        yield test, support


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
