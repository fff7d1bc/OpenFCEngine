#!/usr/bin/env python3
"""Build and run standalone C rule checks without a game installation."""
from argparse import ArgumentParser
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import math
import hashlib
import re
import struct
import subprocess
import sys
import tempfile


TOOLS = Path(__file__).resolve().parent
SRC = TOOLS.parent/'src'


def cases():
    seen = set()
    for line in (TOOLS/'checks.txt').read_text(encoding='ascii').splitlines():
        test, *support = line.split()
        if (not test.endswith('_test.c') or test in seen
                or any(not re.fullmatch(r'[a-z0-9_]+\.c', n) for n in (test, *support))):
            raise ValueError(f'Bad test specification: {line}')
        seen.add(test)
        name = test.removesuffix('_test.c')
        if name == 'rewrite_transfer_rules':
            for trace in (0, 1):
                yield name+f'_{trace}', test, support, [f'-DTEST_TRACE={trace}']
        elif name == 'profile':
            yield name, test, support, ['-DFC_PROFILE_TESTING']
        else:
            yield name, test, support, []


def raster_samples():
    """Exact binary fractions on either side of even and odd half-way cases."""
    data = bytearray()
    for sign in (-1, 1):
        data += struct.pack('=ddd', *([sign*0.0]*3))
        for power in (-210, -40, -3, 0, 7, 24, 31, 48, 177):
            for units in (2**23, 2**23 + 1, 2**23 + 21, 2**24 - 1):
                for part in (0, 1, 2**28-1, 2**28, 2**28+1, 2**29-1):
                    mantissa = sign*(units + part/2**29)
                    data += struct.pack('=ddd', *(math.ldexp(n, power-23) for n in
                                           (mantissa, round(mantissa), math.trunc(mantissa))))
    return data


def synthetic_input(folder):
    """Test the actual loader with invented file contents and separate expected bytes."""
    import startup
    (folder/'win32hle.h').write_text('/* Host doubles are in compiled_boot_test.c. */\n')
    (folder/'boot_data.h').write_bytes(startup.header())
    for name in ('compiled_boot.c', 'rewrite_formatter.h'):
        (folder/name).write_bytes((SRC/name).read_bytes())

    source = bytearray(hashlib.shake_256(b'boot fixture').digest(startup.IMAGE_SIZE))
    expected = bytearray(startup.pause_template())
    for i, (start, n) in enumerate(startup.SOUNDS):
        clip = hashlib.shake_256(bytes([i])).digest(n)
        source[start:start+n] = clip
        expected.extend(clip)
    (folder/'source.dat').write_bytes(source)
    (folder/'expected.dat').write_bytes(expected)
    (folder/'short.dat').write_bytes(source[:startup.SOUNDS[-1][0]])


def mission_records(output, loaders):
    """Only ordinary Cact records can be routed to a setup loader."""
    records = []
    rows = output.splitlines()
    if not rows or rows[-1] != f'scanned {len(rows)-1}':
        raise ValueError('Missing or incomplete mission inventory')
    for row in rows[:-1]:
        kind, record, number, route = row.split()
        expected = loaders.get(int(number), 'catalog') if kind == 'Cact' else 'catalog'
        if (kind not in ('Cact', 'Csac') or route != expected
                or not 0 < int(record) <= 0xffffffff or not 0 <= int(number) <= 255):
            raise ValueError(f'Bad mission record: {row}')
        records.append((kind, int(record), int(number)))
    return records


def mission_index(records, actors, locations):
    """Join authored records to catalog callbacks without guessing what spawned."""
    catalog = {number: (slot, pc, name) for number, slot, pc, name in actors if slot != 'direct'}
    counts = Counter((kind, rid) for kind, rid, *_ in records)
    width = max(24, max(map(len, locations), default=0))
    lines = [f"Type   Record ID  Class    Slot  Callback  {'Entry':<{width}}  Definition"]
    for kind, rid, number in records:
        flag = '*' if counts[kind, rid] > 1 else ' '
        prefix = f'{kind}  {rid:>10}{flag} {number:>5}'
        entry = catalog.get(number)
        if not entry or (kind == 'Csac' and entry[0] == 'setup'):
            lines.append(f'{prefix}       -  no catalog callback')
            continue
        slot, address, name = entry
        lines.append(f'{prefix}  {slot:>6}  {address}  {name:<{width}}  {locations[name][0]}')
    if any(n > 1 for n in counts.values()):
        lines.append('* Repeated record ID of the same type. Each occurrence is shown.')
    lines.append(f'{len(records)} records in file order. Setup loads data. Some actors may never spawn.')
    return '\n'.join(lines)


def actor_index(output, mission=False):
    """Resolve initial callback IDs using this checkout's build inputs."""
    import sources
    registry = sources.entries()
    actors = []
    loaders = {}
    index, marker, inventory = output.partition('\nmission\n')
    if bool(marker) != mission:
        raise ValueError('Unexpected or missing mission inventory')
    rows = index.splitlines()
    if not rows or not re.fullmatch(r'checked \d+ \d+ \d+', rows[-1]):
        raise ValueError('Missing actor counts')
    _, catalog, direct, setup = rows.pop().split()
    for row in rows:
        number, slot, address, *tokens = row.split()
        pc = int(address, 16)
        if pc not in registry:
            raise ValueError(f'Class {number} uses an unknown callback {address}')
        name = 'fc_guest_'+registry[pc][1]
        if slot == 'setup':
            if len(tokens) != 1 or tokens[0] not in (f'FC_ENTRY({name})', f'sub_{pc:08X}'):
                raise ValueError(f'Cact {number} should load via {name}, got {tokens}')
            loaders[int(number)] = tokens[0]
        elif tokens:
            raise ValueError(f'Unexpected loader for class {number}')
        actors.append((int(number), slot, address, name))
    slots = [slot for _, slot, *_ in actors if slot not in ('direct', 'setup')]
    if (slots != list(map(str, range(int(catalog)))) or len(loaders) != int(setup)
            or len(actors) != len(slots) + int(direct) + int(setup)
            or len({n for n, *_ in actors}) != len(actors)):
        raise ValueError('Incomplete or duplicate actor class')

    # All handlers have plain C definitions. Preserve line numbers when
    # skipping comments and literals. A prototype ends in ';' before '{'.
    locations = {name: [] for *_, name in actors}
    if mission:
        records = mission_records(inventory, loaders)
    trivia = re.compile(r"""/\*.*?\*/|//(?:\\\n|[^\n])*|"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'""", re.S)
    definition = re.compile(r'^[ \t]*void\s+(fc_guest_\w+)\s*\(\s*(?:void\s*)?\)\s*\{', re.M)
    for file in sources.windows():
        source = (SRC/file).read_text(encoding='utf-8')
        text = trivia.sub(lambda m: ' ' + '\n' * m[0].count('\n'), source)
        for match in definition.finditer(text):
            if match[1] in locations:
                line = text.count('\n', 0, match.start(1)) + 1
                locations[match[1]].append(f'src/{file}:{line}')
    for name, found in locations.items():
        if len(found) != 1:
            raise ValueError(f'Expected one definition of {name}, found {found}')
    if mission:
        return mission_index(records, actors, locations)
    width = max(24, max(map(len, locations), default=0))
    lines = [f"Class    Slot  Callback  {'Handler':<{width}}  Definition"]
    for number, slot, address, name in sorted(actors):
        lines.append(f'{number:>5}  {slot:>6}  {address}  {name:<{width}}  {locations[name][0]}')
    lines.append('direct = factory request. For linked models see component_links in src/rewrite_compound.c.')
    lines.append('setup = Cact data loader. These entries do not identify live actors.')
    return '\n'.join(lines)


# These tests print decisions from the real rules on invented inputs.
# Keep the walk in reading order even when the compilers run in parallel.
EXAMPLES = {
    'native_strategy_rules_test.c': 'Sky Captain on patrol',
    'native_route_policy_rules_test.c': 'Tank at a four-way junction',
    'rewrite_cadence_rules_test.c': 'Turret between bursts',
    'native_dispatchsvc_rules_test.c': 'Can the turret fire in this direction?',
    'native_lock_rules_test.c': 'Player target selection',
    'native_health_rules_test.c': 'Player starting at 10 health',
    'native_spawns_rules_test.c': 'Enabling a spawn point and servicing requests',
    'rewrite_selector_test.c': 'Who receives a mission command?',
    'native_commands_rules_test.c': 'Changing health on a squad',
    'native_props_rules_test.c': 'A prop changes animation speed',
    'native_schedsvc_rules_test.c': 'Two actors receive the same contact',
    'native_routersvc_rules_test.c': 'Who receives a linked model’s hit?',
    'native_viewsvc_rules_test.c': 'Which terrain corners need a visit?',
    'native_drawpacket_rules_test.c': 'Does blend selector zero turn off blending?',
    'native_streamsvc_rules_test.c': 'Can two identical game states show different pictures?',
    'native_schedule_rules_test.c': 'A mission waiting for three objectives',
}


def run(case, work, cc, mission=None):
    name, test, support, flags = case
    folder = work/name
    folder.mkdir()
    program = folder/'check'
    if test == 'compiled_boot_test.c':
        synthetic_input(folder)
        flags = ['-DFC_INSTALLED_DATA', '-I', folder]
    if test == 'rewrite_selector_test.c':
        # Exercise the actual command adapters with synthetic memory and
        # the same callback declarations as the Windows build.
        import sources
        header = sources.entry_points.named_declarations(sources.entries())
        (folder/'recomp_funcs.h').write_text(header, encoding='ascii')
        flags = ['-fno-strict-aliasing', '-I', folder, '-I', TOOLS.parent/'pcrecomp/runtime/recomp32']
    command = [cc, '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-UNDEBUG',
               *flags, '-I', SRC, SRC/test, *(SRC/c for c in support), '-lm', '-o', program]
    catalog = test == 'rewrite_actor_callbacks_test.c'
    exercise = [program, '--list'] if catalog else [program]
    if mission:
        exercise.append(mission)
    for args, limit in ((command, 60), (exercise, 15)):
        try:
            samples = (raster_samples() if args[0] == program and
                       test == 'native_rasterdispatch_rules_test.c' else b'')
            # A late read error invalidates all provisional records on stdout.
            separate = mission and args[0] == program
            result = subprocess.run(args, cwd=folder, timeout=limit, input=samples,
                                    stdout=subprocess.PIPE, stderr=subprocess.PIPE if separate else subprocess.STDOUT)
        except (OSError, subprocess.TimeoutExpired) as exc:
            return f'{name}: {exc}', ''
        if result.returncode:
            message = result.stderr if separate else result.stdout
            return f'{name}: exit {result.returncode}\n{message.decode(errors="replace")}', ''
    output = result.stdout.decode(errors='replace').strip()
    if catalog:
        try:
            output = actor_index(output, mission is not None)
        except ValueError as exc:
            return f'{name}: {exc}', ''
    if test in EXAMPLES and not output:
        return f'{name}: missing gameplay example', ''
    return '', output


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('--cc', default='cc', help='C11 compiler')
    parser.add_argument('--jobs', '-j', default=4, type=int, choices=range(1, 17))
    show = parser.add_mutually_exclusive_group()
    show.add_argument('--list', action='store_true', help='show matching test names and sources without compiling')
    show.add_argument('--actors', nargs='?', const=True, type=Path, metavar='MISSION',
                      help='list actor handlers or look up records in a compiled PC mission')
    show.add_argument('--examples', action='store_true', help='run and print gameplay decisions on synthetic inputs')
    parser.add_argument('pattern', nargs='?', default='',
                        help='filter checks or examples by part of the test name')
    args = parser.parse_args()
    if args.actors and args.pattern:
        parser.error('The actor index does not take a test pattern')
    mission = None
    if isinstance(args.actors, Path):
        try:
            mission = args.actors.expanduser().resolve(strict=True)
            if not mission.is_file():
                parser.error(f'Expected a mission file: {args.actors}')
        except (OSError, RuntimeError) as exc:
            parser.error(str(exc))
    if args.examples:
        by_file = {case[1]: case for case in cases()}
        selected = [by_file[test] for test in EXAMPLES]
    elif args.actors:
        selected = [case for case in cases() if case[1] == 'rewrite_actor_callbacks_test.c']
    else:
        selected = list(cases())
    if args.pattern:
        selected = [case for case in selected if args.pattern in case[0]]
    if not selected:
        parser.error('No matching examples' if args.examples else 'No matching tests')
    if args.list:
        for name, test, support, _ in selected:
            print(name, *(f'src/{file}' for file in (test, *support)), sep='  ')
        return 0
    passed = 0
    with tempfile.TemporaryDirectory(prefix='openfc-tests-') as tmp:
        with ThreadPoolExecutor(max_workers=args.jobs) as pool:
            results = pool.map(lambda row: run(row, Path(tmp), args.cc, mission), selected)
            for case, (error, output) in zip(selected, results):
                if error:
                    print(error, file=sys.stderr)
                    continue
                passed += 1
                if args.actors:
                    print(output)
                elif args.examples:
                    test = case[1]
                    print(f'{EXAMPLES[test]}  (src/{test})\n{output}\n')
    print(f'{passed}/{len(selected)} standalone checks passed')
    return int(passed != len(selected))


if __name__ == '__main__':
    sys.exit(main())
