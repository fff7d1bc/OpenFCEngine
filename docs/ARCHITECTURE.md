# Engine architecture

The SDL entry point in [`boot.c`](../src/core/boot.c) calls
[`fc_game_main`](../rust/src/app.rs) in the Rust static library. Rust owns
the session, from checking the installation to shutting down the devices.
[Startup](../rust/src/stock_ffi/launch.rs) uses `FCopLAPD.exe` only as a
data file for nine menu sound effects. It checks the file size and the
digest of the [nine sound samples](../rust/src/sound_bank/layout.rs).
Two files can differ elsewhere and pass the same check. The engine
never runs the original code.

## Where a change belongs

| Area | Entry points |
| --- | --- |
| Menus and saves | The [front end](../rust/src/frontend.rs) remembers menu choices across missions. [Profiles](../rust/src/profile.rs) manage settings and progress. [Platform code](../src/platform/profile_files.c) replaces files on disk. |
| Mission data | The [catalogue](../rust/src/catalogue_ffi/delivery.rs) routes [archive data](../rust/src/stream.rs) to individual loaders. The [script interpreter](../rust/src/scripts.rs) runs mission programs. |
| Actors and AI | The [class table](../rust/src/catalogue/actors.rs) supplies initial handlers. [Dispatch](../rust/src/actors_ffi/delivery.rs) follows the current handler to rules such as [tank routing](../rust/src/actors/vehicle/route.rs) or [Sky Captain's strategy](../rust/src/flight/strategy.rs). |
| Player controls | [Input](../rust/src/input.rs) maps controls to actions. The [pilot's turn](../rust/src/player/turn.rs) coordinates [movement](../rust/src/movement.rs), [targeting](../rust/src/targeting.rs) and [firing](../rust/src/weapons/player.rs). |
| Sound | [Game audio](../rust/src/audio.rs) starts voices and moves their sources. The [mixer](../rust/src/mixer.rs) advances playback on the [device clock](../src/audio/audio_device.c). |
| Recordings | [Capture](../rust/src/capture.rs) queues rows for the writer. The [reader](../rust/src/replay_ffi/reader.rs) feeds a [recording](REPLAYS.md) through the mission loop. |
| LAN play | [Commands](../rust/src/lan/commands.rs) determine which inputs take effect on each turn. The [socket adapter](../rust/src/lan_ffi/socket.rs) owns the connection to the [platform](../src/platform/lan.c). |

## One mission tick

[`visit`](../rust/src/mission_ffi/flow.rs) loads a mission, runs `play` and
releases the mission on exit. Both pilots share one world. An ordinary
tick passes through five stages.

1. `start_tick` processes window events and collects timing and player
   actions. The [mission clock](../rust/src/mission/flow/frame.rs) targets
   37.5 updates per second, eight units on a 300 Hz clock.
   A replay can replace the timing and actions. In [LAN play](../rust/src/lan_ffi/play.rs)
   the host supplies the turn both machines simulate.
2. [`advance`](../rust/src/actors_ffi/tick.rs) updates script timers, selects
   [active actors](../rust/src/actors/active.rs), processes commands and
   broadcasts the update. Region triggers, health checks and effects follow.
3. The [scene](../rust/src/tactical/scene.rs) prepares the cameras, collects
   contacts once, then draws and submits each view in player order.
4. Actors receive nearest-contact notifications. The engine services
   [spawn requests](../rust/src/actors/orders/spawns.rs), runs
   [scheduled rules](../rust/src/schedule.rs) and [frees retired actors](../rust/src/actors/storage.rs).
   A spawn queued by a scheduled rule waits until at least the next tick.
5. `play` updates sound, checks shortcuts and handles results and pause
   requests before presenting the frame.

Callbacks can change the elapsed time between stages. In the
[tick test](../tests/gameplay/missions/mission_tick_test.c), timers start
with a step of 8. The spawn pass sees 7 and the rule scheduler sees 3.
The second rule has 3 units left, so it reaches zero and waits. Reusing
the initial `DELTA` of 8 would test its condition immediately.

## Camera views and window refreshes

A [muzzle flash](../rust/src/render/player/flash.rs) picks a random frame
before clipping. In the tick test, both pilots fire and each camera sees
only one flash. The two views still consume four numbers from the
[gameplay random stream](../rust/src/random.rs) before the next actor spawns.

The [software renderer](../rust/src/render/software.rs) and
[HD decoder](../rust/src/render/decoder.rs) share the same draw list.
HD preserves each camera's draw order and texture pages for two
[backends](../rust/src/render_ffi/presentation/backend.rs).
[SDL GPU](../rust/src/render_ffi/gpu.rs) uses Vulkan on Windows and
Linux or Metal on macOS. [OpenGL](../rust/src/render_ffi/gl.rs) is a
separate fallback. Both backends keep their rendering state in Rust.
The [C binding](../src/rendering/gpu/scene_gpu.c) checks SDL layouts
and supplies SPIR-V or Metal shader source to SDL GPU.

An [SDL refresh](../rust/src/sdl_ffi/screen/present.rs) reuses the current
frame. Running the camera pass again would make gameplay depend on how
often the window repaints.

## Record keys and callbacks

Some records still use the original field layouts. OpenFCEngine
[allocates its own storage](../rust/src/records/storage.rs) for the
world, mission heap and drawing buffers. A 32-bit key selects a page
and a byte offset in this live storage. [`Records`](../rust/src/records.rs)
checks the range on each access and translates the key to a native address.
[`Actor::health`](../rust/src/actors.rs) reads a signed 16-bit value at
[offset 28](../rust/src/actors/fields.rs) from the start of the actor's record.

A callback can free an actor and reuse its key before returning. Work
intended for the original actor needs the full runtime ID as well.
`ActorIdentity::resolve` checks that the occupant still matches. The
mission's actor number is a separate selector used by scripts.

## Rust and C

The [crate root](../rust/src/lib.rs) selects modules for the player, Rust
unit tests or the `module-tests` library linked to C fixtures. Modules
ending in `_ffi` connect rules to live services. Actor dispatch stays in
Rust. The menu sound loader lends a buffer to the C function
[`fc_read_at`](../src/platform/data_stream.c) for each read. Rust
[verifies and retains](../rust/src/sound_bank_ffi.rs) the complete bank.

Synchronous calls can re-enter the same subsystem on the game thread.
Waiting for the caller to release [shared state](../rust/src/exclusive.rs)
would deadlock. [`with_pilot`](../rust/src/bindings.rs) copies the pilot's
identity and releases the roster before calling the action.

[Test a change](../tests/README.md) includes runnable examples and desktop
checks. [Contributing](../CONTRIBUTING.md) covers preparing a patch.
