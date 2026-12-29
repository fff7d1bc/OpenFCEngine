//! Decide on a target first. Then snapshot the links, score in file order
//! and settle ties in reverse order. Each phase can consume random draws.
use super::*;

const EMPTY: i32 = 1023;
const UNUSED: i32 = -4;
const BLOCKED: i32 = -3;
const BACKTRACK: i32 = -2;
const FALLBACK: i32 = -1;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum Aim {
    Random,
    Node,
    Actor { away: bool },
    Disabled,
}

fn exits(links: u32, tail: u16) -> [i32; 4] {
    [
        (links >> 22) as i32,
        ((links >> 12) & 1023) as i32,
        ((links >> 2) & 1023) as i32,
        i32::from(tail >> 6),
    ]
}

fn direction_score([x, z]: [i32; 2], [dx, dz]: [i32; 2], away: bool) -> i32 {
    let dot = x.wrapping_mul(dx).wrapping_add(z.wrapping_mul(dz));
    let projection = if away { dot.wrapping_neg() } else { dot };
    // Magnitudes zero and one share bit zero. Negative one still falls
    // below the midpoint and therefore scores one less than zero.
    let bit = projection.unsigned_abs().checked_ilog2().unwrap_or(0) as i32;
    if projection < 0 { 31 - bit } else { 32 + bit }
}

fn winner(scores: [i32; 4], mut tie: impl FnMut(usize) -> u32) -> Option<usize> {
    let mut leader = None;
    for slot in (0..4).rev() {
        let score = scores[slot];
        let best = leader.map_or(UNUSED, |i| scores[i]);
        if score < FALLBACK || score < best {
            continue;
        }
        // The incumbent is always known in a tie, including two fallbacks.
        if score == best && tie(leader.unwrap()) & 1 != 0 {
            continue;
        }
        leader = Some(slot);
    }
    leader
}

impl Route<'_> {
    fn aim(self, host: &impl Services) -> Aim {
        let mode = (self.flags() >> 24) & 15;
        if mode == 0
            || (self.get(THRESHOLD) > 0 && ((host.draw() & 4095) as i32) < self.get(THRESHOLD))
        {
            return Aim::Random;
        }
        let selector = if mode >= 9 { mode - 8 } else { mode };
        if selector == 6 {
            return Aim::Node;
        }
        let r = self.r;
        let key = self.base + TARGET;
        let saved = self.base + TARGET_ID;
        // A matching full ID forces a new search. A reused key bypasses
        // it, steering by the replacement without updating the saved ID.
        if let Some(target) = Actor::at(r.u32(key))
            && target.id(r) == r.u32(saved)
        {
            r.set_u32(key, 0);
        }
        if r.u32(key) == 0 {
            let query = Query {
                field: selector,
                value: self.get(SELECTOR) as u32,
                mode: 1, // within range
                range: (self.get(RANGE) << 4) as u32,
                cutoff: 0xffff_0000,
                prefer_priority: 0,
            };
            let target = host.find(r, self.actor, query);
            r.set_u32(key, target.map_or(0, Actor::key));
            let Some(target) = target else {
                return Aim::Random;
            };
            r.set_u32(saved, target.id(r));
        }
        match mode {
            1..=5 => Aim::Actor { away: false },
            9..=13 => Aim::Actor { away: true },
            _ => Aim::Disabled,
        }
    }

    fn direction(self, graph: Graph, source: u32, exit: u32, aim: Aim) -> i32 {
        let r = self.r;
        let xz = |node: u32| [half(r, node + POINT), half(r, node + POINT + 4)];
        let [x, z] = xz(source);
        let [ex, ez] = xz(exit);
        let [tx, tz] = if aim == Aim::Node {
            xz(graph.node(self.get(SELECTOR)))
        } else {
            let actor = r.u32(self.base + TARGET);
            [r.u32(actor + 80) as i32 >> 8, r.u32(actor + 88) as i32 >> 8]
        };
        direction_score(
            [ex - x, ez - z],
            [tx - x, tz - z],
            aim == Aim::Actor { away: true },
        )
    }

    fn score(
        self,
        graph: Graph,
        source: u32,
        candidate: i32,
        aim: Aim,
        draw: impl FnOnce() -> u32,
    ) -> i32 {
        if candidate == EMPTY {
            return UNUSED;
        }
        // History takes priority over a closed gate. A negative history
        // marker cannot match an unsigned ten-bit node index.
        if self.flags() & ALLOW_RETURN == 0 {
            if self.get(PREVIOUS) == candidate {
                return BACKTRACK;
            }
            if self.get(OLDER) == candidate {
                return FALLBACK;
            }
        }
        let exit = graph.node(candidate);
        if self.r.u8(exit) & CLOSED != 0 {
            return BLOCKED;
        }
        let score = match aim {
            Aim::Random => (draw() & 65535) as i32,
            Aim::Disabled => UNUSED,
            _ => self.direction(graph, source, exit, aim),
        };
        // A draw can change occupancy. Every user halves a positive score.
        if score > 0 {
            score >> (self.r.u8(exit + TAIL) & 15)
        } else {
            score
        }
    }

    pub fn choose(self, host: &impl Services, junction: i32) -> i32 {
        #[cfg(all(feature = "module-tests", not(test)))]
        if let Some(pick) = hooks().pick {
            pick(self.base, self.actor.key(), junction as u32, 0);
        }
        let aim = self.aim(host);
        let graph = self.graph();
        let source = graph.node(junction);
        let links = exits(self.r.u32(source), self.r.u16(source + TAIL));
        let scores = core::array::from_fn(|i| {
            self.score(graph, source, links[i], aim, || {
                #[cfg(all(feature = "module-tests", not(test)))]
                if let Some(ballot) = hooks().ballot {
                    ballot(i as u32, 4);
                }
                host.draw()
            })
        });
        let leader = winner(scores, |_leader| {
            #[cfg(all(feature = "module-tests", not(test)))]
            if let Some(ballot) = hooks().ballot {
                ballot(4, _leader as u32);
            }
            host.draw()
        });
        #[cfg(all(feature = "module-tests", not(test)))]
        {
            if let Some(report) = hooks().scores {
                report(scores.as_ptr());
            }
            if let Some(pick) = hooks().pick {
                pick(self.base, self.actor.key(), junction as u32, 1);
            }
        }
        leader.map_or(NO_SUCCESSOR, |i| links[i])
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;

    #[test]
    fn four_exits_rank_in_reverse_with_fresh_draws_for_fallbacks() {
        assert_eq!(exits(0x0471_ffff, 0x7d2b), [17, 799, EMPTY, 500]);
        assert_eq!(winner([i32::MIN, -4, -3, -2], |_| panic!()), None);
        assert_eq!(winner([-2, -3, -4, -1], |_| panic!()), Some(3));
        assert_eq!(winner([i32::MAX, 2, 1, 0], |_| panic!()), Some(0));
        let mut leaders = vec![];
        let result = winner([FALLBACK; 4], |leader| {
            leaders.push(leader);
            leaders.len() as u32
        });
        assert_eq!((result, leaders), (Some(1), vec![3, 3, 1]));
        for (draw, slot) in [(0, 2), (1, 3)] {
            assert_eq!(
                winner([BACKTRACK, BLOCKED, 30, 30], |leader| {
                    assert_eq!(leader, 3);
                    draw
                }),
                Some(slot)
            );
        }
    }

    #[test]
    fn signed_history_precedes_the_gate_and_traffic_follows_the_draw() {
        fixture(0, 0x4000, |r| {
            let route = Route::new(r, 0x100, Actor::at(0x200).unwrap());
            let graph = Graph(0x400);
            let score = |candidate| {
                route.score(graph, graph.node(0), candidate, Aim::Random, || {
                    r.set_u8(graph.node(candidate) + TAIL, 0xf2);
                    67
                })
            };
            route.set(PREVIOUS, -1);
            route.set(OLDER, -2);
            assert_eq!(score(1023), UNUSED);
            assert_eq!(score(1022), 16);
            r.set_u8(graph.node(5), CLOSED);
            route.set(OLDER, 5);
            assert_eq!(score(5), FALLBACK);
            route.set(PREVIOUS, 5);
            assert_eq!(score(5), BACKTRACK);
            route.set_flags(ALLOW_RETURN);
            assert_eq!(score(5), BLOCKED);
        });
    }

    #[test]
    fn projection_keeps_the_sign_even_at_bit_zero() {
        for (dx, expected) in [(-1, 31), (0, 32), (1, 32), (2, 33), (i32::MIN, 0)] {
            assert_eq!(direction_score([1, 0], [dx, 0], false), expected);
        }
        assert_eq!(direction_score([2, -3], [4, 5], false), 29);
        assert_eq!(direction_score([2, -3], [4, 5], true), 34);
    }
}
