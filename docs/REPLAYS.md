# How replays tested the rewrites

Thanks to the players who shared their replays, I was able to test a
fight near the end of a mission without having to play my way back to
it after every change.

As the game logic moved from translated code to native C and then to
Rust, each build got the same starting conditions and player inputs. The
[game loop](ARCHITECTURE.md#one-mission-tick) still had to choose
targets, move missiles and work out the damage.

## What one missed input changed

What happens if you give yourself an extra hit point in a replay?
I raised the first health reading from 1,250 to 1,251 in a copy of
a La Cantina recording. The engine still gave the player 1,250 HP.
The comparison caught the edited reading on the first update.

In a fresh copy, I dropped [Forward](../rust/src/input/buttons.rs) for
one input sample by changing player one's action from `a=1073741824` to
`a=0`. The player's position changed immediately at sample 15. The
random number checksums first differed at 604, health at 626 and points
at 652. Every run still ended with **Leave** at sample 950.

Both times, I recalculated the edited line's checksum so the
[replay reader](../rust/src/replay/v1.rs) would accept the change.

## Read a recording

In **Preferences**, set **Record Matches** to **Ask** or **Always** and
save. Play a short match, then open **Replays** to watch it. Each mission
visit gets its own `.fcr` file in `OpenFCEngine-replays`. Playback needs
the matching map. LAX Part 2 inherits the world from Part 1. The
[in-game viewer](../rust/src/replay_ffi/reader/visit/control.rs) stops
at the transfer and can't start Part 2 on its own.

Open the file in a text editor. Each [line](../rust/src/replay/v1.rs)
starts with a checksum, a letter and a sequence number `n`. Look for
the first `tick=15`. Several lines can describe that one input sample.
Only `T` advances the count. The game can read the controls even while
the tactical map holds the world still.

| Lines | What they tell the engine |
| --- | --- |
| `H` | Identify the build and map. Restore [progress and weapons](../rust/src/observation/start.rs). A linked visit checks what the previous one left behind. |
| `S` | Repeat [both seed calls](../rust/src/mission_ffi.rs). Each resets both [random streams](../rust/src/random.rs). Nothing draws between them, so the mission start seed sets the sequence. |
| `B` | Deliver completed reads in the recorded batches during loading. |
| `T` | Restore [both clocks and the time step](../rust/src/replay_ffi/reader/visit/samples.rs). Supply each player's actions after key binding. |
| `D`, `A`, `K` | Repeat pause choices, developer actions and shortcuts. |
| `E` | Check the event kind. Map and menu clocks supply timing. Other events record spawns, contacts and bookmarks. |
| `P`, `F` | Expected [game state](../rust/src/observation.rs) and [sampled picture hashes](../rust/src/observation/picture.rs). These observations never steer the simulation. |
| `Z` | Check when and why the visit ended. |

## Comparing two runs

The [viewer](../rust/src/replay/cursor.rs) checks player one's position
and health, team resources, outpost ownership and both random streams.
It skips older samples that lack ownership or random state. The pause
menu shows the first difference it caught. Actor checksums and picture
hashes are outside this check.

During development, I used a private test runner to record fresh results
and compare the gameplay records in order, including actor checksums.
For the [speedrun comparison](../README.md#project-history), I counted
every line after the header except the `F` lines. That gave 32,127
records for 15,068 input samples. The runner checked picture hashes
separately.

Each comparison answered a different question.

1. Can the same build repeat the visit on two fresh launches?
2. Does each run agree with the player's recording?
3. Where does a new build first differ from the previous one?

### Try it with your own match

On Linux, use a fresh copy of the game directory with the engine and
an empty `OpenFCEngine-replays` folder. Copy a short solo recording
from an original map into the game directory as `replay.fcr`. Pick one
where you left the match without retrying. Run these commands there.

```sh
mkdir check
SDL_VIDEO_DRIVER=dummy SDL_AUDIO_DRIVER=dummy FC_RUN="$PWD/check" \
  ./OpenFCEngine --replay replay.fcr >check/run.log 2>&1
grep 'replay ended tick=' check/run.log
sed -n 's/^[^ ]* P n=[0-9]* //p' replay.fcr >check/recorded
sed -n 's/^[^ ]* P n=[0-9]* //p' OpenFCEngine-replays/*.fcr >check/played
test -s check/recorded && cmp check/recorded check/played
```

[`--replay`](../rust/src/app.rs) runs the match without a window and
writes a fresh recording. Check that the actual and expected endings
agree in the log. The two `sed` commands keep the `P` fields and drop
the line checksums and sequence numbers. `cmp` prints nothing on a
match. On a difference, inspect the reported line in both files for
the tick and the first changed field. To compare two builds, repeat
in a second copy with the same input and compare the two `played` files.
This checks just one type of record. Different camera settings, for
example, can change a `P` line even when the player follows the same path.

## Try the loading rule

In one recording the sampled pictures matched, yet 16 actors had
different health commands waiting. Scripts ran between batches of
reads, so disk speed could change which actors existed when a command
went out.

The [public tests](../tests/README.md) use small examples you can run
without the players' recordings or game files. From the repository root,
try the test for [`Loading::limit`](../rust/src/stream/loading.rs).

```sh
cargo test --manifest-path rust/Cargo.toml --locked --offline only_a_complete_prefix_can_leave_the_fifo
```

If a batch calls for two blocks, one ready block has to wait. If three
are ready, the script still sees just two.

## What replay misses

The earliest recordings came from a playable reconstruction. A mistake
there could survive both rewrites.

A speedrunner reported that if they held a direction while a mission
loaded, they had to release it and press it again to move. The game
dropped the input before the recorder saw it. I reproduced the bug
by holding Forward on a simulated controller.

Picture hashes sample only part of the 640×480 software image. For an
HD glitch, save a frame report during play and include it with your
[bug report](../CONTRIBUTING.md).
