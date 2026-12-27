#!/usr/bin/env python3
"""Verify a stripped Windows release against a clean source checkout."""
from argparse import ArgumentParser
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import subprocess

import build
from startup import header, require


SYSTEM_DLLS = frozenset('''
    advapi32 bcrypt gdi32 imm32 kernel32 msvcrt ole32 oleaut32 opengl32
    rpcrt4 setupapi shell32 user32 usp10 version winmm
'''.split())


def verify_imports(image):
    """Use the cross-toolchain to inspect the PE file without executing it."""
    report = subprocess.check_output(
        [build.TARGET + '-objdump', '-p', image], text=True,
        env=dict(os.environ, LC_ALL='C'), timeout=30)
    require('file format pei-x86-64' in report and
            re.search(r'^Subsystem\s+00000002\s', report, re.M),
            'Expected an x64 Windows GUI program')
    imports = re.findall(r'^\s*DLL Name:\s*(\S+)', report, re.M)
    require(imports, 'No Windows imports found')
    for lib in imports:
        name = lib.lower()
        require(name.endswith('.dll') and
                (name[:-4] in SYSTEM_DLLS or re.fullmatch(r'api-ms-win-crt-[a-z]+-l1-1-0\.dll', name)),
                f'Unexpected DLL dependency: {lib}')


def verify(work):
    image = work/'OpenFCEngine.exe'
    info = json.loads((work/'build.json').read_bytes())
    binary = image.read_bytes()
    revision, epoch = build.source_version()
    require(revision != 'local' and info['source_commit'] == revision and
            info['source_date'] == epoch and info['title'].endswith(' | ' + revision[:12])
            and info['title'].encode('ascii') in binary, 'Build and Git revision differ')
    require(info['stripped'] and len(binary) == info['bytes'] and
            sha256(binary).hexdigest() == info['sha256'], 'Unexpected executable')
    require(info['input'] == 'installed' and info['menu_sha256'] is None and
            info['startup_header'] == sha256(header()).hexdigest() and
            b'installed startup data sha256=' in binary, 'Unexpected startup data')
    verify_imports(image)
    build.verify_decoder_notice(binary)
    resources = (build.ROOT/'src/platform/notices.rc').read_text(encoding='ascii')
    paths = set(re.findall(r'^\w+\s+RCDATA\s+"([^"]+)"', resources, re.M))
    require({'LICENSE', 'NOTICE', 'port/notices/PCRecomp-LICENSE.txt'} <= paths == info['notices'].keys(),
            'Incomplete license inventory')
    for name in paths:
        data = (work/name).read_bytes()
        require(data and sha256(data).hexdigest() == info['notices'][name]
                and data in binary, f'Missing or changed notice: {name}')
    print(info['title'], info['sha256'], flush=True)


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('work', type=Path, help='output directory of the Windows build')
    args = parser.parse_args()
    try:
        verify(args.work.resolve())
    except (OSError, KeyError, ValueError, subprocess.SubprocessError) as error:
        parser.exit(1, f'Release check failed: {error}\n')
