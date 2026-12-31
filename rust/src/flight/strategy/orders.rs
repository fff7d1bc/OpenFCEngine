//! A purchase reserves units immediately. Mission scripts later attempt
//! each spawn against the live template limit, independently of payment.
use super::{Aircraft, Choice::*, DEFEND, ESCORT, HOME, LEVEL, OTHER_TEAM, PATROL, Survey, range};
use crate::{
    actors::CLOCK,
    flight::{CAPTAIN_ACTOR, POLICY, STATE},
    mission::assault::{Account, Counter, Force, POST_OWNERS as OUTPOSTS, Scorecard, Unit},
};

const POINTS: u32 = Account::Funds.offset(1);
const GROUND: u32 = Force::Ground.reserved(1);
const AIR: u32 = Force::Air.reserved(1);
const PLAYER_POSTS: u32 = Account::Outposts.offset(0);
const CAPTAIN_POSTS: u32 = Account::Outposts.offset(1);
const HOME_QUEUE: u32 = 176;
const SPECIAL: u32 = 184;
const POST_QUEUE: u32 = 192;
const POST_PRICE: u32 = 30;
const SPECIAL_PRICE: u32 = 50;
const LIMIT: i32 = 20;

#[derive(Clone, Copy, PartialEq, Eq)]
enum Order {
    EscortGround,
    EscortAir,
    PatrolGround,
    PatrolHome,
}

impl Order {
    fn request(self, level: i32, word: u32, event: u32) -> (i32, i32) {
        let minimum = match self {
            Self::EscortGround => 7,
            Self::EscortAir => 4,
            Self::PatrolGround | Self::PatrolHome => level.wrapping_add(6),
        };
        let extra = if self == Self::PatrolHome {
            (word & 3) as i32 + if event == 4 { 6 } else { 0 }
        } else {
            let mask = if self == Self::EscortAir { 3 } else { 7 };
            (word & mask) as i32 - 2 + (level >> 2)
        };
        (minimum.wrapping_add(extra), minimum)
    }
}

fn capacity(reserved: i32) -> i32 {
    LIMIT.wrapping_sub(reserved)
}

fn price(queue: u32, units: i32) -> u32 {
    (units as u32).wrapping_mul(if queue >= POST_QUEUE { 2 } else { 1 })
}

fn post_defense(word: u32, count: i32, funds: i32) -> i32 {
    let n = ((word & 3) as i32).min(capacity(count));
    let available = funds.wrapping_sub(5);
    if n.wrapping_mul(2) > available {
        available / 2
    } else {
        n
    }
}

fn air_defense(quarter: i32, word: u32, count: i32, funds: i32) -> i32 {
    // The difficulty adjustment comes after the two limits.
    let proposed = (word & 3) as i32 + 4 + quarter;
    proposed
        .min(capacity(count))
        .min(funds)
        .wrapping_sub(4)
        .wrapping_add(2 * quarter)
}

impl Aircraft<'_> {
    fn add(self, field: u32, n: u32) {
        let key = self.session() + field;
        self.r.set_u32(key, self.r.u32(key).wrapping_add(n));
    }

    fn debit(self, cost: u32) {
        let key = self.session() + POINTS;
        self.r.set_u32(key, self.r.u32(key).wrapping_sub(cost));
    }

    fn reserve(self, queue: u32, n: i32) {
        // Publish the queue first, pay, then increase the reservation.
        self.add(queue, n as u32);
        self.debit(price(queue, n));
        self.add(if queue & 4 == 0 { GROUND } else { AIR }, n as u32);
    }

    fn batch(self, kind: Order, queue: u32, level: i32, word: u32, event: u32) {
        let reserved = self.amount(if kind == Order::EscortAir {
            AIR
        } else {
            GROUND
        });
        let (request, minimum) = kind.request(level, word, event);
        let n = request.min(capacity(reserved));
        if n >= minimum && price(queue, n) as i32 <= self.amount(POINTS) {
            self.reserve(queue, n);
        }
    }

    fn post_owned(self, i: u32) -> bool {
        self.field(OUTPOSTS + 4 * i) == u32::from(self.team())
    }

    /// The pass can end after a purchase, before the next unaffordable
    /// post would count as missed. Ownership is published before payment.
    fn claim_posts(self) -> bool {
        let r = self.r;
        let mut missed = false;
        for i in 0..4 {
            let start = if r.u8(self.state() + POLICY) == 1 {
                1u32
            } else {
                3
            };
            let post = OUTPOSTS + 4 * (start.wrapping_sub(i) & 3);
            if self.field(post) != 0 {
                continue;
            }
            if self.amount(POINTS) < POST_PRICE as i32 {
                missed = true;
                continue;
            }
            if self.field(CAPTAIN_POSTS) == 0 {
                let controller = r.u32(CAPTAIN_ACTOR);
                let now = r.u32(CLOCK);
                let card = Scorecard::captain(r.u32(controller + STATE));
                r.set_u32(card.first_outpost(), now);
            }
            r.set_u32(self.session() + post, self.team().into());
            self.debit(POST_PRICE);
            if self.amount(POINTS) < POST_PRICE as i32 {
                break;
            }
        }
        missed
    }

    fn escort_orders(self, draw: &impl Fn() -> u32, air: bool) {
        let kind = if air {
            Order::EscortAir
        } else {
            Order::EscortGround
        };
        for i in 0..2 {
            if self.post_owned(i) {
                let word = draw();
                self.batch(
                    kind,
                    POST_QUEUE + 8 * i + if air { 4 } else { 0 },
                    self.amount(LEVEL),
                    word,
                    0,
                );
            }
        }
    }

    fn patrol_permitted(self, missed: bool) -> bool {
        let state = self.state();
        let bypass = match self.r.u8(state + POLICY) {
            0 => self.amount(LEVEL) < 6,
            1 => self.amount(LEVEL) < 8,
            _ => false,
        };
        // Paying for a Dreadnought leaves these counters unchanged until
        // a mission script admits the spawn.
        if !bypass {
            let card = Scorecard::captain(state);
            if missed
                || card.count(self.r, Counter::Created(Unit::Dreadnought))
                    <= card.count(self.r, Counter::Released(Unit::Dreadnought))
            {
                return false;
            }
        }
        self.amount(LEVEL).wrapping_add(6) <= capacity(self.amount(GROUND))
    }

    fn patrol_ground(self, draw: &impl Fn() -> u32) {
        for i in 0..2 {
            if self.post_owned(i) {
                let level = self.amount(LEVEL);
                self.batch(Order::PatrolGround, POST_QUEUE + 8 * i, level, draw(), 0);
            }
        }
        if self.field(CAPTAIN_POSTS) != 0 || self.amount(LEVEL) >= 5 {
            let other = u32::from(self.r.u8(self.state() + OTHER_TEAM));
            if self.field(OUTPOSTS) != other || self.field(OUTPOSTS + 4) != other {
                return;
            }
        }
        if self.amount(GROUND) < 2 {
            let level = self.amount(LEVEL);
            let word = draw();
            self.batch(
                Order::PatrolHome,
                HOME_QUEUE,
                level,
                word,
                self.field(PLAYER_POSTS),
            );
        }
    }

    fn patrol_orders(self, scan: &Survey, draw: &impl Fn() -> u32, missed: bool) {
        // Exact funds are enough for a Dreadnought, independent of capacity.
        if scan[AlliedDreadnought].is_none() && self.amount(POINTS) >= SPECIAL_PRICE as i32 {
            self.debit(SPECIAL_PRICE);
            self.add(SPECIAL, 1);
        }
        if self.patrol_permitted(missed) {
            self.patrol_ground(draw);
        }
        if self.r.u8(self.state() + POLICY) == 0 && self.amount(AIR) < 1 {
            let proposed = 1 + (draw() & 1) as i32;
            let n = proposed
                .min(capacity(self.amount(AIR)))
                .min(self.amount(POINTS));
            if n > 0 {
                self.reserve(HOME_QUEUE + 4, n);
            }
        }
    }

    fn defense_orders(self, scan: &Survey, draw: &impl Fn() -> u32) {
        if self.amount(LEVEL) >= 9
            && (scan[HomeDreadnought].is_some_and(|d| d.score < 0x24000)
                || scan[HomeTank].is_some_and(|t| t.score < 0x20000))
            && self.amount(GROUND) < LIMIT
            && self.amount(POINTS) > 0
        {
            self.reserve(HOME_QUEUE, 1);
        }

        let distance = range(self.r, self.actor, self.state() + HOME);
        let level = self.amount(LEVEL);
        let close = distance.wrapping_sub(level << 16) < 0x80000;
        if self.amount(AIR) < (level >> 2) + 4 {
            if close {
                let quarter = self.amount(LEVEL) >> 2;
                let n = air_defense(quarter, draw(), self.amount(AIR), self.amount(POINTS));
                if n > 0 {
                    self.reserve(HOME_QUEUE + 4, n);
                }
            }
            if close || self.amount(AIR) < 10 {
                for i in 2..4 {
                    if self.post_owned(i) {
                        let n = post_defense(draw(), self.amount(AIR), self.amount(POINTS));
                        if n > 0 {
                            self.reserve(POST_QUEUE + 4 + 8 * i, n);
                        }
                    }
                }
            }
        }
        if close && scan[AlliedHeavyAircraft].is_none() {
            // The Sky Fortress compares the original unsigned balance
            // against a strict threshold. Even an empty wallet spends a draw.
            let points = self.session() + POINTS;
            let balance = self.r.u32(points);
            if balance > 65 + (draw() & 7) {
                self.r.set_u32(points, balance.wrapping_sub(SPECIAL_PRICE));
                self.add(SPECIAL + 4, 1);
            }
        }
    }

    pub(super) fn place_orders(self, scan: &Survey, draw: impl Fn() -> u32) {
        let missed = if self.mode() == DEFEND {
            self.defense_orders(scan, &draw);
            false
        } else {
            self.claim_posts()
        };
        if self.mode() == ESCORT {
            self.escort_orders(&draw, false);
            if self.amount(GROUND) > 11 {
                self.escort_orders(&draw, true);
            }
        }
        if self.mode() == PATROL {
            self.patrol_orders(scan, &draw, missed);
        }
    }
}

#[cfg(test)]
mod tests;
