#!/usr/bin/env python3
"""Stage pinned upstream SDL packages for the Windows host."""
import hashlib
import io
import os
from pathlib import Path
import tarfile
import tempfile
import urllib.request

PACKAGES = (
    ('SDL', 'release-2.32.10', 'SDL2-devel-2.32.10-mingw.tar.gz',
     '83a5d74012311edc3c0d40ea6faecbe57ad692aa033fa5dc273cc937e3938ff2'),
    ('SDL_ttf', 'release-2.24.0', 'SDL2_ttf-devel-2.24.0-mingw.tar.gz',
     '3a09e0a967ad53eca3ff2701de4d0df3369c0368739a1088a78d9d74908ef2c3'),
)


def cache_verified(path, data):
    """Expose complete bytes only, including when another build fills the same cache."""
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as stream:
        temp = Path(stream.name)
        try:
            stream.write(data)
            stream.close()
            try:
                os.link(temp, path)
            except FileExistsError:
                if path.is_symlink() or path.read_bytes() != data:
                    raise ValueError(f'conflicting cache entry: {path}') from None
        finally:
            temp.unlink(missing_ok=True)


def fetch(cache, offline, *, store=True):
    """Check all requested archives before unpacking either one."""
    packages = []
    for repo, tag, name, pin in PACKAGES:
        path = cache / name
        if path.is_symlink():
            raise ValueError(f'linked dependency: {path}')
        if path.exists():
            data = path.read_bytes()
        else:
            if offline:
                raise FileNotFoundError(path)
            url = f'https://github.com/libsdl-org/{repo}/releases/download/{tag}/{name}'
            with urllib.request.urlopen(url, timeout=60) as response:
                data = response.read()
        if hashlib.sha256(data).hexdigest() != pin:
            raise ValueError(f'digest mismatch: {path}')
        if store and not path.exists():
            cache_verified(path, data)
        packages.append((name, pin, data))
    return packages


def unpack(packages, dest):
    """Keep extraction tied to the exact two checked packages, in order."""
    expected = [(name, pin) for _, _, name, pin in PACKAGES]
    if ([(name, pin) for name, pin, _ in packages] != expected or
            any(hashlib.sha256(data).hexdigest() != pin for _, pin, data in packages)):
        raise ValueError('unexpected dependency contents')
    for name, pin, data in packages:
        with tarfile.open(fileobj=io.BytesIO(data), mode='r:gz') as archive:
            archive.extractall(dest, filter='data')
        print(name, pin)


def stage(cache, dest, offline):
    unpack(fetch(cache, offline), dest)


if __name__ == '__main__':
    port = Path(__file__).resolve().parent
    stage(port/'downloads', port/'deps', os.environ.get('FC_OFFLINE') == '1')
