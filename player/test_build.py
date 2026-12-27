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
import sources
import startup
import vendor_sources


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

    def test_plain_c_sources(self):
        # The desktop player links C directly. No generated game code or
        # external runtime is needed to configure a source archive.
        with patch.object(sys, 'stdout', new_callable=StringIO) as output:
            build.plan()
        self.assertEqual(output.getvalue().split(), ['set(engine', *sources.engine(), ')'])
        self.assertEqual(set(sources.engine()),
                         {str(p.relative_to(sources.ROOT).as_posix()) for p in (sources.ROOT/'src').rglob('*.c')
                          if p.name != 'scene_gpu.c'})

    def test_actor_index_links(self):
        # A shared callback can have many classes but only one implementation.
        rows = '1 0 00000015 fc_sky_captain_method\n2 direct 00000015 fc_sky_captain_method\n3 1 00000015 fc_sky_captain_method\nchecked 2 1 0\n'
        with tempfile.TemporaryDirectory() as tmp, patch.object(check, 'ROOT', Path(tmp)), \
                patch.object(sources, 'engine', return_value=['src/ai/example.c']):
            file = Path(tmp)/'src/ai/example.c'
            file.parent.mkdir(parents=True)
            body = 'uint32_t fc_sky_captain_method(FcActorMessage message) {}\n'
            comments = ('uint32_t fc_sky_captain_method(FcActorMessage message);\n/*\n' + body + '*/\n//' + body
                        + 'char *s = "uint32_t fc_sky_captain_method(FcActorMessage message) {";\n')
            file.write_text(comments + 'uint32_t /* example */\nfc_sky_captain_method(FcActorMessage message)\n{\n}\n')
            index = check.actor_index(rows)
            self.assertEqual(index.count('src/ai/example.c:8'), 3)
            lines = index.splitlines()
            self.assertEqual(lines[0].index('Definition'), lines[1].index('src/ai/example.c:8'))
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

    def test_view_calls(self):
        views = sources.ROOT/'src/rendering/view'
        terrain = (views/'terrain.c').read_text()
        wide = (sources.ROOT/'src/rendering/opengl/wide.c').read_text()
        self.assertIn('fc_wide_terrain(', (views/'scene_view.c').read_text())
        self.assertIn('fc_draw_terrain(z,x,table,basis);', wide)
        self.assertIn('fc_shadow_begin(z,x,table);', terrain)
        self.assertIn('fc_admit_model(source,attributes,groups);', wide)

    def test_mission_index(self):
        catalog = ('37 0 00000015 fc_sky_captain_method\n18 direct 00000015 fc_sky_captain_method\n'
                   '98 setup 00000062 fc_load_actor_fire_config\nchecked 1 1 1\n')
        records = ('mission\nCact 4 98 fc_load_actor_fire_config\nCsac 4 98 catalog\n'
                   'Cact 6 100 catalog\nCact 7 18 catalog\nCact 6 37 catalog\nscanned 5')
        with tempfile.TemporaryDirectory() as tmp, patch.object(check, 'ROOT', Path(tmp)), \
                patch.object(sources, 'engine', return_value=['src/rules.c']):
            (Path(tmp)/'src').mkdir()
            (Path(tmp)/'src/rules.c').write_text('static int fc_load_actor_fire_config(const FcActorResource *item) {}\n'
                                                'uint32_t fc_sky_captain_method(FcActorMessage message) {}\n')
            lines = check.actor_index(catalog + records, mission=True).splitlines()
            self.assertEqual(lines[1].split(), ['Cact', '4', '98', 'setup', '00000062',
                                                 'fc_load_actor_fire_config', 'src/rules.c:1'])
            self.assertEqual(lines[2].split()[:3], ['Csac', '4', '98'])
            for line in lines[2:5]:
                self.assertIn('no catalog callback', line)
            self.assertEqual(lines[3].split()[1], '6*')
            self.assertEqual(lines[5].split(), ['Cact', '6*', '37', '0', '00000015',
                                                 'fc_sky_captain_method', 'src/rules.c:2'])
            for row in (1, 5):
                self.assertEqual(lines[0].index('Callback'), lines[row].index('00'))
                self.assertEqual(lines[0].index('Entry'), lines[row].index('fc_'))
                self.assertEqual(lines[0].index('Definition'), lines[row].index('src/rules.c:'))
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
        listing = subprocess.check_output(command + ['capture'], text=True)
        self.assertEqual([line.split()[0] for line in listing.splitlines()],
                         ['native_capture_policy_rules', 'rewrite_capture_layout', 'capture_scores'])
        missing = subprocess.run(command + ['does-not-match'], capture_output=True, text=True)
        self.assertEqual(missing.returncode, 2)
        self.assertIn('No matching tests', missing.stderr)

    def test_fixed_captions(self):
        for file, captions in (
            ('core/startup/native_initial_geometry.h', ('FC_GEOMETRY_TITLE', 'FC_GEOMETRY_CONSOLE')),
            ('core/startup/native_initial_language.h', ('FC_MENU_CONNECTION',)),
        ):
            body = (sources.ROOT/'src'/file).read_text()
            self.assertIn('#include "native_initial_labels.h"', body)
            for caption in captions:
                self.assertIn(caption, body)

    def test_engine_and_standalone_inputs(self):
        modules, headers = sources.engine(), sources.includes()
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
        files = build.engine_inputs()
        self.assertIn('port/notices/PCRecomp-LICENSE.txt', files)
        self.assertIn('src/platform/posix_digest.h', headers)
        self.assertEqual([p for p in files if 'pcrecomp' in p.casefold()], ['port/notices/PCRecomp-LICENSE.txt'])
        self.assertIn('src/audio/menu_sound_layout.h', headers)
        self.assertEqual(len(files), len(set(files)))
        self.assertTrue(all('port/notices/'+n in files for n in build.NOTICE_FILES))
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
        self.assertEqual([line for line in header.splitlines() if 'initial_data' in line],
                         ['static unsigned char initial_data[19347];'])
        self.assertIn('data_reads[] = {', header)
        self.assertIn(startup.MENU_SHA256, header)
        reads = [(int(s, 16), int(o), int(n)) for s,o,n in
                 re.findall(r'\{(0x[0-9a-f]+),\s*(\d+),\s*(\d+)\}', header)]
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
        expected = {'LICENSE', 'NOTICE', 'port/notices/PCRecomp-LICENSE.txt',
                    'port/stage/licenses/SDL3-LICENSE.txt', 'port/stage/licenses/SDL3_ttf-LICENSE.txt',
                    'port/stage/licenses/'+build.MINGW_NOTICE}
        expected.update('port/notices/'+n for n in build.NOTICE_FILES if n != build.MINGW_NOTICE)
        self.assertEqual(len(resources), 12)
        self.assertEqual(set(resources), expected)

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
            self.assertEqual(path.stat().st_mtime_ns, first)


if __name__ == '__main__':
    unittest.main()
