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


def display_evidence(log, driver, classic):
    backend = re.search(r"^\[screen\] (\w+), renderer ([^,]+), scaling ", log, re.MULTILINE)
    if not backend or backend[1] != driver:
        raise SystemExit(f"UNVERIFIED expected an SDL renderer on {driver}")
    if classic and driver == "cocoa" and backend[2] != "metal":
        print(f"Metal unverified. SDL selected {backend[2]} for classic mode.")

    # SDL sends input in window coordinates. Compare them to the renderer's
    # pixels, independently of the game's 640x480 or 1920x1080 scene target.
    # The first measurement precedes creation of the HD OpenGL context.
    samples = re.findall(r"^video display=.* window=(\d+)x(\d+) output=(\d+)x(\d+) "
                         r"drawable=(\d+)x(\d+)", log, re.MULTILINE)
    for sample in reversed(samples):
        w, h, out_w, out_h, gl_w, gl_h = map(int, sample)
        if min(w, h, out_w, out_h) < 1:
            continue
        if not classic and ((gl_w, gl_h) != (out_w, out_h) or
                            f"scene display={gl_w}x{gl_h} " not in log):
            continue
        print(f"Input {w}x{h}, output {out_w}x{out_h} pixels, scale {out_w/w:.2f} x {out_h/h:.2f}")
        return driver == "cocoa" and out_w > w and out_h > h and out_w*h == out_h*w
    raise SystemExit("UNVERIFIED no matching window and renderer dimensions for this mode")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path, help="trusted native OpenFCEngine build")
    parser.add_argument("install", type=Path, help="English PC installation to read")
    parser.add_argument("--classic", action="store_true",
                        help="exercise 480p with SDL's default renderer (normally Metal on macOS)")
    parser.add_argument("--require-retina", action="store_true",
                        help="require a high-density Cocoa backing surface")
    args = parser.parse_args()
    if sys.platform not in ("darwin", "linux"):
        parser.error("Use a native Linux or macOS build")
    apple = sys.platform == "darwin"
    if args.require_retina and not apple:
        parser.error("--require-retina needs a macOS display")
    with tempfile.TemporaryDirectory(prefix="ofc-probe-") as work:
        tmp = Path(work).resolve()
        copy_data(args.install, tmp)
        exe = tmp / "OpenFCEngine"
        shutil.copyfile(args.executable, exe)
        exe.chmod(0o700)
        logs = tmp / "logs"
        logs.mkdir()
        cache = tmp / ("Library/Caches" if apple else ".cache")
        cache.mkdir(parents=True)
        env = {k: os.environ[k] for k in ("PATH", "TMPDIR", "LANG", "USER") if k in os.environ}
        env.update(HOME=str(tmp), FC_GAME_DIR=str(tmp), FC_RUN=str(logs),
                   SDL_VIDEO_DRIVER="cocoa" if apple else "offscreen",
                   SDL_MAC_BACKGROUND_APP="1", SDL_AUDIO_DRIVER="dummy", KEYS=KEYS,
                   WINDOW_PROBE="1", MENU_TEST="1", STOP="11200")
        if args.classic:
            # Test the SDL-only startup path even on a GL-capable desktop.
            env.update(FC_HD_TEST="0", FC_LIVE_DISPLAY="0")
        else:
            env.update(FC_HD_TEST="21", FC_TEXTURE_TEST="3")
        if not apple:
            env.update(XDG_RUNTIME_DIR=str(tmp), XDG_CACHE_HOME=str(cache))
        try:
            result = subprocess.run([exe, "--probe"], cwd=tmp, env=env, stdout=subprocess.PIPE,
                                    stderr=subprocess.STDOUT, timeout=30)
        except subprocess.TimeoutExpired:
            raise SystemExit("Timed out after 30 seconds. Check the game manually on a disposable copy.")
    log = result.stdout.decode("utf-8", errors="replace")
    for line in log.splitlines():
        if line.startswith(("preview sha256=", "[screen] ", "video display=", "window placement ",
                            "scene ", "texture ready", "appearance freeze",
                            "appearance preview", "appearance comparison", "visit-render ",
                            "visit-end ", "HD details ", "wide totals", "exit=", "startup failed")):
            print(line)
    expected = [
        r"visit-end .*archive=M2c reason=leave .*updates=[1-9]\d* frames=[1-9]\d*",
        r"exit=0 .*close=0",
    ]
    if args.classic:
        expected += [
            r"visit-render .*target=0x0 active=0 wide=0 submitted=0 shown=0",
            r"appearance comparison unavailable reason=original",
        ]
    else:
        expected += [
            r"scene OpenGL=.*target=1920x1080",
            r"visit-render .*target=1920x1080 active=1 wide=1 submitted=[1-9]\d* shown=[1-9]\d* skipped=0 expanded=[1-9]\d*",
            r"appearance preview .*size=1920x1080",
        ]
    failed = [p for p in expected if not re.search(p, log)]
    if result.returncode or failed or "scene fallback:" in log:
        print("Last 20 lines of player output")
        print("\n".join(log.splitlines()[-20:]))
        raise SystemExit(f"Probe failed or timed inputs missed. Exit {result.returncode}, missing {failed}")
    retina = display_evidence(log, env["SDL_VIDEO_DRIVER"], args.classic)
    if retina:
        print("Observed high-density Cocoa backing pixels.")
    elif args.require_retina:
        raise SystemExit("UNVERIFIED no high-density Cocoa sample")
    elif apple:
        print("Retina unverified. No high-density Cocoa sample.")
    if args.classic:
        print("PASS M2c at 640x480, classic gameplay, appearance notice and clean exit")
    else:
        print("PASS M2c at 1920x1080, expanded gameplay, appearance preview and clean exit")


if __name__ == "__main__":
    main()
