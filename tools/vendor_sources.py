"""Recreate or audit the unmodified upstream source subsets. No network operations."""
import argparse
import hashlib
from pathlib import Path, PurePosixPath
import re
import tarfile

PACKAGES = {
    'SDL2': ('SDL2-2.32.10', '5f5993c530f084535c65a6879e9b26ad441169b3e25d789d83287040a9ca5165'),
    'SDL2_ttf': ('SDL2_ttf-2.24.0', '0b2bf1e7b6568adbdbc9bb924643f79d9dedafe061fa1ed687d1d9ac4e453bfd'),
}
TREES = {
    'SDL2': '766b2f298df5839e862484fc75545ab80e5495b2885fc52199c17a6eed4f186c',
    'SDL2_ttf': 'd642b97b512c0b110350ae91fe7359c5ae6bbc71a33693f1e6d0a3ace27cf2ec',
}
# These are release-specific inputs, not a generic C/C++ filter. HarfBuzz reads
# configure.ac and two Makefile.sources files even for a normal CMake build.
OMIT = (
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

def import_source(src, vendor):
    paths = {}
    for package, (name, pin) in PACKAGES.items():
        path = src / (name+'.tar.gz')
        if digest(path.read_bytes()) != pin:
            raise ValueError('Upstream checksum mismatch '+str(path))
        paths[package] = path
    vendor.mkdir(parents=True, exist_ok=False)
    for package, path in paths.items():
        name = PACKAGES[package][0]
        with tarfile.open(path,'r:gz') as archive:
            for entry in archive:
                if entry.isdir():
                    continue
                rel = PurePosixPath(entry.name).relative_to(name)
                if '..' in rel.parts or '\\' in str(rel):
                    raise ValueError('Unexpected path '+str(rel))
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
    args=parser.parse_args()
    if args.import_from:
        import_source(args.import_from,args.vendor)
    for folder in PACKAGES:
        tree,count,size=tree_digest(args.vendor/folder)
        print(folder,tree,count,'files',size,'bytes')
        if tree != TREES[folder]:
            parser.error('Local source tree differs from the reviewed import for '+folder)
if __name__=='__main__':
    main()
