"""Recreate or audit the unmodified upstream source subsets. No network operations."""
import argparse
import hashlib
from pathlib import Path, PurePosixPath
import re
import shutil
import tarfile

PACKAGES = {
    'SDL3': ('SDL3-3.4.22', '60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427'),
    'SDL3_ttf': ('SDL3_ttf-3.2.2', '63547d58d0185c833213885b635a2c0548201cc8f301e6587c0be1a67e1e045d'),
}
TREES = {
    'SDL3': '8879827ba52697c4ddf67645a667b81793fc9e8d9db913d5d1abbcad19b44b71',
    'SDL3_ttf': 'b303fe086730b93be37898d6b8e8323c172017ea6b3b13c48064a592e67d40d3',
}
# The SDL3_ttf source release omits the external libraries. Keep the two
# reviewed font trees, including their notice files, from the older release.
FONT_RELEASE = ('SDL2_ttf-2.24.0', '0b2bf1e7b6568adbdbc9bb924643f79d9dedafe061fa1ed687d1d9ac4e453bfd')
FONTS = {
    'freetype': '0d895bef82f17fad50523232dc31a1590d99a0f6f59d46143ccca1a186f8865e',
    'harfbuzz': '7cdf590ed0d537ea961cca7e339f4008d7924fac80b89f83abf81bac0ab4d2ad',
}

# These are release-specific inputs, not a generic C/C++ filter. HarfBuzz reads
# configure.ac and two Makefile.sources files even for a normal CMake build.
OMIT = (
    'examples', 'src/test', 'src/hidapi/documentation', 'AGENTS.md', 'CLAUDE.md',
    'test', 'visualtest', 'docs', 'VisualC', 'VisualC-GDK', 'VisualC-WinRT',
    'Xcode', 'Xcode-iOS', 'android-project', 'android-project-ant', 'Android.mk',
    'acinclude', 'aclocal.m4', 'autogen.sh', 'build-scripts', 'configure', 'configure.ac',
    'compile', 'config.guess', 'config.sub', 'depcomp', 'install-sh', 'ltmain.sh', 'missing',
    'Makefile.am', 'Makefile.in', 'Makefile.os2', 'Makefile.minimal', 'Makefile.pandora',
    'Makefile.w32', 'mingw', 'glfont.c', 'showfont.c', 'release_checklist.md',
    'src/hidapi/testgui', 'src/main/winrt/SDL2-WinRTResource_BlankCursor.cur',
    'external/Get-GitModules.ps1', 'external/download.sh',
    'external/harfbuzz/README',  # Upstream symlink to the retained README.md.
    'external/harfbuzz/perf', 'external/harfbuzz/docs', 'external/harfbuzz/src/wasm/sample',
    'external/harfbuzz/.ci', 'external/harfbuzz/.circleci',
    'external/freetype/docs/oldlogs', 'external/freetype/docs/markdown',
    'external/freetype/builds/amiga', 'external/freetype/builds/atari',
)
LEGAL = re.compile('licen[cs]e|copying|copyright|notice|authors', re.I)

def digest(data):
    return hashlib.sha256(data).hexdigest()

def keep(path):
    if LEGAL.search(path.name):
        return True
    if path.name in ('.gitmodules', '.gitignore', '.gitattributes'):
        return False
    return not any(path == f or f in path.parents for f in OMIT_PATHS)
OMIT_PATHS = set(map(PurePosixPath, OMIT))

def check_text(path, data):
    if b'\x00' in data:
        raise ValueError('Binary input '+str(path))
    data.decode('utf-8')

def check_fonts(external):
    if external.is_symlink():
        raise ValueError('Linked font directory '+str(external))
    for font, pin in FONTS.items():
        if tree_digest(external/font)[0] != pin:
            raise ValueError('Unexpected font source '+font)

def import_source(src, vendor, font_source=None):
    if font_source:
        check_fonts(font_source)
    inputs = list(PACKAGES.items())
    if not font_source:
        inputs.append(('SDL3_ttf', FONT_RELEASE))
    paths = []
    for package, (name, pin) in inputs:
        path = src / (name+'.tar.gz')
        if digest(path.read_bytes()) != pin:
            raise ValueError('Upstream checksum mismatch '+str(path))
        paths.append((package, name, path))
    vendor.mkdir(parents=True, exist_ok=False)
    for package, name, path in paths:
        with tarfile.open(path,'r:gz') as archive:
            for entry in archive:
                if entry.isdir():
                    continue
                rel = PurePosixPath(entry.name).relative_to(name)
                if '..' in rel.parts or '\\' in str(rel):
                    raise ValueError('Unexpected path '+str(rel))
                if name == FONT_RELEASE[0] and not (
                        len(rel.parts) > 2 and rel.parts[0] == 'external' and rel.parts[1] in FONTS):
                    continue
                if not keep(rel):
                    continue
                if not entry.isfile():
                    raise ValueError('Unexpected type '+str(rel))
                data = archive.extractfile(entry).read()
                check_text(rel, data)
                dest = vendor/package/rel
                dest.parent.mkdir(parents=True, exist_ok=True)
                with dest.open('xb') as f:
                    f.write(data)
                dest.chmod(0o755 if entry.mode&0o111 else 0o644)
    external = vendor/'SDL3_ttf/external'
    if font_source:
        for font in FONTS:
            shutil.copytree(font_source/font, external/font, symlinks=True)
    check_fonts(external)

def tree_digest(directory):
    if not directory.is_dir() or directory.is_symlink():
        raise ValueError('Missing source directory '+str(directory))
    tree = hashlib.sha256()
    count = size = 0
    for p in sorted(directory.rglob('*'),key=lambda f:f.relative_to(directory).as_posix()):
        if p.is_symlink():
            raise ValueError('Unexpected symlink '+str(p))
        if p.is_dir():
            continue
        data = p.read_bytes()
        name = p.relative_to(directory).as_posix()
        check_text(name, data)
        tree.update((digest(data)+'  '+name+'\n').encode())
        count += 1
        size += len(data)
    if not count:
        raise ValueError('Empty source directory '+str(directory))
    return tree.hexdigest(), count, size

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('vendor',type=Path)
    parser.add_argument('--import-from',type=Path,help='Import from preverified local release sources into a new directory')
    parser.add_argument('--font-source', type=Path,
                        help='Reuse reviewed freetype and harfbuzz folders under this external directory')
    args=parser.parse_args()
    if args.font_source and not args.import_from:
        parser.error('--font-source requires --import-from')
    if args.import_from:
        import_source(args.import_from,args.vendor,args.font_source)
    for folder in PACKAGES:
        tree,count,size=tree_digest(args.vendor/folder)
        print(folder,tree,count,'files',size,'bytes')
        if tree != TREES[folder]:
            parser.error('Local source tree differs from the reviewed import for '+folder)
if __name__=='__main__':
    main()
