# Test a change

Run the commands from the repository root. Use a disposable checkout if
you want to try the edits. The gameplay examples work offline without
the game files, SDL, a display or speakers.

## Follow one game tick

Start at [`play`](../rust/src/mission_ffi/flow.rs#L215). Each turn
starts with input and calls [`advance`](../rust/src/actors_ffi/tick.rs#L73).
In ordinary play, [`begin`](../rust/src/actors_ffi/tick.rs#L29) advances
timers, processes pending commands and sends the update to active actors.
Health and effects follow. The engine prepares each player's view before
handling spawn requests and running mission rules.

An actor can disappear during a callback. A new one can take its slot
before the callback returns. [`with_pilot`](../rust/src/bindings.rs#L158)
looks up the current pilot and releases the roster before running the
callback. Try the [slot reuse test](../rust/src/lifetime.rs#L342) to see
what happens to an old reference.

```sh
cargo test --manifest-path rust/Cargo.toml --locked --offline old_callbacks_cannot_touch_a_reused_slot
```

## Find the code behind an actor

On Linux or macOS, use Python 3.12 or later, a C11 compiler and a native
Rust toolchain with Cargo. Put the installed tools on your path. The
script builds the Rust library and small C programs in a temporary directory.
No CMake step is needed for these commands.

```sh
python3 -B player/check.py --actors
python3 -B player/check.py --examples
```

The first command lists the handlers by class and points at their
definitions. The second runs the rules with invented inputs and shows the
decisions. To run just one example, append a name from the table to
`--examples`. Try `python3 -B player/check.py --examples route_policy`.

If you have the Windows game, add a mission path to `--actors`. For
example, replace the path here with your Urban Jungle file.

```sh
python3 -B player/check.py --actors ~/Games/FutureCopLAPD/missions/Conft
```

Compare `Csac` 18 with `Cact` 4. Why does one have a handler and the
other say `setup`? The `3` in the turret's slot column tells you which
callback it uses. Its weapon key also happens to be 3. That's a separate
field in the mission data, omitted from this listing. It refers to `Cact` 4.

* **Mission records** describe what a mission can use. `Cact` 4 loads
  a weapon definition through [the fire configuration loader](../rust/src/weapons/config.rs).
  A [`Csac` template](../rust/src/actors/orders/templates.rs) can
  supply many actors over the course of a match.
* **A live actor** has its own ID, position and state. A later actor can
  occupy the same memory. A gun tracking an old target checks the full ID
  before it follows the occupant.
* **A callback** handles messages such as an update or a hit. The
  [class table](../rust/src/catalogue/actors.rs) maps each slot to an
  initial [handler ID](../rust/src/actors.rs). Follow that ID through
  [dispatch](../rust/src/actors_ffi/delivery.rs) to the Rust function
  printed by `--actors`. Several actors can share a handler. A vehicle's
  parts can have their own handlers.

### Six decisions to follow

Use stock Urban Jungle (`Conft`) for the first five rows. Mission record
numbers are local to the file. The examples create their own encounters
so you can change one input at a time.

| Question | Record and handler | Where the choice happens | Example |
| --- | --- | --- | --- |
| Which fork does a tank take? | `Csac` 75, class 5 · [`fc_animated_actor_method`](../rust/src/actors_ffi/vehicle.rs) | [`score`](../rust/src/actors/vehicle/route/junction.rs) compares exits. Traffic can turn the best score into a tie. | [`native_route_policy`](gameplay/ai/native_route_policy_rules_test.c) |
| When does it slow down? | Same tank · [`drive`](../rust/src/actors/vehicle/route/drive.rs) | [`corner_factor`](../rust/src/actors/vehicle/route/speed.rs) sets the target for the next update. Watch the speed one tick later. | [`rewrite_route_policy`](gameplay/ai/rewrite_route_policy_test.c) |
| What if an aircraft's target is gone? | `Csac` 33, class 9 · [`fc_aircraft_method`](../rust/src/actors_ffi/aircraft.rs) | [`retarget`](../rust/src/flight/motion.rs#L71) calls [`track`](../rust/src/flight.rs#L194) to check the saved target ID. [`vertical`](../rust/src/flight/motion.rs#L141) adjusts the flight path. | [`flight_strategy`](gameplay/ai/rewrite_flight_strategy_test.c), [`flight_motion`](gameplay/ai/rewrite_flight_motion_test.c) |
| Can a turret turn after firing? | `Csac` 18, class 8 · [`fc_aiming_component_method`](../rust/src/actors_ffi/component.rs) | [`update`](../rust/src/actors/component/pose.rs) calls the weapon before checking the tracking flags. The call can change them. | [`rewrite_turret`](gameplay/combat/rewrite_turret_test.c) |
| What does Sky Captain chase or buy? | `Cact` 295, class 37 · [`fc_sky_captain_method`](../rust/src/actors_ffi/aircraft.rs) | [`pursuit`](../rust/src/flight/strategy/scan.rs) picks a course. [`patrol_orders`](../rust/src/flight/strategy/orders.rs) pays for an order that can still fail. | [`strategy`](gameplay/ai/rewrite_flight_strategy_test.c), [`paid_order`](gameplay/missions/rewrite_paid_order_test.c) |
| How does destroying a gun advance Hell's Gate? | `M1a1`, region 85 · [`contact`](../rust/src/regions.rs) runs the script that enables the order for `Csac` 82, a class 28 owner. | [`retire`](../rust/src/actors_ffi.rs) runs the retirement script. The [mission scheduler](../rust/src/schedule.rs) tests the count on a later update. | [`prison`](gameplay/combat/rewrite_prison_turret_test.c) |

## Follow a hit from impact to destruction

Why does a target with zero health survive a hit? Start at
[`receive`](../rust/src/actors_ffi/damage.rs). For an ordinary actor,
an impact goes to [`contact`](../rust/src/damage.rs), which updates health
and records the impact channel. [`health`](../rust/src/actors/active.rs)
sends the death message only when health drops **below** zero. Otherwise
a pending injury can [start or stop an effect](../rust/src/effects/actors.rs).

```sh
cargo test --offline --locked --manifest-path rust/Cargo.toml hit_heal_and_death
```

In [this test](../rust/src/effects.rs), a hit takes the target from 100
to 25 health and starts effect 21. Healing to 75 stops it. The next hit
leaves exactly zero health and starts 21 again. One more point of damage
triggers death and effect 11. The [effect group](../rust/src/effects/groups.rs)
in the test supplies those IDs. Try changing `< 0` to `<= 0` in `health`
and check which assertion fails first.

## See how Sky Captain picks a target

Try the pursuit rule together with the code that calls it.

```sh
python3 -B player/check.py --list strategy
python3 -B player/check.py --examples strategy
```

The first command lists the test and its main source files. The second
builds it and prints the decisions. At 24 of 100 health Sky Captain
pursues the player. At 25 he pursues the first tied Dreadnought
while still aiming at the player.

In [`pursuit`](../rust/src/flight/strategy/scan.rs), change the health
comparison from `>=` to `>`. Rerun the second command.
The [caller](gameplay/ai/rewrite_flight_strategy_test.c) should report
that at 25/100 health it expected the first Dreadnought but got the
player. Undo the edit and rerun the command. The same boundary has a
[Rust test](../rust/src/flight/strategy/tests.rs).

## Follow a Dreadnought order

Run `python3 -B player/check.py --examples paid_order`. With four
outposts available, the captain spends 120 points on them first. At
169 points he's one short of a Dreadnought. At 170 he can order one.

[`patrol_orders`](../rust/src/flight/strategy/orders.rs)
deducts the price and
increments mission global 46. Urban Jungle's script uses that counter
to request `Csac` 57. The [spawn pass](../rust/src/actors/orders/spawns.rs)
can [create the actor](../rust/src/actors/orders.rs) on a later update.

Look at the second order in [the example](gameplay/missions/rewrite_paid_order_test.c).
The spawn point is still at its limit of one. The script clears the
counter, the captain is out 50 points and no second actor appears.

## Check which window receives input

Use a native 64-bit Linux or macOS build with Python 3.12+, Rust, C and
C++ compilers, Ninja and CMake 3.21+ (3.24+ on macOS). Linux also needs
pkg-config and development packages for OpenSSL, OpenGL, audio and a
window system. The [Linux build job](../.github/workflows/windows.yml)
lists a working set of Ubuntu packages. The [bundled libraries](../vendor/)
include SDL and the font stack.

```sh
cmake --preset native
cmake --build --preset native --target game_window_test --parallel 3
ctest --test-dir build/native -R '^game_window$' -V --no-tests=error
```

The [test](desktop/game_window_test.c) keeps a second window open,
recreates the game window and sends events to both. Closing the other
window must leave the game running.

In [`owns`](../rust/src/sdl_ffi/window.rs), replace
`target != 0 && target == id()` with `target != 0`.
Repeat the build and CTest commands. The test should fail because
the game now accepts events from the other window. Undo the edit,
rebuild and rerun the test.

## Build the player and run the full native suite

```sh
cmake --build --preset native --parallel 3
ctest --test-dir build/native --output-on-failure --no-tests=error
```

The executable is `build/native/OpenFCEngine`. Only playing the game
requires an [original installation](../README.md).

## Check the HD renderers

On Linux and Windows, CMake looks for `glslc` on the build host. When
available it compiles the [SDL GPU shaders](../src/rendering/gpu/) into
the executable. The player tries Vulkan first and falls back to OpenGL.
Without `glslc` the default build uses OpenGL.

On macOS, the player tries native Metal first and falls back to OpenGL.
CMake includes the Metal shaders when the bundled SDL supports Metal.
Normal builds use the checked-in shader text and work offline on all three
systems. Set `OPENFC_RENDERER=opengl` to choose OpenGL explicitly.

Use `-DOPENFC_SDL_GPU=ON` when configuring CMake to require the platform's
GPU backend in the build, or `-DOPENFC_SDL_GPU=OFF` for OpenGL alone.
The `gpu_scene` test draws a synthetic scene using Vulkan on Linux or
Metal on macOS. A skipped test means the device still needs checking.

On Linux or macOS, run each command once with your own installation.
The [smoke test](desktop/smoke.py) uses a temporary copy. The first run
leaves the renderer unset and requires Vulkan on Linux or Metal on macOS.
The second requests OpenGL. Both check which API drew the HD scene.

```sh
python3 tests/desktop/smoke.py build/native/OpenFCEngine "$GAME_DIR" --require-default-gpu
python3 tests/desktop/smoke.py build/native/OpenFCEngine "$GAME_DIR" --renderer opengl
```

Add `--require-hidpi` on a Retina Mac or a scaled Wayland desktop.
Linux tests run offscreen by default. This option opens a Wayland window.
Check for `SDL_WAYLAND` in the CMake output. If it is off, install the
Wayland development packages listed in the Linux build job and reconfigure.
The test compares input coordinates with the actual output pixels.
At 200% a 1920×1080 window can have a 3840×2160 drawable. Windows and
X11 normally report both sizes in physical pixels, even at 200%.
The separate `--classic` test exercises software gameplay at 640×480
with SDL's 2D renderer. It cannot verify the HD backend.

### Changing the shaders

Edit `gpu.vert` and `gpu.frag` in `src/rendering/gpu`. With `glslc` and
`spirv-cross` on your path, regenerate the Metal text and review the diff.
The build checks both the inputs and the generated source for stale edits.

```sh
python3 src/rendering/gpu/gpu_shaders.py --update-metal
python3 src/rendering/gpu/gpu_shaders.py --check-metal
python3 tests/desktop/gpu_shaders_test.py
```
