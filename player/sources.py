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
# The same explicit list drives CMake, offline checks and source exports.
RUST = tuple((TOOLS/'rust.txt').read_text(encoding='ascii').splitlines())


def rust_inputs():
    """Keep the crate closed over the declared sources, including nested modules."""
    require(RUST[:3] == ('rust/Cargo.toml', 'rust/Cargo.lock', 'rust/src/lib.rs')
            and len(RUST) == len(set(RUST)) and RUST[3:] == tuple(sorted(RUST[3:]))
            and all(re.fullmatch(r'rust/src/(?:[a-z0-9_]+/)*[a-z0-9_]+\.rs', name)
                    for name in RUST[2:]), 'Invalid Rust input list')
    # Cargo puts local test artifacts in rust/target. Never walk that
    # directory or accept a symlink to it as part of the crate.
    crate = ROOT/'rust'
    require(not crate.is_symlink() and not (crate/'src').is_symlink(), 'Linked Rust inputs')
    files = {path.relative_to(ROOT).as_posix() for path in crate.iterdir()
             if path.is_symlink() or path.name not in ('src', 'target') or not path.is_dir()}
    files.update(path.relative_to(ROOT).as_posix() for path in (crate/'src').rglob('*')
                 if path.is_symlink() or not path.is_dir())
    require(files == set(RUST), 'Unexpected or missing Rust inputs '+str(sorted(files ^ set(RUST))))
    return RUST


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


def test_headers():
    """Only native test executables may include the old C call shapes."""
    headers = names('test_headers.txt', r'tests/(?:[a-z0-9_]+/)*[a-z0-9_]+\.h')
    require(not any(h.startswith(('tests/fixtures/', 'tests/lab/')) for h in headers),
            'Private fixture in desktop inputs')
    require({Path(n).name.casefold() for n in headers}.isdisjoint(
            Path(n).name.casefold() for n in includes()), 'Ambiguous engine and test header')
    return headers


def checks():
    """Keep test IDs unique and support files in their declared link order."""
    modules = set(engine()) | set(RUST[2:]) | {'tests/game_memory.c'}
    seen = set()
    lines = (TOOLS/'checks.txt').read_text(encoding='ascii').splitlines()
    require(lines, 'Empty checks.txt')
    for line in lines:
        test, *support = line.split(' ')
        leaf = Path(test).name.casefold()
        require(re.fullmatch(r'tests/(?:[a-z0-9_]+/)*[a-z0-9_]+_test\.c', test)
                and leaf not in seen and len(support) == len(set(support))
                and ('tests/game_memory.c' not in support or 'rust/src/records/storage.rs' in support)
                and set(support) <= modules, 'Invalid test specification '+line)
        seen.add(leaf)
        yield test, support
