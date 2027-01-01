# Contributing to OpenFCEngine

If you're here to find out how something works, start with the
[engine map](docs/ARCHITECTURE.md) or [look up an actor](tests/README.md#find-the-code-behind-an-actor).
You can follow a tank through a junction or change a guard's braking
distance without installing the game.

## Test one decision

Run these from the repository root. The first command needs Rust and
Cargo. The second also needs Python 3.12+ and a native C11 compiler
on Linux or macOS.

```sh
cargo test --manifest-path rust/Cargo.toml --locked --offline braking_uses_the_folded_gap
python3 -B player/check.py --examples strategy
```

The [braking test](rust/src/actors/patrol/tests.rs#L232) came from a
[replay](README.md#project-history). The [guard](rust/src/actors/patrol/movement.rs)
multiplies its stopping distance by 16 to compare it with the gap to
its target. At 264 the limit is 4,224. The original calculation gives
a gap of 4,223, just close enough to brake. A direct 3D approximation
gives 4,288, so the guard keeps going.

In a disposable checkout, change the body of
[`folded_length`](rust/src/geometry.rs#L76) from
`distance2(distance2(x, y), z)` to `distance3([x, y, z])`. Run the test
again. It should fail in the second case. Undo the edit and check that
it passes.

The second command links C callers to the Rust engine and prints Sky
Captain's decisions. Use `python3 -B player/check.py --list` to find
another check and its source files. The [tick example](tests/README.md#follow-one-game-tick)
shows how to test the order of callbacks across several subsystems.

## What to preserve

- **Gameplay.** Keep the 37.5 Hz timing, input sampling, fixed-point
  rounding and order of random draws. For a boundary check, test both
  sides and the value exactly on the boundary.
- **Player choice.** Keep visual enhancements optional. A wider camera
  can draw more scenery without waking up more enemies. A second view
  shares the same world update as the first.
- **Existing files.** If the change affects a save, setting or recording,
  check an older file and what the next launch sees after a failed write.
  Keep the original game data and personal files out of the patch.

## Send a change

Describe the behavior before and after the change, how to reproduce it
and which checks you ran. Include a small regression test where possible.
Keep unrelated cleanup separate so someone can try the fix on its own.

On Linux, `python3 -B player/ci.py --cc gcc` runs the offline Rust,
build and linked engine checks used by GitHub Actions. For desktop
changes, [build the player](README.md#build-from-source) and
[run CTest](tests/README.md#build-the-player-and-run-the-full-native-suite).
For a problem that only shows up in play, include the
[session details](README.md#reporting-a-problem) and the mission or
replay time to look at. Check logs and recordings for personal details
before sharing them.
