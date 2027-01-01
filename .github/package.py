"""Package a verified desktop build. Only explicitly named files may ship."""

import argparse
from datetime import datetime, timezone
import gzip
import hashlib
import os
from pathlib import Path
import re
import subprocess
import tarfile
import tempfile
import zipfile


WINDOWS = "windows-x86_64"
ELF_MACHINES = {"linux-x86_64": 62, "linux-aarch64": 183}
LINUX_LIBRARIES = {"libc.so.6", "libm.so.6", "libgcc_s.so.1", "libcrypto.so.3"}


def check_linux(path, target):
    with path.open("rb") as stream:
        header = stream.read(20)
    if header[:6] != b"\x7fELF\x02\x01" or int.from_bytes(header[18:20], "little") != ELF_MACHINES[target]:
        raise ValueError(f"Expected a 64-bit {target} executable")

    # Inspect the stripped file without loading it or resolving indirect dependencies.
    info = subprocess.check_output(
        ["readelf", "--wide", "--dynamic", "--version-info", path],
        env={**os.environ, "LC_ALL": "C"}, text=True)
    needed = set(re.findall(r"\(NEEDED\).*?\[(.*?)\]", info))
    if "libc.so.6" not in needed or not needed <= LINUX_LIBRARIES or "(RUNPATH)" in info or "(RPATH)" in info:
        raise ValueError(f"Review Linux libraries and search paths: {sorted(needed)}")
    versions = {tuple(map(int, v)) for v in re.findall(r"\bGLIBC_(\d+)\.(\d+)", info)}
    if not versions or max(versions) > (2, 35):
        raise ValueError("Check Linux compatibility with glibc 2.35")


def write_linux(archive, target, build, epoch):
    with tempfile.TemporaryDirectory() as work:
        stripped = Path(work) / "OpenFCEngine"
        subprocess.run(["strip", "--strip-unneeded", "-o", stripped, build / stripped.name], check=True)
        check_linux(stripped, target)
        with archive.open("wb") as raw, gzip.GzipFile(filename="", mode="wb", fileobj=raw, mtime=epoch) as compressed:
            with tarfile.open(fileobj=compressed, mode="w") as tar:
                for path, mode in ((stripped, 0o755), (build / "LICENSES.txt", 0o644)):
                    entry = tarfile.TarInfo(path.name)
                    entry.mtime = epoch
                    entry.mode = mode
                    entry.size = path.stat().st_size
                    if not entry.size:
                        raise ValueError(f"Empty {path.name}")
                    with path.open("rb") as source:
                        tar.addfile(entry, source)


def package(target, build):
    # The generated header identifies both the source revision and LAN game rules.
    header = (build / "generated/build_title.h").read_bytes()
    revision, timestamp = subprocess.check_output(
        ["git", "show", "-s", "--format=%H %ct", "HEAD"], text=True).split()
    stamp = datetime.fromtimestamp(int(timestamp), timezone.utc)
    title = f"OpenFCEngine | {stamp.date()} | {revision[:12]}".encode("ascii")
    player = build / ("OpenFCEngine.exe" if target == WINDOWS else "OpenFCEngine")
    if title not in header or title not in player.read_bytes():
        raise ValueError("Player does not match the checked-out revision")

    dist = build / "dist"
    dist.mkdir(exist_ok=True)
    if target == WINDOWS:
        # Windows notices are embedded in the EXE and checked by player/verify.py.
        archive = dist / f"OpenFCEngine-{target}.zip"
        with zipfile.ZipFile(archive, "w") as packed:
            entry = zipfile.ZipInfo(player.name, stamp.timetuple()[:6])
            entry.external_attr = 0o100755 << 16
            packed.writestr(entry, player.read_bytes(), compress_type=zipfile.ZIP_DEFLATED)
    else:
        archive = dist / f"OpenFCEngine-{target}.tar.gz"
        write_linux(archive, target, build, int(timestamp))
    return archive, hashlib.sha256(header).hexdigest()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("target", choices=[WINDOWS, *ELF_MACHINES])
    parser.add_argument("build", type=Path)
    args = parser.parse_args()
    archive, identity = package(args.target, args.build)
    print("identity=" + identity)
    print("sha256=" + hashlib.sha256(archive.read_bytes()).hexdigest())
