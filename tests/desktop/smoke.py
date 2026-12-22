"""Optional M2c smoke test using an isolated copy of the user's English PC data."""
import argparse
from pathlib import Path
import os
import re
import shutil
import subprocess
import sys
import tempfile

# Scripted menu events. Dismiss opening, start, pause, compare appearance,
# return, leave mission, quit and confirm. These timings depend on the host.
KEYS = (
    "600:1b:1,700:1b:0,1750:100:484:130,2000:1:1,2120:1:0,"
    "4400:1b:1,4550:1b:0,4900:28:1,4960:28:0,5080:28:1,5140:28:0,"
    "5400:d:1,5500:d:0,6300:1b:1,6400:1b:0,6750:28:1,6830:28:0,"
    "7000:d:1,7100:d:0,8650:100:157:130,8850:1:1,8980:1:0,"
    "9300:26:1,9400:26:0,9620:d:1,9730:d:0"
)


def find_entry(folder, name, optional=False):
    matches = [p for p in folder.iterdir() if p.name.casefold() == name.casefold()]
    if not matches and optional:
        return None
    if len(matches) != 1 or matches[0].is_symlink():
        raise SystemExit(f"Expected one non-symlink entry named {name}")
    return matches[0]


def copy_data(install, tmp):
    missions = find_entry(install, "missions")
    target = tmp / "missions"
    target.mkdir()
    for folder, dest, files in (
        (install, tmp, ("FCopLAPD.exe", "febmp.bin")),
        (missions, target, ("GlblData", "Legal_E.BMP", "M2c", "LdGrf.BMP", "Load.BMP")),
    ):
        for name in files:
            src = find_entry(folder, name, optional=name in ("LdGrf.BMP", "Load.BMP"))
            if src is None:
                continue
            if not src.is_file():
                raise SystemExit(f"Expected a regular file for {name}")
            shutil.copyfile(src, dest / name)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path, help="trusted native OpenFCEngine build")
    parser.add_argument("install", type=Path, help="English PC installation to read")
    args = parser.parse_args()
    if sys.platform not in ("darwin", "linux"):
        parser.error("Use a native Linux or macOS build")
    with tempfile.TemporaryDirectory(prefix="ofc-probe-") as work:
        tmp = Path(work).resolve()
        copy_data(args.install, tmp)
        exe = tmp / "OpenFCEngine"
        shutil.copyfile(args.executable, exe)
        exe.chmod(0o700)
        logs = tmp / "logs"
        logs.mkdir()
        apple = sys.platform == "darwin"
        cache = tmp / ("Library/Caches" if apple else ".cache")
        cache.mkdir(parents=True)
        env = {k: os.environ[k] for k in ("PATH", "TMPDIR", "LANG", "USER") if k in os.environ}
        env.update(HOME=str(tmp), FC_GAME_DIR=str(tmp), FC_RUN=str(logs),
                   SDL_VIDEODRIVER="cocoa" if apple else "offscreen",
                   SDL_MAC_BACKGROUND_APP="1", SDL_AUDIODRIVER="dummy", KEYS=KEYS,
                   WINDOW_PROBE="1", MENU_TEST="1", STOP="11200", FC_HD_TEST="21", FC_TEXTURE_TEST="3")
        if not apple:
            env.update(XDG_RUNTIME_DIR=str(tmp), XDG_CACHE_HOME=str(cache))
        try:
            result = subprocess.run([exe, "--probe"], cwd=tmp, env=env, stdout=subprocess.PIPE,
                                    stderr=subprocess.STDOUT, timeout=30)
        except subprocess.TimeoutExpired:
            raise SystemExit("Timed out after 30 seconds. Check the game manually on a disposable copy.")
    log = result.stdout.decode("utf-8", errors="replace")
    for line in log.splitlines():
        if line.startswith(("preview sha256=", "scene ", "texture ready", "appearance freeze",
                            "appearance preview", "appearance comparison", "visit-render ",
                            "visit-end ", "HD details ", "wide totals", "exit=", "startup failed")):
            print(line)
    expected = [
        r"scene OpenGL=.*target=1920x1080",
        r"visit-render .*target=1920x1080 active=1 wide=1 submitted=[1-9]\d* shown=[1-9]\d* skipped=0 expanded=[1-9]\d*",
        r"appearance preview .*size=1920x1080",
        r"visit-end .*archive=M2c reason=leave",
        r"exit=0 .*close=0",
    ]
    failed = [p for p in expected if not re.search(p, log)]
    if result.returncode or failed or "scene fallback:" in log:
        print("Last 20 lines of player output")
        print("\n".join(log.splitlines()[-20:]))
        raise SystemExit(f"Probe failed or timed inputs missed. Exit {result.returncode}, missing {failed}")
    print("PASS M2c at 1920x1080, expanded gameplay, appearance preview and clean exit")


if __name__ == "__main__":
    main()
