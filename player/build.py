#!/usr/bin/env python3
"""Build a standalone Windows player outside the source checkout."""
from argparse import ArgumentParser
from concurrent.futures import ThreadPoolExecutor
from datetime import datetime, timezone
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import runpy
import shutil
import subprocess
import sys
import time

sys.dont_write_bytecode = True
import sources
from sources import ROOT
import startup
from startup import require


TARGET = 'x86_64-w64-mingw32'
CC, AR, RC, STRIP = (TARGET+'-'+tool for tool in ('gcc', 'ar', 'windres', 'strip'))
MINGW_NOTICE = 'MINGW-W64-COPYING.txt'
NOTICE_FILES = (MINGW_NOTICE, 'GCC-COPYING3.txt', 'GCC-RUNTIME.txt', 'MINGW-W64-EXTRA.txt',
                'MINGW-W64-RUNTIME.txt', 'SDL2-COMPONENTS.txt', 'SDL2_ttf-COMPONENTS.txt')
SYSTEM = ('usp10 gdi32 rpcrt4 dinput8 dxguid dxerr8 user32 gdi32 winmm imm32 ole32 '
          'oleaut32 shell32 setupapi version uuid bcrypt psapi opengl32').split()
RUNTIME = Path('port/build/runtime')
EDITION = Path('rgb565/edition')


def digest(path):
    return sha256(path.read_bytes()).hexdigest()


def verify_decoder_notice(binary):
    """Keep the entire permission notice in src/video/movie.c through the final link."""
    credit = b'PL_MPEG - https://github.com/phoboslab/pl_mpeg\n'
    start = binary.find(credit)
    end = binary.find(b'\0', start) if start >= 0 else -1
    expected = '583d00b2bc5514bc9b5840813d819af0c18bf331bfb15a4e65f9db945c900ef2'
    require(0 <= start < end and binary.find(credit, end) == -1 and
            sha256(binary[start:end]).hexdigest() == expected,
            'Missing or changed PL_MPEG decoder notice')


def source_version():
    """Use the checkout identity only for clean Git builds. Archives can set a source date."""
    revision, epoch = 'local', None
    if (ROOT/'.git').exists() and shutil.which('git'):
        def git(*args):
            return subprocess.check_output(['git', *args], text=True, cwd=ROOT, timeout=30).strip()
        if not git('status', '--porcelain'):
            commit, epoch = git('show', '-s', '--format=%H %ct', 'HEAD').split()
            require(re.fullmatch(r'(?:[a-f0-9]{40}|[a-f0-9]{64})', commit),
                    'Invalid Git revision')
            revision = commit
    if epoch is None:
        epoch = os.environ.get('SOURCE_DATE_EPOCH', str(int(time.time())))
    return revision, int(epoch)


def materialize(work):
    """Use only the declared engine inputs. Keep the compiler away from stale outputs."""
    inputs = {}

    def copy(name, dest=None):
        path = ROOT/name
        require(path.resolve() == path and path.is_file(), f'Missing or linked source {name}')
        target = work/(dest or name)
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(path, target)
        inputs[str(name)] = digest(target)

    # Startup and formatted output compile in separate translation units.
    # The formatter must see the same captions without a prior boot include.
    formatter = (ROOT/'src/core/startup/rewrite_formatter.h').read_bytes()
    require(b'#include "native_initial_labels.h"' in formatter and
            b'FC_NATIVE_INITIAL_VALUES' not in formatter,
            'Expected the independent source checkout with fixed engine labels')
    for name in sources.windows()+sources.includes()+['src/platform/notices.rc']:
        copy(Path(name))
    for name in sources.runtime():
        copy(Path('pcrecomp/runtime')/name, RUNTIME/name)
    for name in ('LICENSE', 'NOTICE', 'pcrecomp/LICENSE'):
        copy(Path(name))
    for name in NOTICE_FILES:
        copy(Path('port/notices')/name, Path('port/stage/licenses')/name if name == MINGW_NOTICE else None)
    return inputs


def prepare_output(work, cache, offline):
    """A missing or invalid dependency must leave the requested output available for a retry."""
    require(not work.exists(), 'Choose a new --work directory')
    downloader = runpy.run_path(str(ROOT/'port/download-deps.py'))
    internal = cache.is_relative_to(work)
    packages = downloader['fetch'](cache, offline, store=not internal)
    work.mkdir(parents=True, mode=0o700, exist_ok=False)
    if internal:
        for name, _, data in packages:
            downloader['cache_verified'](cache/name, data)
    deps = work/'port/deps'
    downloader['unpack'](packages, deps)
    sdl, ttf = (deps/name for name in ('SDL2-2.32.10', 'SDL2_ttf-2.24.0'))
    folder = work/'port/stage/licenses'
    folder.mkdir(parents=True, exist_ok=True)
    for base, name in ((sdl,'SDL2'), (ttf,'SDL2_ttf')):
        shutil.copyfile(base/'LICENSE.txt', folder/(name+'-LICENSE.txt'))
    archives = {name: pin for _, _, name, pin in downloader['PACKAGES']}
    return sdl/TARGET, ttf/TARGET, archives


def compile_all(work, jobs, files, dest, flags, options=lambda _: []):
    """Parallelize compilation but preserve source order for archive and link steps."""
    out = work/dest
    out.mkdir(parents=True, exist_ok=True)
    objects = [dest/file.with_suffix('.o').name for file in files]
    require(len({obj.name.casefold() for obj in objects}) == len(files) > 0,
            'Duplicate or missing compiler inputs')

    def compile_one(pair):
        src, obj = pair
        return subprocess.run([CC, *flags, *options(src.name), '-c', src, '-o', obj],
                              cwd=work, capture_output=True, timeout=180)

    # Report any compiler diagnostics in a stable order.
    with ThreadPoolExecutor(max_workers=jobs) as pool:
        for result in pool.map(compile_one, zip(files, objects)):
            sys.stdout.buffer.write(result.stdout)
            sys.stderr.buffer.write(result.stderr)
            result.check_returncode()
    return objects


def build(work, cache, jobs, offline, version, strip=False):
    """All paths under work are disposable. No compiler outputs go into the checkout."""
    revision, epoch = version
    require(re.fullmatch(r'[0-9a-f]{12}|[0-9a-f]{40}|[0-9a-f]{64}|local', revision),
            'Invalid source identity')
    day = datetime.fromtimestamp(epoch, timezone.utc).date().isoformat()
    title = f'OpenFCEngine | {day} | {revision[:12]}'
    os.environ.update(LC_ALL='C', TZ='UTC', SOURCE_DATE_EPOCH=str(epoch))
    require(work.is_absolute() and cache.is_absolute() and
            not work.resolve().is_relative_to(ROOT) and not cache.resolve().is_relative_to(ROOT),
            'Choose output and cache paths outside the source checkout')
    tools = [CC, AR, RC] + ([STRIP] if strip else [])
    for tool in tools:
        require(shutil.which(tool), 'Compiler tool missing: '+tool)
    data = startup.header()
    generated = sources.adapters()
    sdl, ttf, archives = prepare_output(work, cache, offline)
    print(title, flush=True)
    inputs = materialize(work)
    generators = ['tools/entry_points.py', 'tools/pause_resource.py', 'port/download-deps.py',
                  'player/build.py', 'player/sources.py', 'player/startup.py']
    lists = ['player/'+name+'.txt' for name in
             ('entries','windows','includes','services','runtime')]
    inputs.update({name: digest(ROOT/name) for name in generators+lists})
    (work/EDITION).mkdir(parents=True)
    (work/EDITION/'boot_data.h').write_bytes(data)
    for filename, text in generated.items():
        (work/EDITION/filename).write_bytes(text.encode('ascii'))

    def run(*command):
        subprocess.run(command, cwd=work, check=True, timeout=180)

    prefix = f'-ffile-prefix-map={work}=/build'
    host = ['-std=gnu17', '-O1', '-DSDL_MAIN_HANDLED', '-I'+str(work/RUNTIME/'recomp32'),
            '-I'+str(work/RUNTIME/'win32hle'), '-I'+str(sdl/'include'), '-I'+str(sdl/'include/SDL2'),
            '-I'+str(ttf/'include'), '-include', work/RUNTIME/'win32hle/winport.h', prefix]
    library = Path('port/build/libwin32hle.a')
    platform = [RUNTIME/n for n in sources.runtime() if n.endswith('.c')]
    units = compile_all(work, jobs, platform, Path('port/build/objects'), host)
    run(AR, 'rcs', library, *units)

    flags = ['-std=gnu17', '-O0', '-g1', prefix, '-fwrapv', '-fno-strict-aliasing',
             '-DRECOMP_TRACE', '-Isrc', '-Iport/build/runtime/recomp32', '-I'+str(EDITION),
             '-include', 'recomp_funcs.h']
    calls = [EDITION/n for n in generated if n.endswith('.c')]
    adapters = compile_all(work, jobs, calls, EDITION, flags, sources.options)
    rc_flags = ['-DFC_MINGW_NOTICE']
    resource = EDITION/'notices.o'
    run(RC, *rc_flags, '-i', 'src/platform/notices.rc', '-O', 'coff', '-o', resource)

    host += ['-DFC_COMPILED_BOOT', '-Isrc', '-Ithird_party', '-I'+str(EDITION),
             f'-DFC_PC_APP_BUILD_TITLE="{title}"', '-g1', '-mwindows', '-static']
    host.append('-DFC_INSTALLED_DATA')
    files = [Path(n) for n in sources.windows()]
    # This player links the complete native model producer. Alternate
    # producers keep the full camera snapshot unless they opt in.
    engine = compile_all(work, jobs, files, EDITION/'host', host,
                         lambda name: ['-DFC_NATIVE_MODEL_PASS'] if name == 'wide.c' else [])
    temporary = work/'player.tmp'
    run(CC, '-g1', '-mwindows', *engine, *adapters, resource, '-L'+str(sdl/'lib'), '-L'+str(ttf/'lib'),
        '-static-libgcc', '-Wl,--no-insert-timestamp', '-Wl,-Map,'+str(EDITION/'rewrite.map'),
        '-static', work/library, '-lSDL2_ttf', '-lSDL2', '-lwinpthread', '-lm',
        *('-l'+name for name in SYSTEM), '-o', temporary.name)
    if strip:
        run(STRIP, '--strip-all', temporary.name)
    binary = temporary.read_bytes()
    notices = [work/'LICENSE', work/'NOTICE', work/'pcrecomp/LICENSE', *(work/'port/notices').glob('*.txt'),
               *(work/'port/stage/licenses').glob('*.txt')]
    require(all(p.read_bytes() in binary for p in notices), 'Missing component notice')
    verify_decoder_notice(binary)
    require(b'installed startup data sha256=' in binary, 'Incorrect data loader')
    report = dict(schema=3, title=title, stripped=strip, archives=archives,
                  source_commit=revision if len(revision) in (40, 64) else None,
                  tools={tool:digest(Path(shutil.which(tool))) for tool in tools},
                  adapters={n:sha256(t.encode('ascii')).hexdigest() for n,t in generated.items()}, input='installed',
                  source_date=epoch, windows_inputs=inputs, compiler=subprocess.check_output(
                      [CC,'--version'], text=True).splitlines()[0],
                  notices={str(p.relative_to(work)):digest(p) for p in notices},
                  menu_sha256=None,
                  startup_header=sha256(data).hexdigest(),
                  bytes=len(binary),
                  sha256=sha256(binary).hexdigest())
    (work/'build.json').write_text(json.dumps(report, indent=2, sort_keys=True)+'\n')
    output = work/'OpenFCEngine.exe'
    temporary.rename(output)
    print('At launch, keep the original English FCopLAPD.exe beside the player.')
    print(report['sha256'], output, flush=True)
    return report


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('--work', type=Path, required=True, help='new output directory outside this checkout')
    parser.add_argument('--cache', type=Path, help='external SDL archive directory')
    parser.add_argument('--strip', action='store_true', help='remove debugging metadata from the player')
    parser.add_argument('--fetch', action='store_true', help='download missing pinned SDL dependencies')
    parser.add_argument('--jobs', '-j', type=int, default=8, choices=range(1,17))
    parser.add_argument('--installed-data', action='store_true', required=True,
                        help='read nine menu sounds from FCopLAPD.exe at launch')
    args = parser.parse_args()
    os.umask(0o077)
    try:
        work = args.work.resolve()
        cache = args.cache.resolve() if args.cache else work/'downloads'
        require(not work.is_relative_to(ROOT) and not cache.is_relative_to(ROOT),
                'Choose output and cache paths outside the source checkout')
        require(args.cache or args.fetch, 'Supply an offline --cache or choose --fetch')
        require(not work.exists(), 'Choose a new --work directory')
        build(work, cache, args.jobs, not args.fetch, source_version(), args.strip)
    except (OSError, ValueError, OverflowError, subprocess.SubprocessError) as exc:
        hint = 'Choose a fresh --work directory for the next build.\n' if args.work.exists() else ''
        parser.exit(1, f'Build failed: {exc}\n{hint}')


if __name__ == '__main__':
    main()
