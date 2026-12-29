use super::*;
use crate::{
    input::{Actions as A, published::*},
    mission::phase::{BOARD, PLAY},
};

const CLOCK: Clock = [80, 83, 8];

#[derive(Default)]
struct Pair {
    host: Line,
    guest: Line,
    step: u32,
}
impl Pair {
    fn send(&mut self, word: u32) {
        let item = self.guest.propose(1, PLAY, word).unwrap();
        self.host.receive(&item, 1, PLAY).unwrap();
    }
    fn tick(&mut self, host: u32) -> u32 {
        self.step += 1;
        let turn = self.host.decide(host, CLOCK, true).unwrap();
        let packet = turn.packet(1, self.step, PLAY, self.host.epoch).unwrap();
        assert_eq!(
            self.guest.accept(&packet, 1, self.step, PLAY, true),
            Ok(turn)
        );
        turn.guest
    }
}

#[test]
fn shared_pause_and_seat_order_do_not_depend_on_the_host() {
    let mut p = Pair::default();
    for (a, b) in [(0, 0), (ESCAPE, 0), (0, ESCAPE), (ESCAPE, ESCAPE)] {
        p.send(a | HEAVY);
        let turn = p.host.decide(b | GUN, CLOCK, true).unwrap();
        let pause = a | b;
        assert_eq!(turn.pair(0), Ok([pause | GUN, pause | HEAVY]));
        assert_eq!(turn.pair(1), Ok([pause | HEAVY, pause | GUN]));
    }
}

#[test]
fn only_plain_forward_and_reverse_continue_through_four_missing_turns() {
    for (held, turns) in [
        (A::FORWARD, 4),
        (A::BACKWARD, 4),
        (A::TURN_LEFT, 2),
        (A::RIGHT, 2),
        (A::FORWARD | A::TURN_RIGHT, 2),
        (A::LEFT | A::BACKWARD, 2),
        (A::FORWARD | A::BACKWARD, 2),
        (A::FORWARD | GUN, 2),
        (A::BACKWARD | HEAVY, 2),
        (GUN, 0),
        (0, 0),
    ] {
        let mut p = Pair::default();
        p.send(held);
        assert_eq!(p.tick(0), held);
        for gap in 1..=6 {
            let expected = if gap <= turns { held & MOVEMENT } else { 0 };
            assert_eq!(p.tick(0), expected, "gap {gap} after {held:#x}");
            let cut = turns != 0 && gap > turns;
            assert_eq!(p.host.motion_cut(), cut);
            assert_eq!(p.guest.motion_cut(), cut);
        }
        p.send(0);
        assert_eq!(p.tick(0), 0);
        assert!(!p.host.motion_cut() && !p.guest.motion_cut());
    }
}

#[test]
fn a_real_direction_change_ends_the_hold_on_the_first_available_turn() {
    for gap in 1..=5 {
        let mut p = Pair::default();
        p.send(A::FORWARD);
        p.tick(0);
        for _ in 0..gap {
            p.tick(0);
        }
        p.send(A::TURN_LEFT);
        assert_eq!(p.tick(0), A::TURN_LEFT);
        assert!(!p.host.motion_cut() && !p.guest.motion_cut());
        assert_eq!(p.tick(0), A::TURN_LEFT);
        assert_eq!(p.tick(0), A::TURN_LEFT);
        assert_eq!(p.tick(0), 0);
    }
}

#[test]
fn a_missing_packet_cannot_fire_spend_or_toggle() {
    let mut p = Pair::default();
    assert!(p.host.decide(0, CLOCK, true).is_err());
    let movement = A::FORWARD | A::TURN_RIGHT | A::LEFT;
    let pressed = movement | GUN | HEAVY | (LATCHED & !REQUIRE_LEVEL);
    p.send(pressed);
    assert_eq!(p.tick(0), pressed);
    for gap in 1..=MAX_ABSENCE {
        assert_eq!(p.tick(0), if gap <= COAST { movement } else { 0 });
    }
    assert!(p.host.decide(0, CLOCK, true).is_err());
    p.send(pressed);
    assert_eq!(p.tick(0), movement | GUN | HEAVY);
    p.send(0);
    assert_eq!(p.tick(0), 0);
    p.send(pressed);
    assert_eq!(p.tick(0), pressed);
}

#[test]
fn a_missing_modifier_cannot_turn_a_walk_into_a_run_or_a_chord_into_a_purchase() {
    for (held, next) in [
        (USE | A::FORWARD, USE | A::FORWARD),
        (USE, USE | A::TARGET),
        (A::TARGET, USE | A::TARGET),
        (USE, USE | JUMP),
        (USE | A::TARGET, 0),
        (SPECIAL, SPECIAL),
        (JUMP | A::FORWARD, JUMP | A::FORWARD),
    ] {
        let mut p = Pair::default();
        p.send(held);
        assert_eq!(p.tick(0), held);
        assert!(p.host.must_wait());
        assert_eq!(p.host.decide(0, CLOCK, true), Err(Failure::Unexpected));
        p.send(next);
        assert_eq!(p.tick(0), next);
    }
}

#[test]
fn even_a_required_wait_preserves_the_hosts_tap_and_release() {
    let mut line = Line::default();
    line.push(0).unwrap();
    assert_eq!(line.take_local(), Ok(0));
    for word in [0, GUN, GUN, 0] {
        line.push(word).unwrap();
    }
    assert_eq!(line.take_local(), Ok(GUN));
    assert_eq!(line.take_local(), Ok(GUN));
    assert_eq!(line.take_local(), Ok(0));
    assert!(line.take_local().is_err());
}

mod queued_fire {
    use super::*;
    use crate::{
        actors::{Actor, SESSION, pilots},
        geometry::Vec3,
        records::{Records, fixture},
        targeting,
        weapons::{
            Launch, Payload, Prediction, Shots,
            ammo::{self, Bank, Slot},
            area::ribbon::Shot,
            player,
        },
    };
    use core::cell::Cell;

    // Let the real trigger decide whether the shot reaches the launcher.
    #[derive(Default)]
    struct Launcher(Cell<u32>);

    impl Shots for Launcher {
        fn socket(&self, _: Records<'_>, _: u32, _: u32) -> Vec3 {
            [0; 3]
        }
        fn normalize(&self, _: Records<'_>, _: Vec3) -> Vec3 {
            [0, 0, 65536]
        }
        fn launch(&self, _: Records<'_>, _: &mut Launch, payload: Payload) -> u32 {
            assert!(matches!(payload, Payload::Moving { kind: 1, .. }));
            self.0.set(self.0.get() + 1);
            0
        }
        fn effect(&self, _: u32, _: u8, _: Option<&[u32; 19]>, _: bool) -> u32 {
            unreachable!()
        }
        fn area(&self, _: Records<'_>, _: Actor, _: u32, _: Option<u32>) -> bool {
            unreachable!()
        }
        fn chain(&self, _: Records<'_>, _: Shot) {
            unreachable!()
        }
        fn lead(&self, _: Records<'_>, _: Prediction) -> Vec3 {
            unreachable!()
        }
        fn arc(&self, _: Records<'_>, _: i32, _: Vec3, _: Vec3, _: i32) -> Vec3 {
            unreachable!()
        }
    }

    impl player::Controls for Launcher {
        fn latch(&self, r: Records<'_>, actions: u32, key: u32) {
            crate::input::Latch::sample_at(r, actions, key);
        }
        fn cycle(&self, _: Records<'_>, _: Actor) {
            unreachable!()
        }
        fn sound(&self, _: u8, _: Actor) {}
        fn special(&self, _: Records<'_>, _: Actor, _: u32, _: u8) {
            unreachable!()
        }
    }

    fn overlap(button: u32, levels: &[u32], backlog: bool) -> (Vec<u32>, u32) {
        fixture(0x490000, 0x90000, |r| {
            let actor = Actor::at(0x490000).unwrap();
            let pilot = 0x491000;
            r.set_u32(actor.key() + pilots::BLOCK, pilot);
            r.set_u32(actor.key() + pilots::PROXY, 0x492000);
            r.set_u32(SESSION, 0x493000);
            r.active().set_limit(10);
            r.set_u32(ammo::COUNT, 1);
            let primary = Bank::Primary.variant(ammo::definition(r, 0).unwrap());
            r.set_u8(primary, 1);
            r.set_u16(primary + 2, 9);
            r.set_u8(primary + 6, 1);
            r.set_u16(primary + 8, 37); // Two weapon time units at 300 Hz.
            assert!(ammo::load(r, actor, |_| unreachable!()).is_ok());
            let slot = Slot::of(r, actor, u32::from(button == HEAVY));
            let launcher = Launcher::default();
            let play = |word| {
                r.set_u32(pilot + pilots::ACTIONS, A::from_published(word).0);
                targeting::tick(r, actor, CLOCK[2]);
                player::fire(r, &launcher, actor);
                word
            };
            let mut pair = Pair::default();
            for word in [button, 0] {
                pair.send(word);
                play(pair.tick(0));
            }
            let late: Vec<_> = levels
                .iter()
                .map(|&word| pair.guest.propose(1, PLAY, word).unwrap())
                .collect();
            // Both deliveries start after the same two missing turns.
            // The first real level sees five ticks left, the second is ready.
            for _ in 0..2 {
                assert_eq!(play(pair.tick(0)), 0);
            }
            assert_eq!(launcher.0.get(), 1);
            assert_eq!(r.u32(slot.cooldown()), 13);
            let before = slot.rounds(r, Bank::Primary);
            let mut applied = Vec::new();
            for packet in late {
                pair.host.receive(&packet, 1, PLAY).unwrap();
                if !backlog {
                    applied.push(play(pair.tick(0)));
                }
            }
            while pair.host.queued() {
                applied.push(play(pair.tick(0)));
            }
            let shots = launcher.0.get() - 1;
            assert_eq!(before - slot.rounds(r, Bank::Primary), shots as i16);
            (applied, shots)
        })
    }

    fn check_hold(button: u32) {
        let held = [button, button, 0];
        let direct = overlap(button, &held, false);
        assert_eq!(direct, (held.to_vec(), 1));
        assert_eq!(overlap(button, &held, true), direct);
    }

    #[test]
    fn gun_hold_reaches_the_ready_turn() {
        check_hold(GUN);
    }

    #[test]
    fn heavy_hold_reaches_the_ready_turn() {
        check_hold(HEAVY);
    }

    #[test]
    fn one_sample_tap_is_never_extended() {
        for button in [GUN, HEAVY] {
            let tap = [button, 0];
            assert_eq!(overlap(button, &tap, true), (tap.to_vec(), 0));
        }
    }
}

#[test]
fn delayed_taps_and_releases_keep_their_order_without_inventing_a_chord() {
    let mut p = Pair::default();
    p.send(A::FORWARD);
    assert_eq!(p.tick(0), A::FORWARD);
    let mut late = VecDeque::new();
    for word in [
        A::FORWARD,
        A::FORWARD,
        USE,
        USE,
        A::TARGET,
        0,
        USE,
        0,
        ESCAPE,
    ] {
        late.push_back(p.guest.propose(1, PLAY, word).unwrap());
    }
    for _ in 0..4 {
        p.tick(0);
    }
    for packet in late {
        p.host.receive(&packet, 1, PLAY).unwrap();
    }
    for expected in [USE, USE, A::TARGET, 0, USE, 0, ESCAPE] {
        assert_eq!(p.tick(0), expected);
    }
    assert_eq!(p.guest.through, 10);
}

#[test]
fn two_release_samples_rearm_the_real_camera_latch() {
    crate::records::fixture(0x480000, 256, |r| {
        let key = 0x480010;
        r.set_u32(key, A::MAP);
        r.set_u32(key + 4, 2);
        let mut p = Pair::default();
        for word in [A::MAP, A::MAP, 0, 0, A::MAP] {
            p.send(word);
        }
        for state in [0, 3, 1, 2, 0] {
            assert!(p.host.queued());
            crate::input::Latch::sample_at(r, p.tick(0), key);
            assert_eq!(r.u32(key + 4), state);
        }
        assert!(!p.host.queued());
    });
}

#[test]
fn accepting_a_shorter_prefix_than_the_locally_queued_hold_is_valid() {
    let mut p = Pair::default();
    p.send(GUN);
    let later = p.guest.propose(1, PLAY, GUN).unwrap();
    assert_eq!(p.tick(0), GUN);
    p.host.receive(&later, 1, PLAY).unwrap();
    assert_eq!(p.tick(0), GUN);
}

#[test]
fn the_host_cannot_skip_a_transition_change_a_press_or_ack_future_input() {
    for (count, word) in [(2, 0), (1, HEAVY), (3, GUN), (0, 0)] {
        let mut line = Line::default();
        for word in [GUN, 0] {
            line.propose(1, PLAY, word).unwrap();
        }
        let packet = Turn {
            through: count,
            host: 0,
            guest: word,
            clock: CLOCK,
        }
        .packet(1, 1, PLAY, 0)
        .unwrap();
        assert!(line.accept(&packet, 1, 1, PLAY, true).is_err());
    }
}

#[test]
fn pause_retires_unplayed_commands_and_requires_a_new_input() {
    let mut p = Pair::default();
    p.send(GUN);
    p.tick(ESCAPE);
    let held = p.guest.propose(1, PLAY, ESCAPE).unwrap();
    assert!(p.host.retire(PLAY, p.guest.boundary(PLAY)).is_err());
    p.host.receive(&held, 1, PLAY).unwrap();
    for word in [USE, A::MAP] {
        p.send(word);
    }
    let cut = p.guest.boundary(PLAY);
    assert!(p.host.retire(BOARD, cut).is_err());
    for line in [&mut p.host, &mut p.guest] {
        assert_eq!(line.retire(PLAY, cut), Ok(3));
        assert!(line.retire(PLAY, cut).is_err());
        assert!(line.must_wait());
        assert!(!line.queued());
    }
    assert!(p.host.receive(&held, 1, PLAY).is_err());
    let stale = Item::new(Kind::Actions, 1, 5, &[PLAY, 0, HEAVY]).unwrap();
    assert!(p.host.receive(&stale, 1, PLAY).is_err());
    p.send(A::RIGHT);
    assert_eq!(p.tick(0), A::RIGHT);
    assert_eq!(p.guest.through, 5);
}

#[test]
fn refuse_out_of_order_wrong_visit_phase_words_and_bad_clocks() {
    let mut line = Line::default();
    assert!(line.propose(1, PLAY, 2).is_err());
    let input = Item::new(Kind::Actions, 7, 1, &[PLAY, 0, GUN]).unwrap();
    assert!(line.receive(&input, 6, PLAY).is_err());
    assert!(line.receive(&input, 7, BOARD).is_err());
    line.receive(&input, 7, PLAY).unwrap();
    assert!(line.receive(&input, 7, PLAY).is_err());
    let turn = Turn {
        through: 1,
        host: 0,
        guest: GUN,
        clock: CLOCK,
    };
    let packet = turn.packet(7, 3, PLAY, 0).unwrap();
    for (visit, at, phase) in [(7, 2, PLAY), (6, 3, PLAY), (7, 3, BOARD)] {
        assert!(line.accept(&packet, visit, at, phase, true).is_err());
    }
    for bad in [0, 61] {
        let invalid = Turn {
            clock: [1, 2, bad],
            ..turn
        }
        .packet(7, 3, PLAY, 0)
        .unwrap();
        assert_eq!(
            line.accept(&invalid, 7, 3, PLAY, true),
            Err(Failure::Invalid)
        );
    }
    assert_eq!(line.accept(&packet, 7, 3, PLAY, true), Ok(turn));
}

#[test]
fn bounded_and_the_scoreboard_never_uses_a_surrogate_vote() {
    let mut line = Line::default();
    for _ in 0..HISTORY {
        line.propose(1, BOARD, A::MAP).unwrap();
    }
    assert!(line.propose(1, BOARD, 0).is_err());
    for id in 1..=HISTORY {
        assert_eq!(line.decide(0, CLOCK, false).unwrap().through, id as u32);
    }
    assert!(line.decide(0, CLOCK, false).is_err());
}
