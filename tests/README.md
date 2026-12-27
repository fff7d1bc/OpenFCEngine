# Test a change

Run the commands from the repository root. Use a disposable checkout if
you want to try the edits. The gameplay examples work offline without
the game files, SDL, a display or speakers.

## Find the code behind an actor

On Linux or macOS, use Python 3.10 or later, a C11 compiler such as GCC
or Clang and its normal system linker. The script compiles small programs
in a temporary directory. No CMake step is needed for these commands.

```sh
python3 -B player/check.py --actors
python3 -B player/check.py --examples
```

The first command lists the handlers by class and points at their C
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
  a weapon definition through [the fire configuration loader](../src/resources/actor_data.c).
  A [`Csac` template](../src/resources/mission_catalogue.c) can
  supply many actors over the course of a match.
* **A live actor** has its own ID, position and state. A later actor can
  occupy the same memory. A gun tracking an old target checks the full ID
  before it follows the occupant.
* **A callback** is a C function that handles messages such as an update
  or a hit. The [class table](../src/gameplay/actors/actor_dispatch_rules.c)
  maps the slot in `--actors` to a [handler](../src/gameplay/actors/actor_catalog.h).
  Several live actors can share a handler. A vehicle's parts can have
  their own handlers.

### Six decisions to follow

Use stock Urban Jungle (`Conft`) for the first five rows. Mission record
numbers are local to the file. The examples create their own encounters
so you can change one input at a time.

| Question | Record and handler | Where the choice happens | Example |
| --- | --- | --- | --- |
| Which fork does a tank take? | `Csac` 75, class 5 · [`fc_animated_actor_method`](../src/gameplay/actors/animated.c) | [`fc_route_rank`](../src/gameplay/ai/native_route_policy.h) compares exits. Traffic can turn the best score into a tie. | [`native_route_policy`](gameplay/ai/native_route_policy_rules_test.c) |
| When does it slow down? | Same tank · [`fc_move_vehicle`](../src/gameplay/ai/rewrite_travel.c) | [`fc_drive_corner_factor`](../src/gameplay/ai/native_travel.c) sets the target for the next update. Watch the speed one tick later. | [`rewrite_route_policy`](gameplay/ai/rewrite_route_policy_test.c) |
| What if an aircraft's target is gone? | `Csac` 33, class 9 · [`fc_aircraft_method`](../src/gameplay/ai/aircraft_methods.c) | [`retarget`](../src/gameplay/combat/rewrite_aircraft.c) checks identity. [`fc_flight_correction`](../src/gameplay/combat/native_combat.c) adjusts the flight path during movement. | [`flight_strategy`](gameplay/ai/rewrite_flight_strategy_test.c), [`flight_motion`](gameplay/ai/rewrite_flight_motion_test.c) |
| Can a turret turn after firing? | `Csac` 18, class 8 · [`fc_aiming_component_method`](../src/gameplay/actors/component.c) | [`fc_advance_aiming_component`](../src/gameplay/actors/aiming.c) calls the weapon before checking the tracking flags. The call can change them. | [`rewrite_turret`](gameplay/combat/rewrite_turret_test.c) |
| What does Sky Captain chase or buy? | `Cact` 295, class 37 · [`fc_sky_captain_method`](../src/gameplay/ai/aircraft_methods.c) | [`fc_sky_pursuit`](../src/gameplay/ai/sky_captain_rules.c) picks a course. [`patrol_orders`](../src/gameplay/ai/sky_captain.c) pays for an order that can still fail. | [`strategy`](gameplay/ai/native_strategy_rules_test.c), [`paid_order`](gameplay/missions/rewrite_paid_order_test.c) |
| How does destroying a gun advance Hell's Gate? | `M1a1`, region 85 · [`fc_region_contact`](../src/gameplay/missions/region_contact.c) runs the script that enables the order for `Csac` 82, a class 28 owner. | [`fc_retire_actor`](../src/gameplay/actors/rewrite_linkstate.c) runs the retirement script. The [mission scheduler](../src/gameplay/scripts/rewrite_schedule.c) tests the count on a later update. | [`prison`](gameplay/combat/rewrite_prison_turret_test.c) |

## See how Sky Captain picks a target

Try the pursuit rule together with the code that calls it.

```sh
python3 -B player/check.py --list strategy
python3 -B player/check.py --examples strategy
```

The first command lists the source files behind each test. The second
builds the tests and prints the decisions. In this example Sky Captain
pursues a Dreadnought when the player has 25 of 100 health, then turns
toward the player at 24. He can aim at the player while pursuing the
Dreadnought.

In [`fc_sky_wounded`](../src/gameplay/ai/sky_captain_rules.c), change
`player_health <` to `player_health <=`. Rerun the second command.
The [rule](gameplay/ai/native_strategy_rules_test.c) and its
[caller](gameplay/ai/rewrite_flight_strategy_test.c) should both fail
at the boundary. Undo the edit and run it again. Both should pass.

## Follow a Dreadnought order

Run `python3 -B player/check.py --examples paid_order`. With four
outposts available, the captain spends 120 points on them first. At
169 points he's one short of a Dreadnought. At 170 he can order one.

[`fc_sky_patrol_special`](../src/gameplay/ai/sky_captain_rules.c)
calculates the balance. `patrol_orders` writes it back and
increments mission global 46. Urban Jungle's script uses that counter
to request `Csac` 57. The [spawn pass](../src/gameplay/missions/rewrite_spawns.c)
can [create the actor](../src/gameplay/actors/rewrite_schedsvc.c) on a later update.

Look at the second order in [the example](gameplay/missions/rewrite_paid_order_test.c).
The spawn point is still at its limit of one. The script clears the
counter, the captain is out 50 points and no second actor appears.

## Check which window receives input

Use a native 64-bit Linux or macOS build with Python 3.10+, C and C++
compilers, Ninja and CMake 3.21+ (3.24+ on macOS). Linux also needs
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

In [`fc_game_event`](../src/platform/game_window.c), replace just
`event->window.windowID==game_id` with `event->window.windowID!=0`.
Repeat the build and CTest commands. The other window's close now
reaches the game. Undo the edit, rebuild and rerun the test.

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

On macOS add `--require-retina` to check for a high-density backing
surface. Keep the first run's log to compare shader setup and first
presentation. The separate `--classic` test exercises software gameplay
at 640×480 with SDL's 2D renderer. It cannot verify the HD backend.

### Changing the shaders

Edit `gpu.vert` and `gpu.frag` in `src/rendering/gpu`. With `glslc` and
`spirv-cross` on your path, regenerate the Metal text and review the diff.
The build checks both the inputs and the generated source for stale edits.

```sh
python3 src/rendering/gpu/gpu_shaders.py --update-metal
python3 src/rendering/gpu/gpu_shaders.py --check-metal
python3 tests/desktop/gpu_shaders_test.py
```
