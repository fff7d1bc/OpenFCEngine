"""Shared source lists for the 64-bit desktop players and standalone checks."""
from pathlib import Path
import re

TOOLS = Path(__file__).resolve().parent
ROOT = TOOLS.parent
from startup import require


def names(filename, pattern):
    items = (TOOLS/filename).read_text(encoding='ascii').splitlines()
    # Object names omit the directory. Reject collisions even on a case-sensitive host.
    leaves = {Path(n).name.casefold() for n in items}
    require(items and len(items) == len(leaves) and all(re.fullmatch(pattern, n) for n in items),
            'Invalid input list '+filename)
    return items


MODULE = r'src/(?:[a-z0-9_]+/)*[a-z0-9_]+'


def engine():
    """Common desktop player modules, including platform services, excluding tests."""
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
