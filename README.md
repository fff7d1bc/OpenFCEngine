# OpenFCEngine

OpenFCEngine is an open-source reimplementation of the *Future Cop: L.A.P.D.*
engine. It keeps the original game's structural, load-bearing bugs intact
while addressing some of the shortcomings and bugs that don't affect
gameplay.

The project began with reverse engineering using
[PCRecomp](https://github.com/sp00nznet/pcrecomp), which translated the
original executable's x86 code into C and provided a playable reference.
Recorded playthroughs and automated tests helped preserve the game's timing,
controls and behavior as the engine was rebuilt in stages.

The translated game routines were replaced with native C implementations
before the [first public commit](https://github.com/fff7d1bc/OpenFCEngine/commit/dc76b78db3188cd59265b046216cad52c0224e01).
Earlier releases used a modified [PCRecomp runtime](port/notices/PCRecomp-LICENSE.txt).
The game logic is now written in Rust. C handles desktop services such
as audio playback and file access. The engine builds and runs independently
of PCRecomp.

The original game files aren't included. You'll need **your own copy of
the English Windows release** to play.

## Project status

**Crime War and Precinct Assault are fully playable**, including local
split-screen. The engine follows the timing of the original 1998 Windows
release tick for tick at 37.5 updates per second. Longtime players and
speedrunners have finished all eight Crime War missions and found they
could still play from muscle memory. Thanks to everyone who tested the
game, shared their replays and helped get the controls and timing right.

## Getting started

The [prebuilt executable](https://github.com/fff7d1bc/OpenFCEngine/releases/latest)
is for Windows x64. On Linux and macOS you can
[build the engine natively](#build-from-source).

Put `OpenFCEngine.exe` next to `FCopLAPD.exe` and run `OpenFCEngine.exe`.
Keep the original EXE around for its nine menu sounds. To upgrade from
v0.3.0, replace only `OpenFCEngine.exe`. Keep `OpenFCEngine-profile` for
saves and settings, `OpenFCEngine-replays` for recordings and `controls.txt`
for keyboard bindings. Older builds may reject new recordings that include
LAN play or in-game keyboard shortcuts.

For **custom maps** in single-player or split-screen, copy compiled PC
Precinct Assault maps to `mods/custom_missions` in the game folder.
Select **Map** until **Custom** appears. **Refresh** rescans the folder.

**Experimental LAN play** supports two players on the six original
Precinct Assault maps. Use the same build on both computers and a trusted
local network. Open **Network** on both computers. Choose **Host Lobby**
on one and **Join Lobby** on the other. Enter the host's displayed IP
address without a port. Pick your weapons and select **Ready** on both.
The game uses UDP port 32998. Internet play isn't available yet.

## Modernization

Even with all the visual enhancements turned on, *Future Cop* plays by
the same rules it did in 1998.
Widescreen lets you see more of the map, but the game still uses the
same 28-tile activation range as in 4:3. Switching to 16:9 or 16:10
won't wake enemies sooner or change which targets you can lock on to.

In **Preferences > Display**, choose **480p Original** for the 640×480
software renderer. HD uses the GPU at 720p, 1080p or 2160p in 4:3, 16:9
or 16:10. The **Classic** HD preset keeps the original textures, shadows
and centered HUD. **Enhanced** upscales world textures 4×, adds dynamic
lighting and shadows that follow the terrain, and moves the HUD to the
screen edges in widescreen.

The new menus and remappable gamepad controls work at every resolution.
The Mini Gun's muzzle flash was visible on PlayStation, but a bug in
the 1998 Windows release could hide it even in the middle of the screen.
It's back in 480p Original, Classic and Enhanced. Both HD presets also
fix cases where walls showed through moving lifts or parts of a target
obscured its own explosion. In local play with HD available, open
**Pause > Compare Appearance** to see the same frame in Original and HD.
Press **P** to save the current view or **Shift+P** to save both to
`OpenFCEngine-screenshots`.

Keeping the original activation range means some distant objects can
still pop into view. Burning debris can still sink into the ground, too.
In one replay, moving the debris back to ground level changed the
sequence of random numbers and left the player with less health later
in the fight, even with identical inputs.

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
directory or point `FC_GAME_DIR` at that directory. The offline
[gameplay examples](tests/README.md) show how a tank picks a turn
and how damage works. They run without the game files.
