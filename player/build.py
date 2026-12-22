"""Generate the desktop player inputs and the Windows release receipt for CMake."""
from argparse import ArgumentParser
from datetime import datetime, timezone
from hashlib import sha256
import json
import os
from pathlib import Path
import re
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
MINGW_NOTICE = 'MINGW-W64-COPYING.txt'
NOTICE_FILES = (MINGW_NOTICE, 'GCC-COPYING3.txt', 'GCC-RUNTIME.txt', 'MINGW-W64-EXTRA.txt',
                'MINGW-W64-RUNTIME.txt', 'SDL2-COMPONENTS.txt', 'SDL2_ttf-COMPONENTS.txt')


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


def engine_inputs():
    """Keep the original inventory and fixed-caption checks before compilation."""
    formatter = (ROOT/'src/core/startup/rewrite_formatter.h').read_bytes()
    require(b'#include "native_initial_labels.h"' in formatter and
            b'FC_NATIVE_INITIAL_VALUES' not in formatter,
            'Expected the independent source checkout with fixed engine labels')
    files = sources.engine()+sources.includes()+['src/platform/notices.rc']
    files += ['vendor/pcrecomp/runtime/'+name for name in sources.runtime()]
    files += ['LICENSE', 'NOTICE', 'vendor/pcrecomp/LICENSE']
    files += ['port/notices/'+name for name in NOTICE_FILES]
    for name in files:
        path = ROOT/name
        require(path.resolve() == path and path.is_file(), f'Missing or linked source {name}')
    return files


def save(path, data):
    if not path.is_file() or path.read_bytes() != data:
        path.write_bytes(data)


def plan():
    engine_inputs()
    for variable, names in [('engine', sources.engine()), ('runtime', sources.runtime())]:
        print(f'set({variable}')
        for name in names:
            if name.endswith('.c'):
                prefix = 'vendor/pcrecomp/runtime/' if variable == 'runtime' else ''
                print('    '+prefix+name)
        print(')')
    for name in sources.adapters():
        path = '"${generated}/'+name+'"'
        if name.endswith('.c'):
            print('list(APPEND adapters '+path+')')
        if flags := sources.options(name):
            print('set_source_files_properties('+path+' PROPERTIES COMPILE_OPTIONS "'+';'.join(flags)+'")')


def generate(folder):
    folder.mkdir(exist_ok=True, parents=True)
    save(folder/'boot_data.h', startup.header())
    for name, text in sources.adapters().items():
        save(folder/name, text.encode('ascii'))


def title(folder):
    revision, epoch = source_version()
    day = datetime.fromtimestamp(epoch, timezone.utc).date().isoformat()
    title = f'OpenFCEngine | {day} | {revision[:12]}'
    save(folder/'build_title.h', f'#define FC_PC_APP_BUILD_TITLE "{title}"\n'.encode('ascii'))


def windows_receipt(folder, configuration):
    """Check linked contents before recording a successful Windows build."""
    exe = folder/'OpenFCEngine.exe'
    binary = exe.read_bytes()
    revision, epoch = source_version()
    title = (folder/'generated/build_title.h').read_text().split('"')[1]
    require(title.encode('ascii') in binary and title.endswith(' | '+revision[:12]),
            'The source revision changed during compilation. Rebuild the player.')
    verify_decoder_notice(binary)
    require(b'installed startup data sha256=' in binary, 'Missing installed-data loader')
    resources = (ROOT/'src/platform/notices.rc').read_text(encoding='ascii')
    paths = re.findall(r'^\w+\s+RCDATA\s+"([^"]+)"', resources, re.M)
    notices = {}
    for name in paths:
        data = (folder/name).read_bytes()
        require(data and data in binary, 'Missing notice '+name)
        notices[name] = sha256(data).hexdigest()
    info = dict(schema=4, title=title, stripped=configuration=='Release', input='installed',
                source_commit=None if revision=='local' else revision, source_date=epoch,
                menu_sha256=None, notices=notices, bytes=len(binary), sha256=sha256(binary).hexdigest(),
                startup_header=digest(folder/'generated/boot_data.h'))
    save(folder/'build.json', (json.dumps(info, indent=2, sort_keys=True)+'\n').encode())


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('mode', choices=['plan','generate','title','windows-receipt'])
    parser.add_argument('folder', type=Path)
    parser.add_argument('--config', default='')
    args = parser.parse_args()
    if args.mode == 'plan':
        plan()
    elif args.mode == 'generate':
        generate(args.folder)
    elif args.mode == 'title':
        title(args.folder)
    else:
        windows_receipt(args.folder, args.config)
