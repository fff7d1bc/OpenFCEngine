# OpenFCEngine

OpenFCEngine is an open-source reimplementation of the 1998 Windows game
*Future Cop: L.A.P.D.* The [game logic](docs/ARCHITECTURE.md) is written
entirely in Rust and targets the original 37.5 updates per second.

My goal was for someone who played the game in 1998 to pick it up today
and still play from muscle memory, even in 4K widescreen.

You'll need **your own copy of the English Windows release** to
[play](#getting-started). The original game files aren't included.
You can explore the engine and
[try a small gameplay experiment](CONTRIBUTING.md#test-one-decision)
without them.

## Project status

**Single-player and local split-screen are feature-complete.** Play all
eight Crime War missions solo or in split-screen co-op. Precinct Assault
supports solo play against Sky Captain, local split-screen and two-player
LAN matches on all six original maps and custom maps. Work continues on
bug fixes, quality-of-life improvements and optional enhancements.

Longtime players and speedrunners have finished Crime War in OpenFCEngine.
Some said it all came back to them. I used their replays to
[test both rewrites](#project-history) against full campaign runs.

## Improvements over the original

### Graphics

- Switch between **640×480 software rendering** and **HD** at 720p,
  1080p or 2160p (4K). HD supports 4:3, 16:9 and 16:10, even in
  split-screen. Keep the HUD centered or move it to the screen edges.
- Upscale world textures **2× or 4×**, with optional sharpening at 4×.
  Texture filtering and 4× MSAA can be enabled separately.
- **Dynamic lighting** follows missiles down the street. Explosions,
  burning wrecks and the X1-Alpha's police lights illuminate nearby surfaces.
- **Shadows** follow the terrain as tanks drive up ramps. Helicopters
  cast lighter shadows than tanks.

### Controls, maps and replays

- **Full controller support** in menus and gameplay. Connect a gamepad
  at any time and use it alongside the keyboard and mouse. Remap buttons
  and configure movement, turning and strafing independently for each stick.
- **Record and replay** Crime War missions and Precinct Assault matches.
  Watch them later at 0.25× to 4× speed, step through a fight frame by
  frame, add bookmarks and notes or share a replay with a friend.
- Each player can pick a starting camera, cycle through just their
  favorite views and prevent missions from switching cameras.
- Play **custom Precinct Assault maps** without replacing the originals.
- Host a **two-player LAN match** with a full screen for each player.
  Choose from all 15 weapons and play a rematch without reconnecting.
  Either player can record the match and watch it offline.

### Engine

- Native builds for **Windows, Linux and macOS** with high-DPI support.
- Vulkan on Windows and Linux, Metal on macOS and an OpenGL fallback
  on all three platforms.
- The Mini Gun's muzzle flash, visible on PlayStation but missing from
  the original Windows release, is back at every resolution. HD also
  fixes cases where walls showed through moving lifts or parts of a
  target obscured its own explosion.

## Getting started

Download and extract the [release](https://github.com/fff7d1bc/OpenFCEngine/releases/latest)
for your system.

| System | Download |
| --- | --- |
| Windows x86_64 | `OpenFCEngine-windows-x86_64.zip` |
| Linux x86_64 | `OpenFCEngine-linux-x86_64.tar.gz` |
| Linux aarch64 (ARM64) | `OpenFCEngine-linux-aarch64.tar.gz` |

The Linux builds require glibc 2.35 or later and `libcrypto.so.3`.
On macOS, [build from source](#build-from-source).

Copy `OpenFCEngine.exe` (`OpenFCEngine` on Linux and macOS) into the game
directory next to `FCopLAPD.exe`. Keep all the original game files in
place and launch OpenFCEngine. It reads nine menu sound effects from
`FCopLAPD.exe` and never runs it. Both the installed executable and the
copy on the original English CD work.

In **Preferences > Display**, choose **480p Original** for the 640×480
software renderer. HD uses the GPU. The **Classic** HD preset keeps the
original textures, shadows and centered HUD. **Enhanced** adds 4× texture
upscaling, dynamic lighting, terrain-following shadows and a widescreen
HUD. You can adjust each setting individually.

You can create **custom Precinct Assault maps** with
[FC3DEditor](https://github.com/BahKooJ/FC3DEditor), a level editor built
in Unity. Copy compiled PC maps to `mods/custom_missions` in the game
folder and select **Map** until **Custom** appears. **Refresh** rescans
the folder. You can record and replay custom matches in all three modes.

**LAN play** works on a trusted local network. Open **Network** and
choose **Host Lobby** on one computer.
On the other, choose **Join Lobby** and enter the host's name or local IP
address without a port. The host picks the map and team. For custom maps,
install the same file on both computers. The filenames can differ. Pick
your weapons and select **Ready** on both. The game uses UDP port 32998.

Use the same build if possible. If the builds differ, both players can
choose **Play Anyway** when prompted. The match ends if the games fall
out of sync. Different LAN protocols and mismatched maps still block play.
Older versions may require an exact build match.

## Modernization

Even with all the visual enhancements turned on, *Future Cop* plays by
the same rules it did in 1998. Widescreen lets you see more of the map
without extending the original 28-tile activation range. Enemies don't
wake up sooner and your weapons lock on at the same distance as in 4:3.
It also means some distant objects can still pop into view.

Burning debris can still sink into the ground. When I tried moving it
back to ground level, the sequence of random numbers changed. In one
replay, the player ended up with less health later in the fight even
though the inputs were identical.

## Project history

I started reverse engineering the Windows version with
[PCRecomp](https://github.com/sp00nznet/pcrecomp). It translated the
original executable's x86 code into C, giving me a playable reference.
By the [first public commit](https://github.com/fff7d1bc/OpenFCEngine/commit/dc76b78db3188cd59265b046216cad52c0224e01),
native C code had replaced all the translated game routines. I removed
the last dependencies on the [PCRecomp runtime](LICENSES/PCRecomp-LICENSE.txt)
before rewriting the game logic in Rust. Rust also handles rendering
and audio mixing. C connects parts of the engine to SDL and the
operating system.

I got in touch with the *Future Cop: L.A.P.D.* community through the
[Discord link in FC3DEditor's README](https://github.com/BahKooJ/FC3DEditor#links).
A handful of players there were kind enough to test OpenFCEngine,
send me replays and report bugs.

Those [replays](docs/REPLAYS.md) made both rewrites practical. Once
someone recorded a difficult fight, I could see how each new build
handled it without asking them to play it again.

A recording preserves player inputs, random number seeds, timing and
even how much mission data reached the game between script calls. The
whole simulation runs again during playback. If a friendly tank pushed
you out of the way, that tank has to get there and push you again.

I used those recordings to compare builds automatically across all
eight Crime War missions. In one speedrun, the winning attempts alone
accounted for 32,127 [gameplay records](docs/REPLAYS.md#comparing-two-runs).
The C and Rust engines agreed on every one.

One Griffith Park replay helped me track down a bug in the Rust
rewrite. On tick 831, a guard took a different route. Both engines
approximated distance, but combining the axes in a different order
changed when the guard started braking. The resulting
[regression test](rust/src/actors/patrol/tests.rs#L232) runs without
the original game files.

## Reporting a problem

Include the window title, operating system and steps to reproduce the
problem. Attach `OpenFCEngine-logs/<session>/session.log` from the affected
run, or both logs for LAN play. If you recorded the match, include the
replay from `OpenFCEngine-replays`. For visual glitches, press **F8** during
play to save a frame report beside the log. Use **F9** if you've assigned
**F8** to a game action.

## Build from source

- A 64-bit C and C++ toolchain (GCC or Clang, MinGW-w64 on Windows)
- Rust and Cargo (tested with Rust 1.100.1)
- CMake 3.21+ (3.24+ on macOS)
- Ninja
- Python 3.10+ (build-time code generation, standard library only)
- `glslc` for Vulkan on Linux and Windows (optional)

For a Windows build, install the `x86_64-pc-windows-gnu` Rust target.

On Linux, you'll also need `pkg-config` and development files for OpenSSL,
OpenGL, X11/GLX or Wayland/EGL, and your audio backend (ALSA, PulseAudio
or PipeWire). Clang typically links against GCC's `libgcc` and `libstdc++`.

SDL3, SDL3_ttf, FreeType and HarfBuzz are bundled in [`vendor/`](vendor/).
You can build offline without the original game files.

```sh
cmake --preset native
cmake --build --preset native
```

On Linux and macOS, copy `build/native/OpenFCEngine` into the game
directory or point `FC_GAME_DIR` at that directory.

## Working on the engine

The [architecture guide](docs/ARCHITECTURE.md) follows one game tick
from player input to the screen. The [gameplay examples](tests/README.md)
let you change how a tank picks a turn or how damage works and see which
tests catch it.

GitHub Actions runs Rust unit tests and linked engine checks without
the game files. [Full-match replay comparisons](docs/REPLAYS.md#comparing-two-runs)
run separately with the original game data and players' recordings.
See [Contributing](CONTRIBUTING.md) for how to test a change.
