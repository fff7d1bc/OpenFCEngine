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


def check_session_logs(exe, tmp, env):
    """Missing game files let us exercise real startup before opening a window."""
    empty = tmp / "missing data"
    empty.mkdir()
    logs = empty / "OpenFCEngine-logs"

    def launch(*args):
        run = subprocess.run([exe, *args], cwd=tmp, env=dict(env, FC_GAME_DIR=str(empty)),
                             capture_output=True, timeout=10)
        if run.returncode != 66:
            raise SystemExit(f"Unexpected result from missing-data launch: {run.returncode}")
        return run

    probe = launch("--probe")
    if b"startup failed " not in probe.stderr or logs.exists():
        raise SystemExit("A probe must keep diagnostics on stderr")
    normal = launch()
    files = list(logs.glob("pc-*/session.log"))
    if len(files) != 1 or os.fsencode(files[0]) not in normal.stdout:
        raise SystemExit("The terminal did not identify the new session log")
    text = files[0].read_bytes()
    if not text.startswith(b"engine sha256=") or b"startup failed " not in text:
        raise SystemExit("Missing startup diagnostics in the saved session")
    # A linked log root must not redirect a write or hide the failure.
    saved = logs.rename(empty / "saved")
    logs.symlink_to(saved, target_is_directory=True)
    blocked = launch()
    if b"startup failed " not in blocked.stderr or list(saved.iterdir()) != [saved / files[0].parent.name]:
        raise SystemExit("A blocked log directory must leave stderr usable")


def display_evidence(log, driver, classic, renderer):
    backend = re.search(r"^\[screen\] (\w+), renderer ([^,]+), scaling ", log, re.MULTILINE)
    if not backend or backend[1] != driver:
        raise SystemExit(f"UNVERIFIED expected an SDL renderer on {driver}")
    if classic and driver == "cocoa" and backend[2] != "metal":
        print(f"Metal unverified. SDL selected {backend[2]} for classic mode.")
    if not classic:
        if backend[2] == "gpu":
            ready = re.search(r"^scene GPU ready driver=(vulkan|metal) device=.+ "
                              r"pipelines=[1-9]\d* ms=[\d.]+ format=(MSL|SPIR-V)$", log, re.MULTILINE)
            if not ready or (ready[1],ready[2]) not in (("metal","MSL"),("vulkan","SPIR-V")):
                raise SystemExit("UNVERIFIED missing or mismatched GPU driver and shader format")
            actual = ready[1]
        elif backend[2] == "opengl" and re.search(r"scene OpenGL=.*target=1920x1080", log):
            actual = "opengl"
        else:
            raise SystemExit("UNVERIFIED missing HD renderer")
        if renderer and renderer != actual:
            raise SystemExit(f"UNVERIFIED requested {renderer}, got {actual}")
        print(f"HD renderer {actual}")

    # SDL sends input in window coordinates. Compare them to the renderer's
    # pixels, independently of the game's 640x480 or 1920x1080 scene target.
    # The first measurement can precede creation of the HD context.
    samples = re.findall(r"^video display=.* window=(\d+)x(\d+) output=(\d+)x(\d+) "
                         r"drawable=(\d+)x(\d+)", log, re.MULTILINE)
    for sample in reversed(samples):
        w, h, out_w, out_h, draw_w, draw_h = map(int, sample)
        if min(w, h, out_w, out_h) < 1:
            continue
        if not classic and ((draw_w, draw_h) != (out_w, out_h) or
                            f"scene display={draw_w}x{draw_h} " not in log):
            continue
        print(f"Input {w}x{h}, output {out_w}x{out_h} pixels, scale {out_w/w:.2f} x {out_h/h:.2f}")
        return driver == "cocoa" and out_w > w and out_h > h and out_w*h == out_h*w
    raise SystemExit("UNVERIFIED no matching window and renderer dimensions for this mode")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path, help="trusted native OpenFCEngine build")
    parser.add_argument("install", type=Path, help="English PC installation to read")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--classic", action="store_true",
                      help="exercise 480p with SDL's default renderer (normally Metal on macOS)")
    mode.add_argument("--renderer", choices=("vulkan", "metal", "opengl"),
                      help="require this HD renderer, fail if the game falls back")
    mode.add_argument("--require-default-gpu", action="store_true",
                      help="leave the renderer unset and require Metal on macOS or Vulkan on Linux")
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
            if args.renderer:
                env["OPENFC_RENDERER"] = args.renderer
        if not apple:
            env.update(XDG_RUNTIME_DIR=str(tmp), XDG_CACHE_HOME=str(cache))
        try:
            check_session_logs(exe, tmp, env)
            result = subprocess.run([exe, "--probe"], cwd=tmp, env=env, stdout=subprocess.PIPE,
                                    stderr=subprocess.STDOUT, timeout=30)
        except subprocess.TimeoutExpired as error:
            print((error.stdout or b"").decode("utf-8", errors="replace"), file=sys.stderr)
            raise SystemExit("Timed out after 30 seconds. Check the game manually on a disposable copy.")
        if (tmp / "OpenFCEngine-logs").exists():
            raise SystemExit("The scripted visit created a player log")
    log = result.stdout.decode("utf-8", errors="replace")
    try:
        check_visit(args, log, result.returncode, env["SDL_VIDEO_DRIVER"])
    except SystemExit:
        # SDL can log the actual shader compiler error long before the
        # game falls back to another renderer and exits successfully.
        print(log, file=sys.stderr)
        raise


def check_visit(args, log, returncode, driver):
    for line in log.splitlines():
        if "Couldn't create renderer" in line or line.startswith(("engine sha256=", "preview sha256=", "[screen] ", "video display=", "window placement ",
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
            r"visit-render .*target=1920x1080 active=1 wide=1 submitted=[1-9]\d* shown=[1-9]\d* skipped=0 expanded=[1-9]\d*",
            r"appearance preview .*size=1920x1080",
        ]
    failed = [p for p in expected if not re.search(p, log)]
    if returncode or failed or "scene fallback:" in log:
        raise SystemExit(f"Probe failed or timed inputs missed. Exit {returncode}, missing {failed}")
    expected_renderer = args.renderer
    if args.require_default_gpu:
        expected_renderer = "metal" if driver == "cocoa" else "vulkan"
    retina = display_evidence(log, driver, args.classic, expected_renderer)
    if retina:
        print("Observed high-density Cocoa backing pixels.")
    elif args.require_retina:
        raise SystemExit("UNVERIFIED no high-density Cocoa sample")
    elif driver == "cocoa":
        print("Retina unverified. No high-density Cocoa sample.")
    if args.classic:
        print("PASS M2c at 640x480, classic gameplay, appearance notice and clean exit")
    else:
        print("PASS M2c at 1920x1080, expanded gameplay, appearance preview and clean exit")


if __name__ == "__main__":
    main()
