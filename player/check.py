#!/usr/bin/env python3
"""Build and run standalone C rule checks without a game installation."""
from argparse import ArgumentParser
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import math
import hashlib
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile

import rust_tools
import sources
from sources import ROOT


def host_cargo(work, action):
    """Use only the installed native SDK, even for checks of a cross-build."""
    sources.rust_inputs()
    for header in sources.test_headers():
        path = sources.ROOT/header
        if not path.is_file() or path.is_symlink():
            raise ValueError(f'Missing or linked fixture header {header}')
    cargo = os.environ.get('OPENFC_CHECK_CARGO') or shutil.which('cargo')
    rustc = os.environ.get('OPENFC_CHECK_RUSTC') or shutil.which('rustc')
    cargo, rustc = rust_tools.installed(cargo, rustc)
    env = {k: v for k, v in os.environ.items() if not k.startswith(('CARGO_', 'RUSTC_', 'RUSTFLAGS'))}
    env.update(CARGO_HOME=str(work/'home'), CARGO_NET_OFFLINE='true', RUSTC=rustc,
               CARGO_ENCODED_RUSTFLAGS=f'--remap-path-prefix={ROOT}=/source')
    version = subprocess.check_output([rustc, '-vV'], cwd=work, text=True, timeout=15, env=env)
    host = re.search(r'^host: (\S+)$', version, re.M)
    if not host:
        raise ValueError('Missing Rust host target')
    command = [cargo, action, '--manifest-path', ROOT/'rust/Cargo.toml', '--target', host[1],
               '--target-dir', work/'target', '--locked', '--offline']
    if action == 'test':
        command.append('--lib')
    else:
        command.extend(['--release', '--features', 'module-tests', '--', f'--emit=obj={work}/player.o'])
    subprocess.run(command, cwd=work, env=env, check=True, timeout=120)


def host_provider(work):
    """Share one native player across standalone tests. Never link Cargo's full staticlib."""
    archive = os.environ.get('OPENFC_CHECK_ARCHIVE')
    if archive:
        path = Path(archive)
        if not path.is_absolute() or not path.is_file():
            raise ValueError('Missing native Rust archive '+archive)
        return path
    host_cargo(work, 'rustc')
    return work/'player.o'


def cases():
    for test, support in sources.checks():
        name = Path(test).name.removesuffix('_test.c')
        if name == 'profile':
            yield name, test, support, ['-DFC_PROFILE_TESTING']
        elif name == 'mission_tick':
            yield name, test, support, []
            yield 'mission_tick_script', test, support, ['-DFC_TEST_MISSION_SCRIPT']
        elif name == 'wide_draw':
            # Run identical cameras with the desktop producer and the
            # general snapshot. Verify the entire world after each pass.
            flags = ['-DFC_DESKTOP_PLAYER', '-DFC_TEST_RECORDS']
            yield name, test, support, flags
            yield 'wide_draw_full', test, support, [*flags, '-DFC_FULL_RESTORE']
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

    source = bytearray(hashlib.shake_256(b'boot fixture').digest(startup.IMAGE_SIZE))
    expected = bytearray()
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


def rust_code(path):
    """Ignore comments and strings without changing definition line numbers."""
    source = path.read_text(encoding='utf-8')
    return re.sub(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\])*"',
                  lambda m: '"C"' if m[0] == '"C"' else ' ' + '\n' * m[0].count('\n'), source, flags=re.S)


def actor_receivers(dispatch, catalog):
    """Pair each fixture's handler ID with the Rust destination used in play."""
    routes = {}
    for branch, receiver in re.findall(
            r'^\s*(handler::\w+(?:\s*\|\s*handler::\w+)*)\s*=>\s*(\w+::\w+)\s*\(', dispatch, re.M):
        for kind in re.findall(r'handler::(\w+)', branch):
            if kind in routes:
                raise ValueError(f'Duplicate actor route {kind}')
            routes[kind] = receiver
    expected = [kind.removeprefix('FC_ACTOR_') for _, kind, _ in catalog]
    if set(expected) != routes.keys():
        raise ValueError(f'Unmatched actor routes {sorted(set(expected) ^ routes.keys())}')
    receivers = [routes[kind] for kind in expected]
    # The projectile group shares a receiver. Every other entry has its own.
    bindings = {}
    for (_, _, fixture), receiver in zip(catalog, receivers):
        if bindings.setdefault(fixture, receiver) != receiver:
            raise ValueError(f'Inconsistent receiver for {fixture}')
    if len(set(receivers)) != len(bindings):
        raise ValueError('Unexpected shared actor receiver')
    return receivers


def actor_index(output, mission=False):
    """Resolve initial callback IDs using this checkout's build inputs."""
    routes = (sources.ROOT/'rust/src/catalogue/setup.rs').read_text(encoding='ascii')
    setup_routes = {}
    for classes, name in re.findall(r'^\s*(\d+(?:\s*\|\s*\d+)*)\s*=>\s*(fc_load_\w+)\(', routes, re.M):
        for number in map(int, classes.split('|')):
            if number in setup_routes:
                raise ValueError(f'Duplicate setup class {number}')
            setup_routes[number] = name
    table = (sources.ROOT/'tests/gameplay/actors/actor_catalog.h').read_text(encoding='ascii')
    catalog = re.findall(r'^\s*([XP])\((FC_ACTOR_\w+),(fc_\w+)\)', table, re.M)
    handlers = [fn for _, _, fn in catalog]
    individual = [fn for call, _, fn in catalog if call == 'X']
    shared = [(kind, fn) for call, kind, fn in catalog if call == 'P']
    if (len(set(individual)) != len(individual) or 'fc_projectile_method' in individual or
            shared != [('FC_ACTOR_'+kind, 'fc_projectile_method') for kind in ('SHOT', 'SPLIT', 'MINE')]):
        raise ValueError('Missing or duplicate actor handlers')
    receivers = actor_receivers(rust_code(sources.ROOT/'rust/src/actors_ffi/delivery.rs'), catalog)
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
        if slot == 'setup':
            name = setup_routes.get(int(number))
            if pc != int(number) or not name or tokens != [name]:
                raise ValueError(f'Cact {number} should load via {name}, got {address} {tokens}')
            loaders[int(number)] = tokens[0]
        else:
            if not 1 <= pc <= len(handlers) or tokens != [handlers[pc-1]]:
                raise ValueError(f'Class {number} uses an unknown handler {address} {tokens}')
            name = receivers[pc-1]
        actors.append((int(number), slot, address, name))
    slots = [slot for _, slot, *_ in actors if slot not in ('direct', 'setup')]
    if (slots != list(map(str, range(int(catalog)))) or len(loaders) != int(setup)
            or len(actors) != len(slots) + int(direct) + int(setup)
            or len({n for n, *_ in actors}) != len(actors)):
        raise ValueError('Incomplete or duplicate actor class')

    # Actor receivers can share a function name across modules. Setup
    # loaders have unique names. Never point either at a test double.
    locations = {name: [] for *_, name in actors}
    if mission:
        records = mission_records(inventory, loaders)
    receiver = re.compile(
        r'^[ \t]*(?:pub(?:\(\w+\))?\s+)?(?:unsafe\s+)?(?:extern\s+"C"\s+)?'
        r'fn\s+(\w+)\s*\([^;{}]*\)\s*->\s*(?:u32|bool)\s*\{', re.M)
    for file in sources.RUST[2:]:
        if '/module_tests/' in file or file.endswith(('/module_tests.rs', '/tests.rs')):
            continue
        text = rust_code(ROOT/file)
        prefix = Path(file).stem + '::' if Path(file).parent == Path('rust/src/actors_ffi') else ''
        for match in receiver.finditer(text):
            name = prefix + match[1]
            if name in locations:
                line = text.count('\n', 0, match.start(1)) + 1
                locations[name].append(f'{file}:{line}')
    for name, found in locations.items():
        if len(found) != 1:
            raise ValueError(f'Expected one definition of {name}, found {found}')
    if mission:
        return mission_index(records, actors, locations)
    width = max(24, max(map(len, locations), default=0))
    lines = [f"Class    Slot  Callback  {'Handler':<{width}}  Definition"]
    for number, slot, address, name in sorted(actors):
        lines.append(f'{number:>5}  {slot:>6}  {address}  {name:<{width}}  {locations[name][0]}')
    lines.append('direct = factory request. For linked models see build_base in rust/src/actors/component.rs.')
    lines.append('setup = Cact data loader. These entries do not identify live actors.')
    return '\n'.join(lines)


# These tests print decisions from the real rules on invented inputs.
# Keep the walk in reading order even when the compilers run in parallel.
EXAMPLES = {
    'actor_fire': 'Can the turret fire in this direction?',
    'rewrite_flight_strategy': 'How ordinary aircraft and Sky Captain choose a destination',
    'rewrite_flight_motion': 'From a flight command to the next position',
    'native_route_policy_rules': 'When does a tank plan its turn?',
    'rewrite_route_policy': 'From a tank’s exit choice to its next turn',
    'rewrite_cadence_rules': 'Turret between bursts',
    'rewrite_turret': 'Which target does a turret face after a callback?',
    'rewrite_prison_turret': 'From a region crossing to the last turret and a mission countdown',
    'native_lock_rules': 'Player target selection',
    'damage': 'Player starting at 10 health',
    'native_spawns_rules': 'Enabling a spawn point and servicing requests',
    'rewrite_paid_order': 'From a Dreadnought payment to an actor on the roster',
    'rewrite_selector': 'Who receives a mission command?',
    'native_commands_rules': 'Changing health on a squad',
    'native_props_rules': 'A prop changes animation speed',
    'native_schedsvc_rules': 'Two actors receive the same contact',
    'native_routersvc_rules': 'Who receives a linked model’s hit?',
    'native_viewsvc_rules': 'Which terrain corners need a visit?',
    'native_drawpacket_rules': 'Does blend selector zero turn off blending?',
    'scene_data': 'Which camera keeps the wall in front?',
    'native_streamsvc_rules': 'Can two identical game states show different pictures?',
    'native_schedule_rules': 'A mission waiting for three objectives',
}


def run(case, work, cc, mission=None, provider=None):
    name, test, support, flags = case
    folder = work/name
    folder.mkdir()
    program = folder/'check'
    if name == 'compiled_boot':
        synthetic_input(folder)
    # Some actor fixtures exercise a subset of a production file. Leave
    # unrelated systems out of the link, as in the actual player.
    rust = any(path.endswith('.rs') for path in support)
    if rust or name in ('rewrite_paid_order','rewrite_prison_turret','capture_scores'):
        discard = (['-Wl,-dead_strip'] if sys.platform == 'darwin' else
                   ['-ffunction-sections', '-fdata-sections', '-Wl,--gc-sections'])
        flags = [*flags, *discard]
    inputs = [ROOT/path for path in support if path.endswith('.c')]
    if rust:
        inputs.append(provider)
    # Keep C caller traps separate from the real providers in the
    # shared Rust archive. Never weaken or replace a shipping symbol.
    traps = {
        'effect_tick': ('update_sprites', 'update_ribbons'),
        'effect_update': ('remove_sprite',),
        'vehicle_contact': ('shake_view',),
        'rewrite_turret': ('find_target', 'target_distance', 'fire_actor_weapon', 'random_primary'),
        'aircraft_methods': ('init_cadence',),
        'breakup': ('random_primary',),
        'fragment_faces': ('random_primary',),
        'deploy': ('update_cadence', 'fire_actor_weapon'),
        'patrol': ('update_cadence', 'fire_actor_weapon'),
        'rewrite_cadence_rules': ('random_primary', 'target_distance', 'find_target', 'fire_actor_weapon'),
        'actor_fire': ('random_primary', 'cast_ray', 'shot_point', 'cast_player_beam'),
        'player_draw': ('floor_height', 'random_primary'),
        'hud_display': ('terrain_section_effects',),
        'mission_catalogue': ('ranked_floor',),
        'actor_data': ('create_mission_prop', 'floor_height', 'ranked_floor', 'insert_permanent_sprite'),
        'sprite_grid': ('ranked_floor',),
        'particles': ('floor_height',),
        'effect_request': ('area_damage', 'shake_view'),
        'impact': ('create_remains', 'find_actor_by_id', 'retire_actor'),
        'ring': ('ring_damage', 'cone_damage'),
        'ribbon': ('floor_height', 'spawn_ribbon_sprite', 'update_ribbon_sprite', 'release_ribbon_sprite'),
        'strand': ('ranked_floor',),
        'player_update': ('acquire_target', 'tick_target', 'floor_height', 'player_contact', 'player_hit', 'fire_player_weapons', 'move_player'),
        'player_fire': ('find_descriptor', 'create_mission_prop', 'random_primary', 'ranked_floor', 'insert_permanent_sprite'),
        'rewrite_selector': ('edit_prop', 'random_primary'),
        'player_camera': ('cast_ray', 'floor_height', 'random_primary',),
        'mission_tick': ('edit_prop', 'sample_latch', 'select_camera', 'prepare_contacts', 'notify_actor_list', 'notify_nearest', 'process_active',
                         'queue_actor_message', 'begin_actor_update', 'finish_actor_update',
                         'clock_pause', 'clock_resume', 'play_ticks'),
        'rewrite_flight_motion': ('find_target', 'floor_height', 'random_primary', 'retire_actor', 'flight_height', 'emit_impact', 'init_cadence', 'update_cadence'),
        'rewrite_flight_strategy': ('find_target', 'floor_height', 'random_primary', 'retire_actor', 'flight_height', 'emit_impact', 'init_cadence', 'update_cadence'),
        'capture_scores': ('find_target', 'target_distance', 'fire_actor_weapon', 'random_primary'),
        'rewrite_paid_order': ('edit_prop', 'random_primary', 'notify_actor_list', 'queue_actor_message'),
        'rewrite_prison_turret': ('edit_prop', 'find_target', 'target_distance', 'random_primary', 'notify_actor_list', 'queue_actor_message', 'fire_actor_weapon'),
    }
    if name in ('loadout', 'ribbon', 'mission_rules', 'effect_request', 'strand'):
        flags.extend('-Dfc_'+fn+'=fc_check_'+fn for fn in (
            'create_record_pool', 'release_record_pool', 'take_record', 'return_record'))
    if name == 'effect_request':
        flags.append('-Dfc_request_effect=fc_check_request_effect')
    if name == 'ring':
        flags.extend(('-Dfc_create_ring=fc_check_create_ring',
                      '-Dfc_update_rings=fc_check_update_rings'))
    if name == 'strand':
        flags.extend('-Dfc_'+fn+'=fc_check_'+fn for fn in (
            'update_effect_links', 'fixed_endpoint', 'actor_endpoint', 'build_strand', 'emit_bolt'))
    if name == 'effect_update':
        flags.extend('-Dfc_'+fn+'=fc_check_'+fn for fn in (
            'age_effect', 'update_proximity', 'queue_actor_effect',
            'set_actor_effect', 'publish_injury_effects'))
    if name in ('rewrite_cadence_rules', 'rewrite_turret', 'rewrite_prison_turret'):
        flags.append('-Dfc_update_cadence=fc_test_update_cadence')
    if name in ('mission_tick', 'mission_tick_script', 'rewrite_selector',
                'rewrite_paid_order', 'rewrite_prison_turret'):
        flags.append('-Dfc_set_graph_node_flag=trap_set_graph_node_flag')
    if name in ('actor_fire', 'player_fire'):
        flags.extend(('-Dfc_launch_shot=probe_launch_shot', '-Dfc_lead_point=probe_lead_point'))
        flags.append('-Dfc_model_socket=probe_model_socket')
    if name == 'actor_fire':
        flags.append('-Dfc_fire_actor_weapon=fc_test_fire_actor_weapon')
    if name in ('actor_setup', 'native_schedsvc_rules'):
        flags.append('-Dfc_prepare_contacts=fc_test_grid_contacts')
    if name == 'player_fire':
        flags.extend(('-Dfc_fire_player_weapons=fc_test_fire_player_weapons',
                      '-Dfc_acquire_target=probe_acquire_target', '-Dfc_normalize=probe_normalize'))
    flags.extend('-Dfc_'+fn+'=trap_'+fn for fn in traps.get(
        'mission_tick' if name == 'mission_tick_script' else name, ()))
    switches = {
        'rewrite_turret': ('COMPACT',),
        'rewrite_paid_order': ('edit_prop', 'MISSION_SCRIPT',),
        'rewrite_prison_turret': ('edit_prop', 'MISSION_SCRIPT',),
    }
    flags = [*flags, *('-DFC_TEST_'+key for key in switches.get(name,()))]
    command = [cc, '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-UNDEBUG',
               *flags, '-I', ROOT/'src', '-I', ROOT/'tests', ROOT/test, *inputs, '-lm', '-o', program]
    catalog = name == 'rewrite_actor_callbacks'
    exercise = [program, '--list'] if catalog else [program]
    if mission:
        exercise.append(mission)
    for args, limit in ((command, 60), (exercise, 15)):
        try:
            samples = (raster_samples() if args[0] == program and
                       name == 'native_rasterdispatch_rules' else b'')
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
    if name == 'actor_setup':
        # The two rejected descriptors must identify their owner and
        # report the precise cause before the first valid installation.
        rejections = [line for line in output.splitlines() if line.startswith('Cannot load mission ')]
        if rejections != ['Cannot load mission actor 7 (invalid actor chunks)',
                          'Cannot load mission actor 7 (missing reference table)']:
            return f'{name}: unexpected rejection diagnostics\n{output}', ''
    if name in ('wide_draw', 'wide_draw_full'):
        # A passing world comparison alone cannot show whether every
        # extra draw silently fell back to the general copy.
        used = re.findall(r'^wide restore (.+)$', output, re.M)
        paths = {k for k, n in re.findall(r'(\w+)=(\d+)', used[0]) if int(n)} if len(used) == 1 else set()
        compact = {'terrain', 'packets', 'rigid', 'parts'}
        required = {'region', 'glow', 'empty'}
        if not required <= paths or paths & compact != (compact if name == 'wide_draw' else set()):
            return f'{name}: missing or unexpected restore path\n{output}', ''
    if catalog:
        try:
            output = actor_index(output, mission is not None)
        except ValueError as exc:
            return f'{name}: {exc}', ''
    if name in EXAMPLES and not output:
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
        by_name = {case[0]: case for case in cases()}
        selected = [by_name[name] for name in EXAMPLES]
    elif args.actors:
        selected = [case for case in cases() if case[0] == 'rewrite_actor_callbacks']
    else:
        selected = list(cases())
    if args.pattern:
        selected = [case for case in selected if args.pattern in case[0]]
    if not selected:
        parser.error('No matching examples' if args.examples else 'No matching tests')
    if args.list:
        for name, test, support, _ in selected:
            print(name, test, *support, sep='  ')
        return 0
    passed = 0
    with tempfile.TemporaryDirectory(prefix='openfc-tests-') as tmp:
        needs_rust = any(path.endswith('.rs') for _, _, support, _ in selected for path in support)
        try:
            provider = host_provider(Path(tmp).resolve()) if needs_rust else None
        except (OSError, ValueError, subprocess.SubprocessError) as exc:
            print(exc, file=sys.stderr)
            return 1
        with ThreadPoolExecutor(max_workers=args.jobs) as pool:
            results = pool.map(lambda row: run(row, Path(tmp), args.cc, mission, provider), selected)
            for case, (error, output) in zip(selected, results):
                if error:
                    print(error, file=sys.stderr)
                    continue
                passed += 1
                if args.actors:
                    print(output)
                elif args.examples:
                    name, test = case[:2]
                    print(f'{EXAMPLES[name]}  ({test})\n{output}\n')
    print(f'{passed}/{len(selected)} standalone checks passed')
    return int(passed != len(selected))


if __name__ == '__main__':
    sys.exit(main())
