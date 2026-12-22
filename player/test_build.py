"""Check the Windows build contracts without a compiler, network or game files."""
import ast
from io import StringIO
import os
from pathlib import Path
import re
import runpy
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.dont_write_bytecode = True
TOOLS = Path(__file__).resolve().parent
sys.path.insert(0, str(TOOLS))
import build
import check
import sources
import startup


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

    def check_callbacks(self, rows, units):
        self.assertEqual(len(rows), 3128)
        self.assertEqual(len(units), 44)
        calls = units['recomp_dispatch.c']
        expected = [f'{pc:08X}' for pc in sorted(rows)]
        self.assertEqual(re.findall(r'0x([0-9A-F]{8})u, sub_\1 \}', calls), expected)
        self.assertEqual(re.findall(r'void sub_([0-9A-F]{8})\(void\);',
                                    units['recomp_funcs.h']), expected)
        header = units['recomp_funcs.h']
        self.assertEqual(header.count('#define FC_ENTRY(fn) fc_entry_ ## fn\n'), 1)
        self.assertEqual(re.findall(r'^#define fc_entry_fc_guest_(\w+) sub_([A-F0-9]{8})$',
                                    header, re.M),
                         [(rows[pc][1], f'{pc:08X}') for pc in sorted(rows)])
        # Check each observer and callee together. A group can contain more
        # than a hundred callbacks, so testing membership misses swapped calls.
        wrappers = {0x4280a0: ('fc_project_stock_entry', 'fc_wide_model'),
                    0x453360: ('fc_view_stock_entry', 'fc_wide_terrain')}
        for group in range(42):
            body = units[f'recomp_{group:04d}.c']
            actual = re.findall(r'void (\w+)\(void\) \{\n'
                                r'(    fc_shadow_begin\(g_esp\);\n)?'
                                r'    uint32_t _flag_a, _flag_b, _flag_k, _cf;\n'
                                r'    RECOMP_ENTER\(0x([A-F0-9]{8})u\);\n'
                                r'    fc_guest_(\w+)\(\);\n    return;\n\}', body)
            targets = []
            for pc, (unit, target) in sorted(rows.items()):
                if group != unit:
                    continue
                symbol = f'sub_{pc:08X}'
                if pc in wrappers:
                    method, wrapper = wrappers[pc]
                    self.assertIn(f'void {symbol}(void) {{ {wrapper}({method}); }}', body)
                    symbol = method
                shadow = '    fc_shadow_begin(g_esp);\n' if pc == 0x453360 else ''
                targets.append((symbol, shadow, f'{pc:08X}', target))
            self.assertEqual(body.count('RECOMP_ENTER('), len(targets))
            self.assertEqual(actual, targets, f'Callback mismatch in group {group}')

    def test_native_callbacks(self):
        self.check_callbacks(sources.entries(), sources.adapters())

    def test_swapped_callbacks(self):
        rows, units = sources.entries(), sources.adapters()
        for filename, suffix in (('recomp_0001.c', '();'), ('recomp_funcs.h', ' ')):
            body = units[filename]
            left, right = ('fc_guest_'+name+suffix for name in ('openmission', 'runmission'))
            self.assertEqual((body.count(left), body.count(right)), (1, 1))
            swapped = body.replace(left, '@swap@').replace(right, left).replace('@swap@', right)
            with self.assertRaises(AssertionError):
                self.check_callbacks(rows, {**units, filename: swapped})

    def test_actor_index_links(self):
        # A shared callback can have many classes but only one implementation.
        rows = '1 0 00421090\n2 direct 00421090\n3 1 00421090\nchecked 2 1 0\n'
        with tempfile.TemporaryDirectory() as tmp, patch.object(check, 'ROOT', Path(tmp)), \
                patch.object(sources, 'windows', return_value=['src/ai/example.c']):
            file = Path(tmp)/'src/ai/example.c'
            file.parent.mkdir(parents=True)
            body = 'void fc_guest_sky_captain_method(void) {}\n'
            comments = ('void fc_guest_sky_captain_method(void);\n/*\n' + body + '*/\n//' + body
                        + 'char *s = "void fc_guest_sky_captain_method(void) {";\n')
            file.write_text(comments + 'void /* example */\nfc_guest_sky_captain_method(void)\n{\n}\n')
            index = check.actor_index(rows)
            self.assertEqual(index.count('src/ai/example.c:8'), 3)
            lines = index.splitlines()
            self.assertEqual(lines[0].index('Definition'), lines[1].index('src/ai/example.c:8'))
            for bad in ('', rows.split('\n', 1)[1], rows.replace('3 1', '1 1'),
                        rows.replace('00421090', '00000000', 1), rows.replace('direct', '1')):
                with self.assertRaises(ValueError):
                    check.actor_index(bad)
            for wrong in ('', comments, body+body):
                file.write_text(wrong)
                with self.assertRaisesRegex(ValueError, 'one definition'):
                    check.actor_index(rows)

    def test_callback_build_options(self):
        for number in range(42):
            options = sources.options(f'recomp_{number:04d}.c')
            if number == 12:
                self.assertEqual(options, ['-DFC_MUZZLE_POLICY=1', '-DFC_MUZZLE_DIAGNOSTICS=0', '-O2'])
            elif number == 37:
                self.assertEqual(options, [])
            else:
                self.assertEqual(options, ['-O2'])
        for name in ('recomp_dispatch.c', 'recomp_0042.c', 'rewrite_flight.c'):
            self.assertEqual(sources.options(name), [])

    def test_mission_index(self):
        catalog = ('37 0 00421090\n18 direct 00421090\n'
                   '98 setup 0044eb80 FC_ENTRY(fc_guest_load_actor_fire_config)\nchecked 1 1 1\n')
        records = ('mission\nCact 4 98 FC_ENTRY(fc_guest_load_actor_fire_config)\nCsac 4 98 catalog\n'
                   'Cact 6 100 catalog\nCact 7 18 catalog\nCact 6 37 catalog\nscanned 5')
        with tempfile.TemporaryDirectory() as tmp, patch.object(check, 'ROOT', Path(tmp)), \
                patch.object(sources, 'windows', return_value=['src/rules.c']):
            (Path(tmp)/'src').mkdir()
            (Path(tmp)/'src/rules.c').write_text('void fc_guest_load_actor_fire_config(void) {}\n'
                                                'void fc_guest_sky_captain_method(void) {}\n')
            lines = check.actor_index(catalog + records, mission=True).splitlines()
            self.assertEqual(lines[1].split(), ['Cact', '4', '98', 'setup', '0044eb80',
                                                 'fc_guest_load_actor_fire_config', 'src/rules.c:1'])
            self.assertEqual(lines[2].split()[:3], ['Csac', '4', '98'])
            for line in lines[2:5]:
                self.assertIn('no catalog callback', line)
            self.assertEqual(lines[3].split()[1], '6*')
            self.assertEqual(lines[5].split(), ['Cact', '6*', '37', '0', '00421090',
                                                 'fc_guest_sky_captain_method', 'src/rules.c:2'])
            for row in (1, 5):
                self.assertEqual(lines[0].index('Callback'), lines[row].index('004'))
                self.assertEqual(lines[0].index('Entry'), lines[row].index('fc_guest_'))
                self.assertEqual(lines[0].index('Definition'), lines[row].index('src/rules.c:'))
            self.assertIn('Repeated', lines[6])
            self.assertIn('0044eb80  fc_guest_load_actor_fire_config', check.actor_index(catalog))
            for wrong in ('FC_ENTRY(fc_guest_load_player_weapon)', 'sub_00458C60', ''):
                with self.assertRaisesRegex(ValueError, 'Cact 98'):
                    check.actor_index(catalog.replace('FC_ENTRY(fc_guest_load_actor_fire_config)', wrong))
            for bad in ('', records[:-1], records.replace('Cact 4', 'Csac 4'), records.replace('load_actor_fire_config', 'missing'),
                        records.replace('98 FC_ENTRY', '99 FC_ENTRY'),
                        records.replace(' 7 ', ' 0 '), records.replace(' 18 ', ' 256 ')):
                with self.assertRaises(ValueError):
                    check.actor_index(catalog + bad, mission=True)
            with self.assertRaises(ValueError):
                check.actor_index(catalog + records)

    def test_example_filter(self):
        # A substring can select several examples. Keep the walkthrough order.
        with patch.object(check, 'run', return_value=('', 'example')), \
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
                                           'src/maps/custom_validate.c'])
        listing = subprocess.check_output(command + ['native_lock'], text=True)
        self.assertEqual(listing.split(), ['native_lock_rules', 'tests/gameplay/combat/native_lock_rules_test.c',
                                           'src/gameplay/combat/native_lock.c', 'src/math/native_vector.c'])
        listing = subprocess.check_output(command + ['rewrite_transfer_rules'], text=True)
        self.assertEqual([line.split()[0] for line in listing.splitlines()],
                         ['rewrite_transfer_rules_0', 'rewrite_transfer_rules_1'])
        missing = subprocess.run(command + ['does-not-match'], capture_output=True, text=True)
        self.assertEqual(missing.returncode, 2)
        self.assertIn('No matching tests', missing.stderr)

    def test_formatter_requires_fixed_captions(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(build, 'ROOT', Path(tmp)):
            header = Path(tmp)/'src/core/startup/rewrite_formatter.h'
            header.parent.mkdir(parents=True)
            include = '#include "native_initial_labels.h"\n'
            for body in ('', '#ifdef FC_NATIVE_INITIAL_VALUES\n'+include+'#endif\n'):
                header.write_text(body)
                with self.assertRaisesRegex(ValueError, 'fixed engine labels'):
                    build.materialize(Path(tmp)/'build')

    def test_engine_and_standalone_inputs(self):
        modules, headers = sources.windows(), sources.includes()
        cases = list(check.cases())
        self.assertTrue(cases)
        for test in check.EXAMPLES:
            self.assertEqual(sum(name == test for name, *_ in cases), 1)
        self.assertEqual(len(cases), len({case[0] for case in cases}))
        for _name, test, support, _flags in cases:
            self.assertNotIn(test, modules)
            self.assertTrue(set(support) <= set(modules))
            self.assertTrue((sources.ROOT/test).is_file(),test)
        for name in modules + headers:
            self.assertTrue((sources.ROOT/name).is_file(),name)
        with tempfile.TemporaryDirectory() as tmp:
            files = build.materialize(Path(tmp))
            self.assertIn('pcrecomp/LICENSE', files)
            self.assertTrue(all('port/notices/'+n in files for n in build.NOTICE_FILES))
            self.assertFalse(any(n.endswith(('.exe', '.o', '.dll', '.a', 'boot_data.h')) for n in files))

    def test_lists_reject_traversal_and_duplicates(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(sources, 'TOOLS', Path(tmp)):
            for bad in ('../other.c', 'other.c', 'path/other.c', 'src/../other.c', 'src//other.c',
                        'src/./other.c', 'src/a\\other.c', '/src/maps/file.c', 'src/maps/file_test.c',
                        'src/maps/file.c\nsrc/maps/file.c', 'src/a/file.c\nsrc/b/file.c',
                        'src/a/file.c\nsrc/b/FILE.c'):
                (Path(tmp)/'windows.txt').write_text(bad)
                with self.assertRaises(ValueError):
                    sources.windows()
            (Path(tmp)/'windows.txt').write_text('src/maps/file.c\nsrc/math/point.c\n')
            for bad in ('third_party/extra.h', 'src/other/pl_mpeg.h', 'src/header.h\nsrc/other/header.h', 'src/../a.h'):
                (Path(tmp)/'includes.txt').write_text(bad)
                with self.assertRaises(ValueError):
                    sources.includes()
            (Path(tmp)/'includes.txt').write_text('src/maps/file.h\nthird_party/pl_mpeg.h\n')
            self.assertEqual(sources.includes(), ['src/maps/file.h', 'third_party/pl_mpeg.h'])
            test = 'tests/maps/file_test.c'
            support = ['src/math/point.c', 'src/maps/file.c']
            (Path(tmp)/'checks.txt').write_text(' '.join([test, *support]))
            self.assertEqual(list(sources.checks()), [(test, support)])
            for bad in ('', 'tests/../file_test.c', 'tests/file.c', 'src/flat_test.c', test+' ../other.c',
                        test+' src/other.c', test+' src/maps/file.c src/maps/file.c',
                        test+'\ntests/other/file_test.c'):
                (Path(tmp)/'checks.txt').write_text(bad)
                with self.assertRaises(ValueError):
                    list(sources.checks())
            for bad in ('00401000 00 sample\n00401000 00 again\n', '00401020 42 bad\n',
                        '00401000 00 bad-name\n'):
                (Path(tmp)/'entries.txt').write_text(bad)
                with self.assertRaisesRegex(ValueError, 'callback'):
                    sources.entries()


class StartupPlan(unittest.TestCase):
    def test_shifted_audio_range(self):
        src, n = startup.SOUNDS[0]
        with patch.object(startup, 'SOUNDS', ((src+1, n), *startup.SOUNDS[1:])):
            with self.assertRaisesRegex(ValueError, 'Unexpected startup mapping'):
                startup.plan()

    def test_data_map(self):
        parts, effects, reads, pause, total = startup.plan()
        self.assertEqual(len(startup.services()), 200)
        self.assertEqual([len(parts), len(effects), len(reads), len(pause), total],
                         [1, 9, 9, 222, 19569])
        self.assertEqual(sum(n for _, n in effects), 19347)
        self.assertEqual(sum(n for _, _, n in parts), 222)
        self.assertEqual(parts,[(0x400000+startup.DIALOG_RVA,0,len(pause))])
        self.assertEqual([(i,n) for i,_,n in reads],list(startup.SOUNDS))
        self.assertEqual(startup.contract(startup.plan(), startup.services()), startup.IDENTITY)
        # Every asset byte is read once. No asset may touch the command window.
        counts = bytearray(total)
        for src, start, n in reads:
            self.assertTrue(0 <= src < src+n <= startup.IMAGE_SIZE)
            for i in range(start, start+n):
                counts[i] += 1
        self.assertEqual(counts.count(0), len(pause))
        self.assertEqual(max(counts), 1)
        self.assertEqual(counts[parts[-1][1]:effects[0][0]], bytes(len(pause)))
        self.assertEqual(effects[-1][0]+effects[-1][1], total)

    def test_startup_header(self):
        header = startup.header().decode('ascii')
        self.assertEqual([line for line in header.splitlines() if 'initial_data' in line],
                         ['static unsigned char initial_data[19569];'])
        self.assertIn('data_reads[] = {', header)
        self.assertIn(startup.MENU_SHA256, header)
        self.assertIn('#ifndef FC_INSTALLED_DATA', header)
        members = re.findall(r'^#define FC_ENTRY_(\w+) (0x[0-9a-f]+)u$', header, re.M)
        self.assertEqual([(int(pc, 16), name) for name, pc in members],
                         [(pc, name) for pc, (_, name) in sources.entries().items()])

    def test_invalid_audio_ranges(self):
        for ranges in (((0,0),), ((-1,4),), ((100,10),(105,10)), ((startup.IMAGE_SIZE-2,3),)):
            with self.subTest(ranges=ranges), patch.object(startup,'SOUNDS',ranges):
                with self.assertRaisesRegex(ValueError, 'Invalid menu audio range'):
                    startup.plan()

    def test_invalid_services(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(startup, 'TOOLS', Path(tmp)):
            for bad in ('00514425 bad', '00514424 bad\n00514424 bad', '00514424 %%'):
                (Path(tmp)/'services.txt').write_text(bad+'\n')
                with self.assertRaisesRegex(ValueError, 'Invalid'):
                    startup.services()


class BuildBoundary(unittest.TestCase):
    def test_partial_or_misdirected_registries(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(sources, 'TOOLS', Path(tmp)):
            entries = (TOOLS/'entries.txt').read_text(encoding='ascii').splitlines(True)
            (Path(tmp)/'entries.txt').write_text(''.join(entries[1:]))
            with self.assertRaisesRegex(ValueError, 'registry'):
                sources.entries()
        services = startup.services()
        services[0] = (services[0][0], services[1][1])
        with patch.object(startup, 'services', return_value=services):
            with self.assertRaisesRegex(ValueError, 'mapping'):
                startup.header()

    def test_concurrent_archive_arrival(self):
        loader = runpy.run_path(str(sources.ROOT/'port/download-deps.py'))
        with tempfile.TemporaryDirectory() as tmp:
            archive = Path(tmp)/'archive'
            loader['cache_verified'](archive, b'expected')
            loader['cache_verified'](archive, b'expected')
            with self.assertRaisesRegex(ValueError, 'conflicting cache'):
                loader['cache_verified'](archive, b'other')
            self.assertEqual(list(Path(tmp).iterdir()), [archive])
            self.assertEqual(archive.read_bytes(), b'expected')

    def test_missing_and_modified_dependencies_stay_offline(self):
        loader = runpy.run_path(str(sources.ROOT/'port/download-deps.py'))
        with tempfile.TemporaryDirectory() as tmp, patch('urllib.request.urlopen') as connect:
            cache, dest = Path(tmp), Path(tmp)/'out'
            with self.assertRaises(FileNotFoundError):
                loader['stage'](cache, dest, True)
            (cache/loader['PACKAGES'][0][2]).write_bytes(b'changed')
            with self.assertRaisesRegex(ValueError, 'digest mismatch'):
                loader['stage'](cache, dest, True)
            connect.assert_not_called()
            self.assertFalse(dest.exists())

    def test_offline_retry_preserves_work_path(self):
        loader = runpy.run_path(str(sources.ROOT/'port/download-deps.py'))
        with tempfile.TemporaryDirectory() as tmp, patch('urllib.request.urlopen') as connect:
            cache, work = Path(tmp), Path(tmp)/'new output'
            with self.assertRaises(FileNotFoundError):
                build.prepare_output(work, cache, True)
            self.assertFalse(work.exists())
            (cache/loader['PACKAGES'][0][2]).write_bytes(b'changed')
            with self.assertRaisesRegex(ValueError, 'digest mismatch'):
                build.prepare_output(work, cache, True)
            self.assertFalse(work.exists())
            connect.assert_not_called()

    def test_interrupted_download_without_cache(self):
        with tempfile.TemporaryDirectory() as tmp, patch('urllib.request.urlopen',
                side_effect=TimeoutError('interrupted')):
            work = Path(tmp)/'output'
            with self.assertRaises(TimeoutError):
                build.prepare_output(work, work/'downloads', False)
            self.assertFalse(work.exists())

    def test_incomplete_or_changed_archive_set(self):
        loader = runpy.run_path(str(sources.ROOT/'port/download-deps.py'))
        entries = [(name, pin, b'changed') for _, _, name, pin in loader['PACKAGES']]
        with tempfile.TemporaryDirectory() as tmp:
            dest = Path(tmp)/'dependencies'
            for packages in (entries, entries[:-1], list(reversed(entries))):
                with self.assertRaisesRegex(ValueError, 'dependency contents'):
                    loader['unpack'](packages, dest)
                self.assertFalse(dest.exists())

    def test_bad_build_inputs_leave_no_output(self):
        with tempfile.TemporaryDirectory() as tmp:
            base = Path(tmp)
            out = base/'new output'
            for args, reason in (
                (['--work', out], 'offline'),
                (['--cache', base, '--work', base], 'new --work'),
                (['--cache', base,'--work', sources.ROOT/'test'], 'outside'),
                (['--cache', sources.ROOT, '--work', out], 'outside'),
            ):
                proc = subprocess.run([sys.executable, '-B', TOOLS/'build.py',
                                       '--installed-data', *args], cwd=base,
                                      capture_output=True, timeout=15, text=True)
                self.assertEqual(proc.returncode, 1, proc.stderr)
                self.assertIn(reason, proc.stderr)
                self.assertFalse(out.exists())


if __name__ == '__main__':
    unittest.main()
