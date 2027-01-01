"""Check the desktop build contracts without a compiler, network or game files."""
import ast
from io import StringIO
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.dont_write_bytecode = True
TOOLS = Path(__file__).resolve().parent
sys.path.insert(0, str(TOOLS))
sys.path.insert(0, str(TOOLS.parent/"tools"))
import build
import check
import rust_tools
import sources
import startup
import vendor_sources


class RustTools(unittest.TestCase):
    def test_installed_tools_need_no_proxy(self):
        with tempfile.TemporaryDirectory() as work:
            cargo, rustc = (Path(work)/name for name in ('cargo', 'rustc'))
            cargo.touch()
            rustc.touch()
            with patch.object(subprocess, 'check_output') as run:
                self.assertEqual(rust_tools.installed(cargo, rustc), (str(cargo), str(rustc)))
                with self.assertRaises(ValueError):
                    rust_tools.installed(cargo, cargo)
                with self.assertRaises(ValueError):
                    rust_tools.installed(None, rustc)
                run.assert_not_called()

    def test_proxy_resolves_an_installed_pair_or_fails_offline(self):
        with tempfile.TemporaryDirectory() as work:
            root = Path(work).resolve()
            proxy = root/'rustup'
            proxy.touch()
            args = root/'cargo', root/'rustc'
            for path in args:
                path.hardlink_to(proxy)
            tools = root/'installed SDK'
            tools.mkdir()
            for name in ('cargo', 'rustc'):
                (tools/name).touch()

            def lookup(command, *, env, **kwargs):
                self.assertEqual(command[:4], [proxy, 'which', '--toolchain', 'chosen'])
                self.assertEqual(env['RUSTUP_AUTO_INSTALL'], '0')
                self.assertTrue(env['RUSTUP_DIST_SERVER'].startswith('file:'))
                return str(tools/command[-1])+'\n'

            with patch.dict(os.environ, RUSTUP_TOOLCHAIN='chosen'), \
                    patch.object(subprocess, 'check_output', side_effect=lookup):
                self.assertEqual(rust_tools.installed(*args),
                                 (str(tools/'cargo'), str(tools/'rustc')))
                with self.assertRaises(ValueError):
                    rust_tools.installed(root/'cargo', tools/'rustc')
            with patch.object(subprocess, 'check_output',
                              side_effect=subprocess.CalledProcessError(1, 'rustup')):
                with self.assertRaisesRegex(ValueError, 'installed Rust toolchain'):
                    rust_tools.installed(*args)


class SourceInputs(unittest.TestCase):
    def test_complete_movie_notice(self):
        source = (sources.ROOT/'src/video/movie.c').read_text(encoding='utf-8')
        block = source.split('const char fc_pl_mpeg_notice[] =', 1)[1].split(';\n', 1)[0]
        notice = ast.literal_eval('(' + block + ')').encode('ascii')
        build.verify_decoder_notice(b'MZ\0' + notice + b'\0more')
        for bad in (b'', notice[:60], notice[:-1]+b'!', notice+b'\0'+notice):
            with self.assertRaisesRegex(ValueError, 'decoder notice'):
                build.verify_decoder_notice(b'MZ\0' + bad + b'\0')

    def test_source_revision(self):
        # A local edit or exported archive has no clean checkout identity.
        with tempfile.TemporaryDirectory() as tmp, patch.object(build, 'ROOT', Path(tmp)), \
                patch.dict(os.environ, {'SOURCE_DATE_EPOCH': '42'}), \
                patch.object(build.shutil, 'which', return_value='git'), \
                patch.object(build.subprocess, 'check_output') as git:
            self.assertEqual(build.source_version(), ('local', 42))
            git.assert_not_called()
            (Path(tmp)/'.git').mkdir()
            git.return_value = ' M src/platform/desktop.c\n'
            self.assertEqual(build.source_version(), ('local', 42))
            for commit in ('a'*40, 'b'*64):
                git.side_effect = ['', commit+' 12345\n']
                self.assertEqual(build.source_version(), (commit, 12345))

    def test_engine_sources(self):
        with patch.object(sys, 'stdout', new_callable=StringIO) as output:
            build.plan()
        self.assertEqual(output.getvalue().split(), [
            'set(engine', *sources.engine(), ')', 'set(rust_sources', *sources.RUST, ')'])
        self.assertEqual(set(sources.RUST), {'rust/Cargo.toml', 'rust/Cargo.lock'} | {
            p.relative_to(sources.ROOT).as_posix() for p in (sources.ROOT/'rust/src').rglob('*.rs')})
        self.assertEqual(set(sources.engine()),
                         {str(p.relative_to(sources.ROOT).as_posix()) for p in (sources.ROOT/'src').rglob('*.c')
                          if p.name != 'scene_gpu.c'})

    def test_actor_index_links(self):
        # A shared callback can have many classes but only one implementation.
        rows = '1 0 00000015 fc_sky_captain_method\n2 direct 00000015 fc_sky_captain_method\n3 1 00000015 fc_sky_captain_method\nchecked 2 1 0\n'
        rust = 'rust/src/actors_ffi/aircraft.rs'
        doubles = ('rust/src/actors_ffi/vehicle.rs', 'rust/src/actors_ffi/delivery/module_tests.rs')
        inputs = ('rust/Cargo.toml', 'rust/Cargo.lock', rust, *doubles)
        with tempfile.TemporaryDirectory() as tmp, patch.object(check, 'ROOT', Path(tmp)), \
                patch.object(sources, 'RUST', inputs):
            body = "pub(super) fn captain(r: Records<'_>, m: Call) -> u32 {}\n"
            comments = ('unsafe extern "C" { fn captain(m: Call) -> u32; }\n'
                        '/*\n' + body + '*/\n//' + body
                        + 'const TEXT: &str = "fn captain(m: Call) -> u32 {";\n')
            for name in doubles:
                path = Path(tmp)/name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(body)
            file = Path(tmp)/rust
            file.parent.mkdir(parents=True, exist_ok=True)
            file.write_text(comments + body)
            index = check.actor_index(rows)
            definition = rust + ':7'
            self.assertEqual(index.count(definition), 3)
            self.assertEqual(index.count('aircraft::captain'), 3)
            lines = index.splitlines()
            self.assertEqual(lines[0].index('Definition'), lines[1].index(definition))
            for bad in ('', rows.split('\n', 1)[1], rows.replace('3 1', '1 1'),
                        rows.replace('00000015', '00000000', 1), rows.replace('direct', '1'),
                        rows.replace('fc_sky_captain_method', 'fc_player_mech_method', 1),
                        rows.replace('00000015', '00000020', 1),
                        rows.replace('00000015', '00000016', 1)):
                with self.assertRaises(ValueError):
                    check.actor_index(bad)
            for wrong in ('', comments, body+body):
                file.write_text(wrong)
                with self.assertRaisesRegex(ValueError, 'one definition'):
                    check.actor_index(rows)

    def test_actor_routes(self):
        catalog = [('P', 'FC_ACTOR_SHOT', 'fc_projectile_method'),
                   ('P', 'FC_ACTOR_MINE', 'fc_projectile_method'),
                   ('X', 'FC_ACTOR_ANIMATED', 'fc_animated_actor_method')]
        shots = 'handler::SHOT | handler::MINE => projectile::handle(r, target, message),\n'
        tank = 'handler::ANIMATED => vehicle::handle(r, message),\n'
        self.assertEqual(check.actor_receivers(tank + shots, catalog),
                         ['projectile::handle', 'projectile::handle', 'vehicle::handle'])
        split = ('handler::SHOT => projectile::handle(r, target, message),\n'
                 'handler::MINE => mine::handle(r, target, message),\n')
        for wrong in (shots, tank, shots + tank * 2, shots + tank.replace('vehicle', 'projectile'),
                      shots + tank + tank.replace('ANIMATED', 'PLAYER'), split + tank):
            with self.assertRaises(ValueError):
                check.actor_receivers(wrong, catalog)

    def test_view_calls(self):
        scene = (sources.ROOT/'rust/src/render_ffi/scene.rs').read_text()
        terrain = (sources.ROOT/'rust/src/render/terrain.rs').read_text()
        wide = sources.ROOT/'rust/src/render/wide/camera'
        self.assertIn('super::wide::terrain(r, z, x, table, *basis)', scene)
        self.assertIn('display.terrain(r, z, x, table, &scaled, 0);', (wide/'terrain.rs').read_text())
        self.assertIn('screen.begin(z, x, table);', terrain)
        self.assertIn('draw.project(r, &view, &mut output)', (wide/'models.rs').read_text())

    def test_mission_index(self):
        catalog = ('37 0 00000015 fc_sky_captain_method\n18 direct 00000015 fc_sky_captain_method\n'
                   '98 setup 00000062 fc_load_actor_fire_config\nchecked 1 1 1\n')
        records = ('mission\nCact 4 98 fc_load_actor_fire_config\nCsac 4 98 catalog\n'
                   'Cact 6 100 catalog\nCact 7 18 catalog\nCact 6 37 catalog\nscanned 5')
        aircraft = 'rust/src/actors_ffi/aircraft.rs'
        doubles = ('rust/src/module_tests/flight.rs', 'rust/src/actors_ffi/delivery/module_tests.rs',
                   'rust/src/flight/tests.rs')
        with tempfile.TemporaryDirectory() as tmp, patch.object(check, 'ROOT', Path(tmp)), \
                patch.object(sources, 'RUST', ('manifest', 'lock', 'src/rules.rs', aircraft, *doubles)):
            for name in ('src/rules.rs', *doubles):
                path = Path(tmp)/name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text('fn fc_load_actor_fire_config(r: Records, item: &ActorResource) -> bool {}\n')
            (Path(tmp)/aircraft).parent.mkdir(parents=True, exist_ok=True)
            (Path(tmp)/aircraft).write_text("// Receiver\nfn captain(r: Records<'_>, message: Call) -> u32 {}\n")
            lines = check.actor_index(catalog + records, mission=True).splitlines()
            self.assertEqual(lines[1].split(), ['Cact', '4', '98', 'setup', '00000062',
                                                 'fc_load_actor_fire_config', 'src/rules.rs:1'])
            self.assertEqual(lines[2].split()[:3], ['Csac', '4', '98'])
            for line in lines[2:5]:
                self.assertIn('no catalog callback', line)
            self.assertEqual(lines[3].split()[1], '6*')
            self.assertEqual(lines[5].split(), ['Cact', '6*', '37', '0', '00000015',
                                                 'aircraft::captain', aircraft+':2'])
            for row, name, path in ((1, 'fc_load_actor_fire_config', 'src/rules.rs'),
                                    (5, 'aircraft::captain', aircraft)):
                self.assertEqual(lines[0].index('Callback'), lines[row].index('00'))
                self.assertEqual(lines[0].index('Entry'), lines[row].index(name))
                self.assertEqual(lines[0].index('Definition'), lines[row].index(path))
            self.assertIn('Repeated', lines[6])
            self.assertIn('00000062  fc_load_actor_fire_config', check.actor_index(catalog))
            for wrong in ('fc_load_player_weapon', 'fc_load_visual_effect', ''):
                with self.assertRaisesRegex(ValueError, 'Cact 98'):
                    check.actor_index(catalog.replace('fc_load_actor_fire_config', wrong))
            for bad in ('', records[:-1], records.replace('Cact 4', 'Csac 4'), records.replace('load_actor_fire_config', 'missing'),
                        records.replace('98 fc_load_', '99 fc_load_'),
                        records.replace(' 7 ', ' 0 '), records.replace(' 18 ', ' 256 ')):
                with self.assertRaises(ValueError):
                    check.actor_index(catalog + bad, mission=True)
            with self.assertRaises(ValueError):
                check.actor_index(catalog + records)

    def test_example_filter(self):
        # A substring can select several examples. Keep the walkthrough order.
        with patch.object(check, 'host_provider', return_value='native.o'), \
                patch.object(check, 'run', return_value=('', 'example')), \
                patch.object(sys, 'argv', ['check.py', '--examples', 'sched']), \
                patch.object(sys, 'stdout', new_callable=StringIO) as output:
            self.assertEqual(check.main(), 0)
        self.assertEqual(re.findall(r'\((?:\w+/)+(\w+\.c)\)', output.getvalue()),
                         ['native_schedsvc_rules_test.c', 'native_schedule_rules_test.c'])
        # A valid standalone test need not be a gameplay example.
        command = [sys.executable, '-B', TOOLS/'check.py', '--examples', '--cc', 'unused-compiler']
        missing = subprocess.run(command + ['profile'], capture_output=True, text=True)
        self.assertEqual(missing.returncode, 2)
        self.assertIn('No matching examples', missing.stderr)

    def test_list_checks(self):
        command = [sys.executable, '-B', TOOLS/'check.py', '--list', '--cc', 'unused-compiler']
        listing = subprocess.check_output(command + ['custom_validate'], text=True)
        self.assertEqual(listing.split(), ['custom_validate', 'tests/maps/custom_validate_test.c',
                                           'rust/src/maps/inspect.rs'])
        listing = subprocess.check_output(command + ['native_lock'], text=True)
        self.assertEqual(listing.split(), ['native_lock_rules', 'tests/gameplay/combat/native_lock_rules_test.c',
                                           'rust/src/targeting.rs'])
        listing = subprocess.check_output(command + ['capture'], text=True)
        self.assertEqual([line.split()[0] for line in listing.splitlines()],
                         ['rewrite_capture_layout', 'capture_scores'])
        missing = subprocess.run(command + ['does-not-match'], capture_output=True, text=True)
        self.assertEqual(missing.returncode, 2)
        self.assertIn('No matching tests', missing.stderr)

    def test_fixed_captions(self):
        # The installed file supplies sound samples. Fixed captions always
        # belong to the engine, irrespective of how a session starts.
        root=sources.ROOT/'rust/src'
        geometry=(root/'defaults/geometry.rs').read_text()
        labels=(root/'defaults.rs').read_text()
        self.assertIn('"Linked player"', labels)
        self.assertIn('"Future Cop LAPD"', geometry)
        self.assertIn(r'"\nNot enough memory to start."', geometry)
        for address in ('0x4875cc','0x4875d0','0x4875d8'):
            self.assertNotIn(address,geometry+labels)

    def test_engine_and_standalone_inputs(self):
        modules, headers = sources.engine(), sources.includes()
        cases = list(check.cases())
        self.assertTrue(cases)
        for test in check.EXAMPLES:
            self.assertEqual(sum(name == test for name, *_ in cases), 1)
        self.assertEqual(len(cases), len({case[0] for case in cases}))
        for _name, test, support, _flags in cases:
            self.assertNotIn(test, modules)
            self.assertTrue(set(support) <= set(modules) | set(sources.RUST[2:]) | {'tests/game_memory.c'})
            if 'tests/game_memory.c' in support:
                self.assertIn('rust/src/records/storage.rs', support)
                self.assertTrue((sources.ROOT/'tests/game_memory.c').is_file())
            self.assertTrue((sources.ROOT/test).is_file(),test)
        for name in modules + headers:
            self.assertTrue((sources.ROOT/name).is_file(),name)
        files = build.engine_inputs()
        self.assertIn('LICENSES/PCRecomp-LICENSE.txt', files)
        self.assertIn('src/platform/posix_digest.h', headers)
        fixtures = sources.test_headers()
        self.assertIn('tests/platform/game_memory.h', fixtures)
        self.assertTrue(set(files).isdisjoint(fixtures))
        for name in fixtures:
            self.assertTrue((sources.ROOT/name).is_file(), name)
        self.assertEqual([p for p in files if 'pcrecomp' in p.casefold()], ['LICENSES/PCRecomp-LICENSE.txt'])
        self.assertIn('rust/src/sound_bank/layout.rs', sources.RUST)
        self.assertEqual(len(files), len(set(files)))
        self.assertTrue(all('LICENSES/'+n in files for n in build.NOTICE_FILES))
        self.assertFalse(any(n.endswith(('.exe', '.o', '.dll', '.a', 'boot_data.h')) for n in files))

    def test_lists_reject_traversal_and_duplicates(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(sources, 'TOOLS', Path(tmp)):
            for bad in ('../other.c', 'other.c', 'path/other.c', 'src/../other.c', 'src//other.c',
                        'src/./other.c', 'src/a\\other.c', '/src/maps/file.c', 'src/maps/file_test.c',
                        'src/maps/file.c\nsrc/maps/file.c', 'src/a/file.c\nsrc/b/file.c',
                        'src/a/file.c\nsrc/b/FILE.c'):
                (Path(tmp)/'engine.txt').write_text(bad)
                with self.assertRaises(ValueError):
                    sources.engine()
            (Path(tmp)/'engine.txt').write_text('src/maps/file.c\nsrc/math/point.c\n')
            for bad in ('vendor/pl_mpeg/extra.h', 'src/other/pl_mpeg.h', 'src/header.h\nsrc/other/header.h', 'src/../a.h'):
                (Path(tmp)/'includes.txt').write_text(bad)
                with self.assertRaises(ValueError):
                    sources.includes()
            (Path(tmp)/'includes.txt').write_text('src/maps/file.h\nvendor/pl_mpeg/pl_mpeg.h\n')
            self.assertEqual(sources.includes(), ['src/maps/file.h', 'vendor/pl_mpeg/pl_mpeg.h'])
            headers = Path(tmp)/'test_headers.txt'
            headers.write_text('tests/controls.h')
            self.assertEqual(sources.test_headers(), ['tests/controls.h'])
            for bad in ('tests/../controls.h', 'tests/input/FILE.h', 'src/controls.h',
                        'tests/lab/controls.h', 'tests/fixtures/controls.h'):
                headers.write_text(bad)
                with self.assertRaises(ValueError):
                    sources.test_headers()
            test = 'tests/maps/file_test.c'
            support = ['src/math/point.c', 'rust/src/actors/selection.rs', 'src/maps/file.c']
            (Path(tmp)/'checks.txt').write_text(' '.join([test, *support]))
            self.assertEqual(list(sources.checks()), [(test, support)])
            for bad in ('', 'tests/../file_test.c', 'tests/file.c', 'src/flat_test.c', test+' ../other.c',
                        test+' src/other.c', test+' src/maps/file.c src/maps/file.c', test+' rust/build.rs',
                        test+' rust/src/missing.rs', test+' rust/Cargo.toml', test+' rust/src/../actors.rs',
                        test+' rust/src/lib.rs rust/src/lib.rs', test+' tests/game_memory.c',
                        test+' tests/other.c rust/src/records/storage.rs',
                        test+'\ntests/other/file_test.c'):
                (Path(tmp)/'checks.txt').write_text(bad)
                with self.assertRaises(ValueError):
                    list(sources.checks())

    def test_complete_crate(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(sources, 'ROOT', Path(tmp)):
            for name in sources.RUST:
                path = Path(tmp)/name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.touch()
            self.assertEqual(sources.rust_inputs(), sources.RUST)
            target = Path(tmp)/'rust/target'
            target.mkdir()
            (target/'CACHEDIR.TAG').touch()
            self.assertEqual(sources.rust_inputs(), sources.RUST)
            injection = Path(tmp)/'rust/build.rs'
            injection.touch()
            with self.assertRaisesRegex(ValueError, 'Rust inputs'):
                sources.rust_inputs()
            injection.unlink()
            extra = Path(tmp)/'rust/src/actors/extra.rs'
            extra.touch()
            with self.assertRaisesRegex(ValueError, 'Rust inputs'):
                sources.rust_inputs()
            extra.unlink()
            (Path(tmp)/'rust/src/actors/selection.rs').unlink()
            with self.assertRaisesRegex(ValueError, 'Rust inputs'):
                sources.rust_inputs()

    def test_share_one_native_provider(self):
        cases = [('one', 'one.c', ['rust/src/actors.rs'], []),
                 ('two', 'two.c', ['rust/src/actors/selection.rs'], []),
                 ('three', 'three.c', ['src/other.c'], [])]
        with patch.object(check, 'cases', return_value=cases), patch.object(sys, 'argv', ['check.py']), \
                patch.object(check, 'host_provider', return_value='native.o') as build_host, \
                patch.object(check, 'run', return_value=('', '')), patch.object(sys, 'stdout', StringIO()):
            self.assertEqual(check.main(), 0)
            build_host.assert_called_once()

    def test_native_link_order(self):
        case = ('sample', 'test.c', ['rust/src/actors.rs', 'src/support.c', 'rust/src/actors/selection.rs'], [])
        for system, flag in (('linux', '-Wl,--gc-sections'), ('darwin', '-Wl,-dead_strip')):
            with tempfile.TemporaryDirectory() as tmp, patch.object(sys, 'platform', system), \
                    patch.object(subprocess, 'run', return_value=subprocess.CompletedProcess([], 0, b'')) as run:
                self.assertEqual(check.run(case, Path(tmp), 'cc', provider='native.a'), ('', ''))
                command = run.call_args_list[0].args[0]
                self.assertEqual(command.count('native.a'), 1)
                self.assertLess(command.index(sources.ROOT/'src/support.c'), command.index('native.a'))
                self.assertIn(flag, command)
                self.assertFalse(any(str(arg).endswith('.rs') for arg in command))


class StartupPlan(unittest.TestCase):
    def test_shifted_audio_range(self):
        src, n = startup.SOUNDS[0]
        with patch.object(startup, 'SOUNDS', ((src+1, n), *startup.SOUNDS[1:])):
            with self.assertRaisesRegex(ValueError, 'Unexpected startup mapping'):
                startup.plan()

    def test_data_map(self):
        reads, total = startup.plan()
        self.assertEqual((len(reads), total), (9, 19347))
        self.assertEqual([(i,n) for i,_,n in reads],list(startup.SOUNDS))
        dest = end = 0
        for src, offset, size in reads:
            self.assertTrue(end <= src < src + size <= startup.IMAGE_SIZE)
            self.assertEqual(offset, dest)
            dest += size
            end = src + size
        self.assertEqual(dest, total)

    def test_startup_header(self):
        header = startup.header().decode('ascii')
        self.assertNotIn('initial_data', header)
        self.assertIn('pub const BYTES: usize = 19347;', header)
        self.assertIn('pub const READS: [(u32, usize, usize); 9]', header)
        self.assertIn(startup.IDENTITY, header)
        self.assertIn(startup.MENU_SHA256, header)
        reads = [(int(s, 16), int(o), int(n)) for s,o,n in
                 re.findall(r'\((0x[0-9a-f]+),\s*(\d+),\s*(\d+)\)', header)]
        self.assertEqual(reads, startup.plan()[0])

    def test_invalid_audio_ranges(self):
        for ranges in (((0,0),), ((-1,4),), ((100,10),(105,10)), ((startup.IMAGE_SIZE-2,3),)):
            with self.subTest(ranges=ranges), patch.object(startup,'SOUNDS',ranges):
                with self.assertRaisesRegex(ValueError, 'Invalid menu audio range'):
                    startup.plan()


class BuildBoundary(unittest.TestCase):
    def test_vendor_import(self):
        for tree, pin in vendor_sources.TREES.items():
            value, count, size = vendor_sources.tree_digest(sources.ROOT/'vendor'/tree)
            self.assertEqual(value, pin, tree)
            self.assertGreater(count, 0)
            self.assertGreater(size, 0)

    def test_font_source_pins(self):
        external = sources.ROOT/'vendor/SDL3_ttf/external'
        vendor_sources.check_fonts(external)
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for name in vendor_sources.FONTS:
                (root/name).mkdir()
                (root/name/'LICENSE').write_text('changed')
            out = root/'vendor'
            with self.assertRaisesRegex(ValueError, 'Unexpected font source'):
                vendor_sources.import_source(root, out, root)
            self.assertFalse(out.exists())

    def test_complete_desktop_notices(self):
        rc = (sources.ROOT/'src/platform/notices.rc').read_text(encoding='ascii')
        resources = re.findall(r'^\w+\s+RCDATA\s+"([^"]+)"', rc, re.M)
        expected = {'LICENSE', 'NOTICE', 'LICENSES/PCRecomp-LICENSE.txt',
                    'LICENSES/Rust-MIT.txt', 'vendor/SDL3/LICENSE.txt', 'vendor/SDL3_ttf/LICENSE.txt'}
        expected.update('LICENSES/'+n for n in build.NOTICE_FILES)
        self.assertCountEqual(build.windows_notices(), expected)
        self.assertNotIn('FC_RUST_NOTICE', rc)
        self.assertCountEqual(resources, expected)
        for path in resources:
            self.assertTrue((sources.ROOT/path).is_file(), path)

    def test_vendor_digest_changes_with_names_and_contents(self):
        with tempfile.TemporaryDirectory() as tmp:
            tree = Path(tmp)
            data = tree/'x.h'
            data.write_bytes(b'original')
            original = vendor_sources.tree_digest(tree)
            data.write_bytes(b'revision')
            self.assertNotEqual(original, vendor_sources.tree_digest(tree))
            data.write_bytes(b'original')
            data.rename(tree/'y.h')
            self.assertNotEqual(original, vendor_sources.tree_digest(tree))

    def test_vendor_binary_rejected(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root/'x.h').write_bytes(b'text\x00binary')
            with self.assertRaisesRegex(ValueError,'Binary input'):
                vendor_sources.tree_digest(root)

    def test_upstream_pin_checked_before_import(self):
        with tempfile.TemporaryDirectory() as tmp:
            base = Path(tmp)
            for name, _ in vendor_sources.PACKAGES.values():
                (base/(name+'.tar.gz')).write_bytes(b'changed')
            out = base/'vendor'
            with self.assertRaisesRegex(ValueError,'checksum mismatch'):
                vendor_sources.import_source(base, out)
            self.assertFalse(out.exists())

    def test_decoder_source(self):
        expected = '018f4f173940f6415441013434f609cdcc26a3821941e5d086cae7a53cfa5dfb'
        self.assertEqual(build.digest(sources.ROOT/'vendor/pl_mpeg/pl_mpeg.h'), expected)

    def test_build_title_is_stable(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(build, 'source_version', return_value=('a'*40, 42)):
            directory = Path(tmp)
            build.title(directory)
            path = directory/'build_title.h'
            first = path.stat().st_mtime_ns
            build.title(directory)
            self.assertIn('1970-01-01 | aaaaaaaaaaaa', path.read_text())
            self.assertRegex(path.read_text(), r'#define FC_LAN_RULES 0x[0-9a-f]{16}ULL')
            self.assertEqual(path.stat().st_mtime_ns, first)

    def test_lan_source_id_uses_manifest_order_and_includes_comments(self):
        # A port can check its build tool against this two-file inventory.
        # Each NUL-terminated name precedes the raw SHA-256 of its LF bytes.
        with tempfile.TemporaryDirectory() as tmp, patch.object(build, 'ROOT', Path(tmp)), \
                patch.object(sources, 'RUST', ('z.rs', 'a.rs')):
            (Path(tmp)/'z.rs').write_bytes(b'fn start() {}\r\n')
            note = Path(tmp)/'a.rs'
            note.write_bytes(b'// note\n')
            self.assertEqual(build.lan_rules(), 'a6d8e8c0286d458f')
            note.write_bytes(b'// edit\n')
            self.assertNotEqual(build.lan_rules(), 'a6d8e8c0286d458f')

    def test_lan_rules_ignore_platform_line_endings_and_track_source_changes(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(build, 'ROOT', Path(tmp)), \
                patch.object(sources, 'RUST', ('pilot.rs',)):
            path = Path(tmp)/'pilot.rs'
            path.write_bytes(b'fn manual() {}\r\n')
            key = build.lan_rules()
            path.write_bytes(b'fn manual() {}\n')
            self.assertEqual(key, build.lan_rules())
            path.write_bytes(b'fn assisted() {}\n')
            self.assertNotEqual(key, build.lan_rules())


if __name__ == '__main__':
    unittest.main()
