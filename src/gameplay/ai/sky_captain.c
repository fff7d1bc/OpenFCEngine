/* Sky Captain's decision starts at fc_guest_strategy. In a normal pass
   scan_targets ranks actors, choose_targets handles defense, escort and
   patrol, then the final mode determines purchases. The resume entries
   continue a partially completed pass with its existing frame. */
#include "sky_captain.h"
#include "gameplay/actors/actor_class.h"
#include "math/native_integer.h"
#include "recomp_types.h"
#include "recomp_funcs.h"
#include "native_flight.h"
#include "sky_captain_rules.h"
#include "gameplay/actors/rewrite_actor_order.h"
#include "rewrite_aircraft_layout.h"
#include "gameplay/player/rewrite_form_layout.h"

static void store(uint32_t at, unsigned width, uint32_t value) {
    if (width == 1) MEM8(at) = (uint8_t)value;
    else if (width == 2) MEM16(at) = (uint16_t)value;
    else MEM32(at) = value;
}

static void flags(unsigned kind, uint32_t left, uint32_t right) {
    g_flag_k = kind;
    g_flag_a = left;
    g_flag_b = right;
    if (kind == FK_ADD) g_flag_cf = left + right < left;
    else g_flag_cf = FK_KIND(kind) == FK_CMP && left < right;
}

static uint32_t owner_of(uint32_t a) { return MEM32(a + PC_ACTOR_CAPTAIN_STATE); }

/* The setter publishes a slot before sampling that slot's live generation.
   An unchanged slot must keep even a stale generation. */
void fc_guest_move_target(void) {
    uint32_t t = MEM32(g_esp + 8);
    g_ecx = t;
    flags(FK_TEST, t, t);
    if (t) {
        uint32_t a = MEM32(g_esp + 4);
        g_eax = a;
        FcSkyTargets state = {.movement.handle = MEM32(a + PC_AIRCRAFT_TARGET)};
        flags(FK_CMP, state.movement.handle, t);
        if (fc_sky_move(&state, (FcSkyRef){.handle = t})) {
            store(a + PC_AIRCRAFT_TARGET, 4, t);
            g_ecx = MEM32(t + PC_ACTOR_ID);
            store(a + PC_AIRCRAFT_TARGET_ID, 4, g_ecx);
        }
        store(a + PC_AIRCRAFT_MOVEMENT, 1, state.movement_state);
    }
    g_esp += 4;
}

/* The mirrored controllers publish in sequence. Reread the owner link
   and propagate the previous value for each lane, including aliases. */
static void mirror_slot(uint32_t a, unsigned offset, unsigned width, uint32_t value) {
    store(owner_of(a) + PC_CAPTAIN_SECOND_WEAPON + offset, width, value);
    store(owner_of(a) + PC_CAPTAIN_FIRST_WEAPON + offset, width, value);
    g_ecx = owner_of(a);
    store(a + PC_AIRCRAFT_CADENCE + offset, width, value);
}
static uint32_t mirror_field(uint32_t a, unsigned offset, unsigned width, uint32_t value) {
    unsigned second = PC_CAPTAIN_SECOND_WEAPON + offset;
    unsigned first = PC_CAPTAIN_FIRST_WEAPON + offset;
    store(g_ecx + second, width, value);
    g_ecx = owner_of(a);
    value = width == 2 ? MEM16(g_ecx + second) : MEM32(g_ecx + second);
    store(g_ecx + first, width, value);
    g_ecx = owner_of(a);
    value = width == 2 ? MEM16(g_ecx + first) : MEM32(g_ecx + first);
    store(a + PC_AIRCRAFT_CADENCE + offset, width, value);
    return value;
}
void fc_guest_weapon_target(void) {
    uint32_t t = MEM32(g_esp + 8);
    uint32_t a = MEM32(g_esp + 4);
    uint32_t cadence = a + PC_AIRCRAFT_CADENCE;
    MEM32(g_esp - 4) = g_ebx;
    g_eax = a;
    g_ecx = t;
    if (t) {
        FcSkyTargets state = {.weapon.handle = MEM32(cadence + PC_CADENCE_TARGET)};
        flags(FK_CMP, state.weapon.handle, t);
        if (fc_sky_aim(&state, (FcSkyRef){.handle = t}, 0) == FC_SKY_AIM) {
            mirror_slot(a, PC_CADENCE_TARGET, 4, t);
            uint32_t generation = MEM32(t + PC_ACTOR_ID);
            g_edx = mirror_field(a, PC_CADENCE_TARGET_ID, 4, generation);
        }
    } else {
        /* Delay restoration precedes the selector check, even on a hit. */
        uint32_t p = owner_of(a);
        store(p + PC_CAPTAIN_SECOND_WEAPON + PC_CADENCE_COUNTDOWN, 2,
              MEM16(cadence + PC_CADENCE_PERIOD));
        p = owner_of(a);
        store(p + PC_CAPTAIN_FIRST_WEAPON + PC_CADENCE_COUNTDOWN, 2,
              MEM16(p + PC_CAPTAIN_SECOND_WEAPON + PC_CADENCE_COUNTDOWN));
        g_ecx = owner_of(a);
        uint32_t selector = MEM8(cadence + PC_CADENCE_FIELD);
        uint32_t delay = MEM16(g_ecx + PC_CAPTAIN_FIRST_WEAPON + PC_CADENCE_COUNTDOWN);
        store(cadence + PC_CADENCE_COUNTDOWN, 2, delay);
        flags(FK_NARROW(FK_CMP, 24), selector << 24, 4u << 24);
        g_edx = (g_edx & 0xffff0000u) | (delay & 0xff00u) | 4u;
        if (selector != 4) {
            store(g_ecx + PC_CAPTAIN_SECOND_WEAPON + PC_CADENCE_FIELD, 1, 4);
            store(owner_of(a) + PC_CAPTAIN_FIRST_WEAPON + PC_CADENCE_FIELD, 1, 4);
            g_ecx = owner_of(a);
            store(cadence + PC_CADENCE_FIELD, 1, 4);
            uint32_t opponent = MEM8(g_ecx + PC_CAPTAIN_OTHER);
            g_edx = (g_edx & 0xffff0000u) | mirror_field(a, PC_CADENCE_VALUE, 2, opponent);
        }
    }
    g_esp += 4;
}

void fc_guest_set_sky_captain_goal(void) {
    uint32_t a = MEM32(g_esp + 4);
    MEM32(g_esp - 4) = g_esi;
    uint32_t p = owner_of(a);
    uint8_t mode = MEM8(p + PC_CAPTAIN_MODE);
    if (mode > FC_SKY_DEFEND) {
        g_eax = p;
        g_ecx = a;
        g_edx = mode - 2u;
        flags(FK_DEC, mode - 1u, 1);
    } else if (mode == FC_SKY_PATROL) {
        for (unsigned i = 0; i < 12; i += 4) {
            g_edx = MEM32(p + PC_CAPTAIN_HOME + i);
            g_eax = fc_sky_midpoint(g_edx, MEM32(p + PC_CAPTAIN_PLAYER_START + i));
            store(a + PC_AIRCRAFT_GOAL + i, 4, g_eax);
        }
        g_ecx = a;
        flags(FK_ADD, g_eax - g_edx, g_edx);
    } else {
        uint32_t source = p + (mode == FC_SKY_DEFEND ? PC_CAPTAIN_HOME : PC_CAPTAIN_PLAYER_START);
        g_ecx = a + PC_AIRCRAFT_GOAL;
        flags(FK_ADD, a, PC_AIRCRAFT_GOAL);
        store(g_ecx, 4, MEM32(source));
        g_edx = MEM32(source + 4);
        store(g_ecx + 4, 4, g_edx);
        g_eax = MEM32(source + 8);
        store(g_ecx + 8, 4, g_eax);
        if (mode == FC_SKY_ESCORT) {
            g_ecx = MEM32(PC_SESSION);
            store(g_ecx + PC_SESSION_EVENT, 4, 1);
        }
    }
    g_esp += 4;
}

/* Each interior entry inherits a live controller frame. Keep the candidate
   handles and scores there, since a callback can run after some of them
   have already been reused for purchase counters. Both entry paths use
   the same ranking, targeting and order policies in sky_captain_rules.c. */
typedef enum {
    SKY_BEGIN,
    SKY_VISIT,
    SKY_INSPECT,
    SKY_HOME_DREADNOUGHT,
    SKY_HOME_TANK,
    SKY_HOME_AIRCRAFT,
    SKY_COUNT_HOME,
    SKY_OPPONENT,
    SKY_PLAYER,
    SKY_DREADNOUGHT,
    SKY_TANK,
    SKY_AIRCRAFT,
    SKY_CAPTURE_TARGET,
    SKY_ADVANCE,
    SKY_PROTECT,
    SKY_ESCORT_REFRESH,
    SKY_PATROL_REFRESH,
    SKY_RANGE_ROOT,
    SKY_RANGE_TEST,
    SKY_ASSIGN,
    SKY_COURSE_REFRESH,
    SKY_COURSE,
    SKY_FALLBACK,
    SKY_NEUTRAL,
    SKY_APPROACH,
    SKY_IDLE,
    SKY_OVERRIDE_REFRESH,
    SKY_OVERRIDE,
    SKY_MODE,
    SKY_ORDERS,
    SKY_CLAIMS,
    SKY_PICK_POST,
    SKY_TRY_POST,
    SKY_NEXT_POST,
    SKY_DONE
} SkyPhase;
/* Several locals have a second life after the scan. Offset 8 goes from
   a friendly aircraft handle to a count of misses to an order offset. */
enum { CLASS = 0x84, SCAN_CLASS_INDEX = 0x4c, SAVED_MODE = SCAN_CLASS_INDEX,
       OPPONENT = 0x15, ESCORT_WEIGHT = 0x24, HOME_COUNT = 4,
       MISSED_POSTS = 8, POST_QUEUE_CURSOR = MISSED_POSTS, DEFENSE_RANGE = 0x14 };

static const struct { uint8_t handle, score; } rank_slot[FC_SKY_CANDIDATES] = {
    [FC_SKY_FRIEND_5] = {0x3c, 0x60}, [FC_SKY_FRIEND_28] = {0x28, 0x64},
    [FC_SKY_FRIEND_9_HIGH] = {0x08, 0x78},
    [FC_SKY_HOME_5] = {0x0c, 0x14}, [FC_SKY_HOME_28] = {0x10, 0x38},
    [FC_SKY_HOME_9_HIGH] = {0x6c, 0x80}, [FC_SKY_HOME_9_LOW] = {0x68, 0x7c},
    [FC_SKY_PLAYER] = {0x34, 0x54}, [FC_SKY_OP_5] = {0x2c, 0x70},
    [FC_SKY_OP_28] = {0x30, 0x74}, [FC_SKY_OP_9_LOW] = {0x40, 0x58},
    [FC_SKY_OP_9_HIGH] = {0x50, 0x44}, [FC_SKY_OP_36] = {0x48, 0x5c},
    [FC_SKY_NEUTRAL_36] = {0x1c, 0x20}
};

#define LOCAL(slot) MEM32(g_ebp - (slot))
#define ARG MEM32(g_ebp + 8)
static uint32_t candidate(FcSkyChoice k) { return LOCAL(rank_slot[k].handle); }
static int32_t score(FcSkyChoice k) { return fc_sky_signed(LOCAL(rank_slot[k].score)); }
/* An empty slot has no initialized score. */
static FcSkyRank read_rank(FcSkyChoice k) {
    uint32_t handle = candidate(k);
    return (FcSkyRank){handle, handle ? score(k) : 0};
}
static uint32_t mission(void) { return MEM32(PC_SESSION); }
static uint32_t team(void) { return MEM8(g_ebx + PC_ACTOR_TEAM); }
static uint32_t field(unsigned offset) { return MEM32(g_edi + offset); }
static int32_t amount(unsigned offset) { return fc_sky_signed(field(offset)); }
static int16_t signed_half(uint16_t value) {
    return (int16_t)(value > INT16_MAX ? (int32_t)value - 65536 : value);
}
static uint32_t low_byte(uint32_t value, uint32_t byte) {
    return (value & 0xffffff00u) | byte;
}
static void compare_byte(uint32_t a, uint32_t b) {
    flags(FK_NARROW(FK_CMP, 24), a << 24, b << 24);
}
static void test_byte(uint32_t byte) {
    flags(FK_NARROW(FK_TEST, 24), byte << 24, byte << 24);
}

/* The guest root, stream and three helpers remain individually selectable.
   Publish the real arguments before calling through their normal adapters.
   In particular the following call can observe flags from caller cleanup. */
static void invoke(void (*fn)(void), unsigned nargs, uint32_t arg, uint32_t target) {
    uint32_t caller = g_cur_func;
    if (nargs > 1) { g_esp -= 4; MEM32(g_esp) = target; }
    if (nargs) { g_esp -= 4; MEM32(g_esp) = arg; }
    g_esp -= 4;
    MEM32(g_esp) = RECOMP_RETADDR;
    fn();
    if (nargs) flags(FK_ADD, g_esp, nargs * 4);
    g_esp += nargs * 4;
    g_cur_func = caller;
}
static uint32_t next_word(void) {
    invoke(FC_ENTRY(fc_guest_rng_draw_primary), 0, 0, 0);
    return g_eax;
}
static void set_course(uint32_t handle) {
    invoke(FC_ENTRY(fc_guest_move_target), 2, g_ebx, handle);
}
static void set_aim(uint32_t handle) {
    invoke(FC_ENTRY(fc_guest_weapon_target), 2, g_ebx, handle);
}
static void refresh_goal(void) {
    invoke(FC_ENTRY(fc_guest_set_sky_captain_goal), 1, g_ebx, 0);
}

/* Claiming an outpost transfers ownership before debiting 30 points.
   Reacquire the live session after each store. A false return means the
   purchase succeeded and the remaining budget stops this pass. */
static bool buy_post_and_can_continue(unsigned post) {
    if (!field(0x88)) {
        uint32_t controller = MEM32(PC_CAPTAIN_ACTOR);
        uint32_t now = MEM32(PC_MISSION_CLOCK);
        store(owner_of(controller) + PC_CAPTAIN_CLAIM_CLOCK, 4, now);
        g_edi = mission();
    }
    store(g_edi + post, 4, team());
    uint32_t balance = mission() + PC_SESSION_CPU_POINTS;
    store(balance, 4, fc_sky_debit(MEM32(balance), FC_SKY_OUTPOST_PRICE));
    g_edi = mission();
    return amount(PC_SESSION_CPU_POINTS) >= fc_sky_signed(g_ecx);
}

/* This scan uses the four ownership words in policy order, independently
   of which post the captain chose to approach. Count an unaffordable slot
   only if visited. An early stop after a purchase leaves later slots unseen. */
static void claim_posts(SkyPhase phase) {
    if (phase == SKY_CLAIMS) {
        g_esi = LOCAL(MISSED_POSTS) = 0;
        g_ecx = FC_SKY_OUTPOST_PRICE;
        phase = SKY_PICK_POST;
    }
    for (;;) {
        if (phase == SKY_PICK_POST) {
            unsigned policy = MEM8(owner_of(g_ebx) + PC_CAPTAIN_POLICY);
            g_eax = fc_sky_claim_slot(policy, g_esi);
        }
        if (phase != SKY_NEXT_POST) {
            unsigned post = PC_SESSION_OUTPOSTS + 4 * g_eax;
            uint32_t owner = field(post);
            int32_t available = owner ? 0 : amount(PC_SESSION_CPU_POINTS);
            switch (fc_sky_post_action(owner,available,fc_sky_signed(g_ecx))) {
            case FC_POST_OWNED: break;
            case FC_POST_MISSED: ++LOCAL(MISSED_POSTS); break;
            case FC_POST_CLAIM:
                if (!buy_post_and_can_continue(post)) return;
                break;
            }
        }
        if (fc_sky_signed(++g_esi) >= FC_SKY_OUTPOSTS) break;
        phase = SKY_PICK_POST;
    }
}

static uint32_t debit_points(uint32_t cost) {
    uint32_t p = mission() + PC_SESSION_CPU_POINTS;
    uint32_t next = fc_sky_debit(MEM32(p), cost);
    store(p, 4, next);
    return next;
}

/* Every ordinary order publishes its queue before debiting funds, then
   reserves the units. Reacquire the mission at each publication. */
static uint32_t reserve_units(unsigned queue, uint32_t count) {
    bool air = (queue & 4) != 0;
    store(g_edi + queue, 4, field(queue) + count);
    uint32_t balance = debit_points(fc_sky_price(count, queue >= PC_SESSION_POST_ORDERS));
    g_ecx = mission();
    uint32_t p = g_ecx + (air ? PC_SESSION_CPU_AIR : PC_SESSION_CPU_GROUND);
    g_edx = MEM32(p) + count;
    store(p, 4, g_edx);
    g_edi = mission();
    return balance;
}

static void order_batch(FcSkyDraw kind, unsigned queue, int32_t difficulty,
                        uint32_t word, uint32_t event) {
    bool air = kind == FC_SKY_ESCORT_AIR;
    int32_t previous = amount(air ? PC_SESSION_CPU_AIR : PC_SESSION_CPU_GROUND);
    FcSkyReservation order = fc_sky_reservation(kind,difficulty,word,event,previous);
    g_ecx = (uint32_t)order.capacity;
    g_eax = (uint32_t)order.units;
    if (order.patrol) g_esi = (uint32_t)order.minimum;
    if (order.units < order.minimum) return;
    uint32_t funds = field(PC_SESSION_CPU_POINTS);
    if (kind != FC_SKY_PATROL_HOME) g_ecx = funds;
    if (fc_sky_signed(order.cost) <= fc_sky_signed(funds)) {
        uint32_t balance = reserve_units(queue, (uint32_t)order.units);
        if (order.patrol) g_esi = balance;
    }
}

static void escort_orders(bool air) {
    for (unsigned i = 0; i < 2; ++i) {
        unsigned offset = PC_SESSION_OUTPOSTS + 4*i;
        ARG = offset;
        uint32_t owner, side;
        if (air) {
            g_eax = offset;
            g_ecx = owner = field(offset);
            g_edx = side = team();
            g_esi = 8*i;
        } else {
            if (i) g_eax = offset;
            g_edx = offset;
            g_ecx = side = team();
            owner = field(offset);
            g_esi = PC_SESSION_POST_ORDERS + 8*i;
        }
        if (owner == side) {
            flags(FK_CMP, owner, side);
            uint32_t word = next_word();
            g_edi = mission();
            int32_t level = amount(PC_SESSION_LEVEL);
            order_batch(air ? FC_SKY_ESCORT_AIR : FC_SKY_ESCORT_GROUND,
                        PC_SESSION_POST_ORDERS + (air ? 4 : 0) + 8*i, level, word, 0);
        }
    }
    g_eax = ARG = PC_SESSION_OUTPOSTS + 8;
}

static bool patrol_permitted(void) {
    g_ecx = owner_of(g_ebx);
    uint8_t policy = MEM8(g_ecx + PC_CAPTAIN_POLICY);
    g_eax = low_byte(g_eax, policy);
    bool bypass = policy <= 1 && fc_sky_bypass_counter(policy,amount(PC_SESSION_LEVEL));
    if (!bypass) {
        g_eax = LOCAL(MISSED_POSTS);
        if (fc_sky_signed(g_eax) > 0) return false;
        /* The group 3 counters track admitted attempts and later releases.
           On stock PA maps this is the Dreadnought group. Merely paying
           for one does not advance either counter. */
        uint32_t counters = g_ecx + PC_ORDER_CPU_COUNTERS;
        uint32_t admitted = MEM16(pc_order_counter(counters,2,PC_ORDER_CREATED));
        g_eax = (g_eax & 0xffff0000u) | admitted;
        if (admitted <= MEM16(pc_order_counter(counters,2,PC_ORDER_RELEASED))) return false;
    }
    g_eax = field(PC_SESSION_CPU_GROUND);
    FcSkyPatrolGate gate = fc_sky_patrol_gate(field(PC_SESSION_LEVEL),fc_sky_signed(g_eax));
    g_edx = gate.minimum;
    g_ecx = (uint32_t)gate.capacity;
    return gate.allowed;
}

static void patrol_ground(void) {
    for (unsigned i = 0; i < 2; ++i) {
        g_ecx = ARG = PC_SESSION_OUTPOSTS + 4*i;
        LOCAL(POST_QUEUE_CURSOR) = PC_SESSION_POST_ORDERS + 8*i;
        g_eax = team();
        uint32_t owner = field(g_ecx);
        if (owner == g_eax) {
            g_esi = field(PC_SESSION_LEVEL);
            flags(FK_CMP, owner, g_eax);
            uint32_t word = next_word();
            g_edi = mission();
            order_batch(FC_SKY_PATROL_GROUND, LOCAL(POST_QUEUE_CURSOR), fc_sky_signed(g_esi), word, 0);
        }
        g_edx = LOCAL(POST_QUEUE_CURSOR) + 8;
    }
    ARG = PC_SESSION_OUTPOSTS + 8;
    LOCAL(POST_QUEUE_CURSOR) = g_edx;
    g_eax = field(0x88);
    if (g_eax || amount(PC_SESSION_LEVEL) >= 5) {
        g_eax = MEM8(owner_of(g_ebx) + PC_CAPTAIN_OTHER);
        g_ecx = field(PC_SESSION_OUTPOSTS);
        if (g_ecx != g_eax || field(PC_SESSION_OUTPOSTS + 4) != g_eax) return;
    }
    uint32_t ground = field(PC_SESSION_CPU_GROUND);
    if (fc_sky_signed(ground) >= 2) return;
    g_esi = field(PC_SESSION_LEVEL);
    flags(FK_CMP, ground, 2);
    uint32_t word = next_word();
    g_edi = mission();
    uint32_t event = field(0x84);
    order_batch(FC_SKY_PATROL_HOME, PC_SESSION_HOME_QUEUE, fc_sky_signed(g_esi), word, event);
}

/* Publish the payment first, then reacquire the session for global 46.
   The mission owns the link from that word to a template. A later
   FC_SPAWN_REQUEST can still fail at the template's live limit. */
static void reserve_dreadnought(void) {
    uint32_t funds = field(PC_SESSION_CPU_POINTS);
    g_eax = funds;
    FcSkyPatrolOrder order = fc_sky_patrol_special(funds);
    if (!order.paid) return;
    store(g_edi + PC_SESSION_CPU_POINTS, 4, order.balance);
    g_eax = mission();
    uint32_t queue = g_eax + PC_SESSION_SPECIAL_QUEUE;
    store(queue, 4, MEM32(queue) + 1);
    g_edi = mission();
}

/* Spend after outposts and before testing ordinary ground capacity. */
static void patrol_orders(void) {
    if (!candidate(FC_SKY_FRIEND_28)) reserve_dreadnought();
    else g_eax = candidate(FC_SKY_FRIEND_28);
    if (patrol_permitted()) patrol_ground();
    g_edx = owner_of(g_ebx);
    unsigned policy = MEM8(g_edx + PC_CAPTAIN_POLICY);
    g_eax = low_byte(g_eax, policy);
    test_byte(policy);
    if (policy) return;
    uint32_t air = field(PC_SESSION_CPU_AIR);
    flags(FK_CMP, air, 1);
    if (fc_sky_signed(air) >= 1) return;
    uint32_t word = next_word();
    g_edx = mission();
    int32_t reserved = fc_sky_signed(MEM32(g_edx + PC_SESSION_CPU_AIR));
    g_ecx = MEM32(g_edx + PC_SESSION_CPU_POINTS);
    int32_t n = fc_sky_seed_air(word,reserved,fc_sky_signed(g_ecx));
    g_eax = (uint32_t)n;
    flags(FK_TEST, g_eax, g_eax);
    if (n > 0) {
        uint32_t p = g_edx + PC_SESSION_HOME_QUEUE + 4;
        store(p, 4, MEM32(p) + g_eax);
        debit_points(g_eax);
        g_ecx = mission();
        uint32_t previous = MEM32(g_ecx + PC_SESSION_CPU_AIR);
        flags(FK_ADD, previous, g_eax);
        store(g_ecx + PC_SESSION_CPU_AIR, 4, previous + g_eax);
    }
}

static void place_orders(void) {
    g_eax = owner_of(g_ebx);
    if (MEM8(g_eax + PC_CAPTAIN_MODE) == FC_SKY_ESCORT) {
        escort_orders(false);
        if (amount(PC_SESSION_CPU_GROUND) > 11) escort_orders(true);
    }
    g_edx = owner_of(g_ebx);
    uint32_t mode = MEM8(g_edx + PC_CAPTAIN_MODE);
    g_eax = low_byte(g_eax, mode);
    test_byte(mode);
    if (mode == FC_SKY_PATROL) patrol_orders();
}

/* Defense draws occur before capacity and funds checks. They advance
   the same shared stream even when the reservation ultimately fails. */
static void defend_from_posts(void) {
    for (unsigned i = 2; i < 4; ++i) {
        g_ecx = ARG = PC_SESSION_OUTPOSTS + 4*i;
        g_esi = 8*i;
        g_eax = team();
        uint32_t owner = field(g_ecx);
        if (owner == g_eax) {
            flags(FK_CMP, owner, g_eax);
            uint32_t word = next_word();
            g_edi = mission();
            int32_t air = amount(PC_SESSION_CPU_AIR);
            uint32_t funds = field(PC_SESSION_CPU_POINTS);
            FcSkyPostDefense order = fc_sky_post_defense(word,air,fc_sky_signed(funds));
            g_ecx = order.available;
            /* The half-funds path publishes the sign extension. */
            g_edx = order.limited ? 0u - (order.available >> 31) : order.cost;
            if (order.units > 0) reserve_units(PC_SESSION_POST_ORDERS + 4 + 8*i, (uint32_t)order.units);
        }
    }
    ARG = PC_SESSION_OUTPOSTS + 16;
}

static void defend_orders(void) {
    if (fc_sky_ground_alert(amount(PC_SESSION_LEVEL),read_rank) &&
        amount(PC_SESSION_CPU_GROUND) < FC_SKY_UNIT_LIMIT && amount(PC_SESSION_CPU_POINTS) > 0) {
        reserve_units(PC_SESSION_HOME_QUEUE, 1);
    }
    uint32_t p = owner_of(g_ebx);
    uint32_t x = MEM32(g_ebx + PC_ACTOR_X);
    uint32_t dx = x - MEM32(p + PC_CAPTAIN_HOME);
    uint32_t home_z = MEM32(p + PC_CAPTAIN_HOME + 8);
    uint32_t dz = MEM32(g_ebx + PC_ACTOR_Z) - home_z;
    uint32_t level = ARG = field(PC_SESSION_LEVEL);
    g_edx = level << 16;
    LOCAL(DEFENSE_RANGE) = (uint32_t)fc_sky_planar(dx, dz) - g_edx;
    bool close = fc_sky_signed(LOCAL(DEFENSE_RANGE)) < 0x80000;
    g_ecx = field(PC_SESSION_CPU_AIR);
    g_eax = fc_shift_signed(level, 2) + 4;
    if (fc_sky_signed(g_ecx) < fc_sky_signed(g_eax)) {
        if (close) {
            level = field(PC_SESSION_LEVEL);
            g_esi = fc_shift_signed(level, 2);
            g_flag_cf = (level >> 1) & 1;
            g_flag_k = FK_EFLAGS;
            g_flag_a = recomp_flags_pack(g_esi, g_flag_cf, 0, 0);
            g_flag_b = 0;
            uint32_t word = next_word();
            g_edi = mission();
            g_edx = field(PC_SESSION_CPU_AIR);
            int32_t funds = amount(PC_SESSION_CPU_POINTS);
            int32_t n = fc_sky_defend_air(fc_sky_signed(g_esi), word, fc_sky_signed(g_edx), funds);
            g_ecx = (uint32_t)n + 4 - 2*g_esi;
            if (n > 0) reserve_units(PC_SESSION_HOME_QUEUE + 4, (uint32_t)n);
        }
        if (close || amount(PC_SESSION_CPU_AIR) < 10) defend_from_posts();
    }
    if (close && !candidate(FC_SKY_FRIEND_9_HIGH)) {
        g_eax = 0;
        g_esi = field(PC_SESSION_CPU_POINTS);
        flags(FK_ADD, g_edi, PC_SESSION_CPU_POINTS);
        g_edi += PC_SESSION_CPU_POINTS;
        uint32_t draw = next_word();
        if (fc_sky_defense_special(g_esi,draw)) {
            store(g_edi, 4, fc_sky_debit(g_esi, FC_SKY_SPECIAL_PRICE));
            uint32_t fortress_queue = mission() + PC_SESSION_SPECIAL_QUEUE + 4;
            store(fortress_queue, 4, MEM32(fortress_queue) + 1);
        }
        g_edi = mission();
    }
}

static SkyPhase finalize_targets(void) {
    g_ecx = owner_of(g_ebx);
    g_eax = LOCAL(SAVED_MODE);
    g_edx = MEM8(g_ecx + PC_CAPTAIN_MODE);
    if (g_eax != g_edx) {
        flags(FK_CMP, g_eax, g_edx);
        refresh_goal();
        g_edi = mission();
    }
    g_eax = MEM32(g_ebx + PC_AIRCRAFT_CADENCE + PC_CADENCE_TARGET);
    if (!g_eax) {
        uint8_t selector = MEM8(g_ebx + PC_AIRCRAFT_CADENCE + PC_CADENCE_FIELD);
        if (selector != 4) {
            compare_byte(selector, 4);
            set_aim(0);
            g_edi = mission();
        }
    }
    /* Defense skips outpost purchases. Its Sky Fortress order has its
       own threshold and uses the next queue word. */
    if (MEM8(owner_of(g_ebx) + PC_CAPTAIN_MODE) != FC_SKY_DEFEND) return SKY_CLAIMS;
    defend_orders();
    return SKY_ORDERS;
}

static void change_mode(uint32_t owner, uint8_t mode) {
    store(owner + PC_CAPTAIN_MODE, 1, mode);
    store(mission() + PC_SESSION_CPU_MODE, 4, mode);
    g_edi = mission();
}

/* Aim distance uses the full root, even for the branch that later
   substitutes its existing priority score. The final square is live
   independently at the shared range entry. */
static void range_root(void) {
    flags(FK_ADD, g_eax, g_ecx);
    g_eax += g_ecx;
    invoke(FC_ENTRY(fc_guest_sqrt_q16), 1, g_eax, 0);
}
static uint32_t weapon_range(void) {
    return (uint32_t)signed_half(MEM16(g_ebx + PC_AIRCRAFT_CADENCE + PC_CADENCE_RANGE)) << 4;
}
static void measure_target(FcSkyChoice key) {
    uint32_t x = MEM32(g_esi + PC_ACTOR_X);
    uint32_t dx = x - MEM32(g_ebx + PC_ACTOR_X);
    uint32_t dz;
    if (key == FC_SKY_OP_9_HIGH) {
        uint32_t z = MEM32(g_esi + PC_ACTOR_Z);
        dz = z - MEM32(g_ebx + PC_ACTOR_Z);
    } else {
        g_edi = MEM32(g_ebx + PC_ACTOR_Z);
        dz = MEM32(g_esi + PC_ACTOR_Z) - g_edi;
    }
    ARG = dx;
    LOCAL(HOME_COUNT) = dz;
    g_ecx = fc_sky_square(dx);
    g_eax = fc_sky_square(dz);
    g_edx = g_eax & 0xffff0000u;
    range_root();
    if (key == FC_SKY_HOME_28 || key == FC_SKY_HOME_5 || key == FC_SKY_PLAYER)
        g_ecx = weapon_range();
    else g_edx = weapon_range();
    if (key == FC_SKY_OP_9_HIGH) g_eax = LOCAL(rank_slot[key].score);
}
static bool in_range(uint32_t distance, uint32_t limit) {
    flags(FK_CMP, distance, limit);
    return fc_sky_reachable(fc_sky_signed(distance), fc_sky_signed(limit));
}

static bool has_course_and_aim(uint32_t target) {
    return MEM32(g_ebx + PC_AIRCRAFT_TARGET) == target &&
           MEM32(g_ebx + PC_AIRCRAFT_CADENCE + PC_CADENCE_TARGET) == target;
}

static void protect_home(void) {
    g_edx = owner_of(g_ebx);
    g_eax = candidate(FC_SKY_HOME_5);
    if (MEM8(g_edx + PC_CAPTAIN_MODE) != FC_SKY_DEFEND) return;
    int32_t home_count = fc_sky_signed(g_ecx);
    FcSkyRank dreadnought = {g_esi, 0}, tank = {g_eax, 0};
    if (dreadnought.handle && tank.handle) {
        g_ecx = LOCAL(rank_slot[FC_SKY_HOME_5].score);
        g_edx = LOCAL(rank_slot[FC_SKY_HOME_28].score);
        tank.score = fc_sky_signed(g_ecx);
        dreadnought.score = fc_sky_signed(g_edx);
    }
    FcSkyChoice order = fc_sky_protect(dreadnought, tank, home_count);
    if (order == FC_SKY_NO_TARGET || order == FC_SKY_PLAYER) {
        if (order == FC_SKY_NO_TARGET) {
            change_mode(g_edx, FC_SKY_PATROL);
        } else {
            g_eax = MEM32(PC_PLAYER_ACTORS);
            g_ecx = MEM32(g_ebx + PC_AIRCRAFT_TARGET);
            if (g_ecx != g_eax) {
                flags(FK_CMP, g_ecx, g_eax);
                set_course(g_eax);
                g_edi = mission();
            }
        }
        return;
    }
    bool target_is_tank = order == FC_SKY_HOME_5;
    uint32_t target = target_is_tank ? tank.handle : dreadnought.handle;
    if (has_course_and_aim(target)) return;
    uint32_t current = MEM32(g_ebx + PC_AIRCRAFT_CADENCE + PC_CADENCE_TARGET);
    if (target_is_tank) {
        g_ecx = current;
        g_esi = target;
    }
    if (current != target) {
        measure_target(order);
        if (in_range(g_eax, g_ecx)) set_aim(target);
        g_edi = mission();
    }
    current = MEM32(g_ebx + PC_AIRCRAFT_TARGET);
    if (current != target) {
        if (target_is_tank) g_edx = target;
        flags(FK_CMP, current, target);
        set_course(target);
        g_edi = mission();
    }
}

static void escort(void) {
    g_ecx = owner_of(g_ebx);
    uint8_t mode = MEM8(g_ecx + PC_CAPTAIN_MODE);
    if (mode == FC_SKY_DEFEND) return;
    uint8_t next = fc_sky_after_threats(mode, fc_sky_signed(LOCAL(ESCORT_WEIGHT)));
    if (mode != next) {
        change_mode(g_ecx, next);
        g_ecx = g_edi;
    }
    g_eax = owner_of(g_ebx);
    if (MEM8(g_eax + PC_CAPTAIN_MODE) != FC_SKY_ESCORT) return;
    FcSkyRank dreadnought = read_rank(FC_SKY_FRIEND_28);
    FcSkyRank tank = read_rank(FC_SKY_FRIEND_5);
    FcSkyChoice follow = fc_sky_escort(dreadnought, tank);
    g_edx = dreadnought.handle;
    if (follow == FC_SKY_FRIEND_28) {
        g_ecx = MEM32(g_ebx + PC_AIRCRAFT_TARGET);
        if (g_ecx == g_edx) return;
        g_eax = MEM32(g_ebx + PC_AIRCRAFT_CADENCE + PC_CADENCE_TARGET);
        uint32_t target = g_edx;
        if (g_eax) flags(FK_TEST, g_eax, g_eax);
        else {
            g_eax = candidate(FC_SKY_NEUTRAL_36);
            if (!g_eax) flags(FK_TEST, 0, 0);
            else if (score(FC_SKY_NEUTRAL_36) >= 0x10000)
                flags(FK_CMP, (uint32_t)score(FC_SKY_NEUTRAL_36), 0x10000);
            else {
                if (g_ecx == g_eax) return;
                flags(FK_CMP, g_ecx, g_eax);
                target = g_eax;
            }
        }
        set_course(target);
        g_edi = mission();
    } else if (follow == FC_SKY_FRIEND_5) {
        g_esi = tank.handle;
        uint32_t current = MEM32(g_ebx + PC_AIRCRAFT_TARGET);
        if (current == g_esi) return;
        flags(FK_CMP, current, g_esi);
        set_aim(0);
        set_course(g_esi);
        g_edi = mission();
    } else {
        change_mode(g_eax, FC_SKY_PATROL);
        g_edx = g_edi;
    }
}

/* Patrol already chose the course. Read the weapon again after any
   target setters. The player can draw fire without changing that course. */
static void consider_player_aim(void) {
    uint32_t player = g_esi = candidate(FC_SKY_PLAYER);
    if (!player) return;
    uint32_t aim = g_eax = MEM32(g_ebx + PC_AIRCRAFT_CADENCE + PC_CADENCE_TARGET);
    if (fc_sky_keep_aim(aim, player, candidate)) return;
    measure_target(FC_SKY_PLAYER_OVERRIDE);
    if (in_range(g_eax, g_edx)) {
        set_aim(g_esi);
        store(mission() + PC_SESSION_EVENT, 4, 2);
    }
    g_edi = mission();
}

/* Follow the selected actor without undoing a prior target setter, root
   call, or comparison when the caller resumes after that step. */
static void approach_target(SkyPhase phase) {
    if (phase == SKY_RANGE_ROOT) {
        range_root();
        g_edx = weapon_range();
        phase = SKY_RANGE_TEST;
    }
    if (phase == SKY_RANGE_TEST)
        phase = in_range(g_eax, g_edx) ? SKY_ASSIGN : SKY_COURSE_REFRESH;
    if (phase == SKY_ASSIGN) {
        set_aim(g_esi);
        phase = SKY_COURSE_REFRESH;
    }
    if (phase == SKY_COURSE_REFRESH) {
        g_edi = mission();
        phase = SKY_COURSE;
    }
    if (phase == SKY_FALLBACK) {
        g_ecx = candidate(FC_SKY_NEUTRAL_36);
        phase = g_ecx ? SKY_NEUTRAL : g_eax ? SKY_APPROACH : SKY_IDLE;
    }
    if (phase == SKY_NEUTRAL) {
        g_eax = candidate(FC_SKY_NEUTRAL_36);
        phase = SKY_APPROACH;
    }
    if (phase == SKY_COURSE || phase == SKY_APPROACH) {
        uint32_t target = phase == SKY_COURSE ? g_esi : g_eax;
        uint32_t current = MEM32(g_ebx + PC_AIRCRAFT_TARGET);
        if (current != target) {
            flags(FK_CMP, current, target);
            set_course(target);
            g_edi = mission();
        }
    } else if (phase == SKY_IDLE) {
        uint8_t state = MEM8(g_ebx + PC_AIRCRAFT_MOVEMENT);
        if (state != FC_FLIGHT_RETURNING) {
            compare_byte(state, FC_FLIGHT_RETURNING);
            store(g_ebx + PC_AIRCRAFT_MOVEMENT, 1, FC_FLIGHT_RETURNING);
            refresh_goal();
            g_edi = mission();
        }
    } else if (phase == SKY_OVERRIDE_REFRESH) g_edi = mission();
    consider_player_aim();
}

/* Actor classes have three independent filters. Runtime decisions use
   class roles directly. Only the reference runner consumes jump tables. */
#define check_route(phase, index, order, jumps) ((void)0)

static bool record_best(FcSkyChoice key, uint32_t distance) {
    uint32_t old = candidate(key);
    if (!fc_sky_improves(old, old ? score(key) : 0, fc_sky_signed(distance))) return false;
    LOCAL(rank_slot[key].handle) = g_esi;
    LOCAL(rank_slot[key].score) = distance;
    return true;
}

static SkyPhase visit_actor(void) {
    if (!MEM32(g_esi + PC_ACTOR_ID)) return SKY_ADVANCE;
    unsigned kind = MEM8(g_esi + PC_ACTOR_CLASS);
    g_ebx = low_byte(g_ebx, kind);
    LOCAL(CLASS) = kind;
    LOCAL(SCAN_CLASS_INDEX) = kind - 1;
    if (kind - 1 > 35) return SKY_ADVANCE;
    SkyPhase phase = SKY_ADVANCE;
    switch (kind) {
    case FC_CLASS_PLAYER: case FC_CLASS_ANIMATED: case 6: case FC_CLASS_TURRET:
    case FC_CLASS_AIRCRAFT: case FC_CLASS_SQUAD: case FC_CLASS_CAPTURE:
        phase = SKY_INSPECT;
    }
    check_route(phase, kind - 1, 0x422a6c, 0x422a54);
    return phase;
}

/* Each improvement adds escort weight, even if a later actor displaces
   this one. Measure from the stored start, regardless of where the
   player has moved since then. */
static void rank_from_player_start(unsigned kind, uint32_t owner) {
    uint32_t z = MEM32(g_esi + PC_ACTOR_Z);
    uint32_t x = MEM32(g_esi + PC_ACTOR_X);
    uint32_t dx = x - MEM32(owner + PC_CAPTAIN_PLAYER_START);
    uint32_t dz = z - MEM32(owner + PC_CAPTAIN_PLAYER_START + 8);
    int32_t d = fc_sky_planar(dx, dz);
    uint8_t damage = kind == FC_CLASS_AIRCRAFT ? MEM8(g_esi + PC_ACTOR_DAMAGE_KIND) : 0;
    FcSkySight ally = fc_sky_friendly(kind, damage, d);
    if (ally.slot != FC_SKY_NO_TARGET && record_best(ally.slot, d) && ally.weight)
        LOCAL(ESCORT_WEIGHT) += ally.weight;
}

static SkyPhase inspect_actor(void) {
    unsigned kind = (uint8_t)g_ebx;
    uint32_t self = ARG;
    unsigned side = MEM8(g_esi + PC_ACTOR_TEAM);
    uint32_t owner = owner_of(self);
    unsigned other = MEM8(owner + PC_CAPTAIN_OTHER);
    MEM8(g_ebp - OPPONENT) = other;
    if (side != other && !(kind == FC_CLASS_CAPTURE && side != MEM8(self + PC_ACTOR_TEAM)) &&
        kind != FC_CLASS_TURRET) {
        if (side == MEM8(self + PC_ACTOR_TEAM)) rank_from_player_start(kind, owner);
        return SKY_ADVANCE;
    }
    /* These classes get a separate ranking relative to home before
       the captain-relative scan continues. */
    if (kind != FC_CLASS_ANIMATED && kind != FC_CLASS_TURRET &&
        kind != FC_CLASS_AIRCRAFT && kind != FC_CLASS_SQUAD)
        return SKY_OPPONENT;
    uint32_t x = MEM32(g_esi + PC_ACTOR_X);
    uint32_t dx = x - MEM32(owner + PC_CAPTAIN_HOME);
    uint32_t z = MEM32(g_esi + PC_ACTOR_Z);
    uint32_t dz = z - MEM32(owner + PC_CAPTAIN_HOME + 8);
    g_ecx = (uint32_t)fc_sky_planar(dx, dz);
    uint32_t category = LOCAL(CLASS);
    SkyPhase phase;
    switch (category) {
    case FC_CLASS_ANIMATED: phase = SKY_HOME_TANK; break;
    case FC_CLASS_TURRET: phase = SKY_COUNT_HOME; break;
    case FC_CLASS_AIRCRAFT: phase = SKY_HOME_AIRCRAFT; break;
    case FC_CLASS_SQUAD: phase = SKY_HOME_DREADNOUGHT; break;
    default: return SKY_OPPONENT;
    }
    check_route(phase, category - 5, 0x422aa4, 0x422a90);
    return phase;
}

static void rank_at_home(SkyPhase phase) {
    int32_t d = fc_sky_signed(g_ecx);
    /* Resumed scans carry the selected branch, even if the actor changed. */
    uint8_t kind, damage = 0;
    bool own = false;
    switch (phase) {
    case SKY_HOME_DREADNOUGHT: kind = FC_CLASS_SQUAD; break;
    case SKY_HOME_TANK: kind = FC_CLASS_ANIMATED; break;
    case SKY_HOME_AIRCRAFT:
        kind = FC_CLASS_AIRCRAFT;
        damage = MEM8(g_esi + PC_ACTOR_DAMAGE_KIND);
        break;
    case SKY_COUNT_HOME:
        kind = FC_CLASS_TURRET;
        own = MEM8(g_esi + PC_ACTOR_TEAM) == MEM8(ARG + PC_ACTOR_TEAM);
        break;
    default: return;
    }
    FcSkySight home = fc_sky_home(kind, damage, d, own);
    if (home.slot != FC_SKY_NO_TARGET) record_best(home.slot, d);
    if (home.weight) LOCAL(HOME_COUNT) += home.weight;
}

/* Use the captain's live X/Z position. The resulting score already
   includes the difficulty adjustment when patrol compares it to a limit. */
static SkyPhase weigh_opponent(void) {
    uint32_t self = ARG;
    uint32_t x = MEM32(g_esi + PC_ACTOR_X);
    uint32_t dx = x - MEM32(self + PC_ACTOR_X);
    uint32_t z = MEM32(self + PC_ACTOR_Z);
    uint32_t dz = MEM32(g_esi + PC_ACTOR_Z) - z;
    g_edi = fc_sky_opponent_score(dx, dz, MEM32(mission() + PC_SESSION_LEVEL));
    g_ecx = fc_magnitude32(dz);
    g_ebx = g_edi - fc_magnitude32(dx);
    g_eax = LOCAL(SCAN_CLASS_INDEX);  /* Zero-based. Class 28 is the last table entry. */
    if (g_eax >= FC_CLASS_SQUAD) return SKY_CAPTURE_TARGET;
    SkyPhase phase;
    switch (g_eax + 1) {
    case FC_CLASS_PLAYER: phase = SKY_PLAYER; break;
    case FC_CLASS_ANIMATED: phase = SKY_TANK; break;
    case FC_CLASS_AIRCRAFT: phase = SKY_AIRCRAFT; break;
    case FC_CLASS_SQUAD: phase = SKY_DREADNOUGHT; break;
    default: phase = SKY_CAPTURE_TARGET; break;
    }
    check_route(phase, g_eax, 0x422ad0, 0x422abc);
    return phase;
}

static void rank_player(void) {
    if (candidate(FC_SKY_PLAYER) && score(FC_SKY_PLAYER) <= fc_sky_signed(g_edi)) return;
    uint32_t state = MEM32(g_esi + PC_ACTOR_PLAYER);
    if (signed_half(MEM16(state + PC_PLAYER_BLINK)) > 0 ||
        signed_half(MEM16(state + PC_PLAYER_PROTECTION)) > 0) return;
    record_best(FC_SKY_PLAYER, g_edi);
}

/* Approach a capturable turret in the world. Paid outposts live in
   the session and are handled separately by claim_posts. */
static void rank_turret_for_approach(void) {
    if (MEM8(g_esi + PC_ACTOR_CLASS) != FC_CLASS_CAPTURE) return;
    unsigned side = MEM8(g_esi + PC_ACTOR_TEAM);
    unsigned other = MEM8(g_ebp - OPPONENT);
    if (side == other) {
        record_best(FC_SKY_OP_36, g_edi);
        return;
    }
    g_edx = ARG;
    unsigned own = MEM8(g_edx + PC_ACTOR_TEAM);
    if (side == own) return;
    /* Even the first neutral turret spends a draw. Later draws perturb
       the previous score, before comparing it with this candidate. */
    g_eax = low_byte(g_eax, side);
    g_ecx = low_byte(g_ecx, other);
    compare_byte(side, own);
    uint32_t draw = next_word();
    uint8_t slot = rank_slot[FC_SKY_NEUTRAL_36].score;
    LOCAL(slot) = fc_sky_capture_score(LOCAL(slot), draw);
    record_best(FC_SKY_NEUTRAL_36, g_edi);
}

static void begin_scan(void) {
    MEM32(g_esp - 4) = g_ebp;
    g_ebp = g_esp - 4;
    g_esp -= 148;
    MEM32(g_esp + 8) = g_ebx;
    MEM32(g_esp + 4) = g_esi;
    MEM32(g_esp) = g_edi;
    g_ebx = ARG;
    g_esi = MEM32(PC_ACTOR_HEAD);
    LOCAL(HOME_COUNT) = LOCAL(ESCORT_WEIGHT) = 0;
    for (unsigned i = 0; i < FC_SKY_CANDIDATES; ++i)
        LOCAL(rank_slot[i].handle) = 0;
}

static SkyPhase scan_targets(SkyPhase phase) {
    if (phase == SKY_BEGIN) {
        begin_scan();
        phase = SKY_VISIT;
    }
    while (g_esi) {
        if (phase == SKY_VISIT) phase = visit_actor();
        if (phase == SKY_INSPECT) phase = inspect_actor();
        if (phase >= SKY_HOME_DREADNOUGHT && phase <= SKY_COUNT_HOME) {
            rank_at_home(phase);
            phase = SKY_OPPONENT;
        }
        if (phase == SKY_OPPONENT) phase = weigh_opponent();
        switch (phase) {
        case SKY_PLAYER: rank_player(); break;
        case SKY_DREADNOUGHT: record_best(FC_SKY_OP_28, g_edi); break;
        case SKY_TANK: record_best(FC_SKY_OP_5, g_edi); break;
        case SKY_AIRCRAFT:
            record_best(fc_sky_heavy_opponent(MEM8(g_esi + PC_ACTOR_DAMAGE_KIND)), g_edi);
            break;
        case SKY_CAPTURE_TARGET: rank_turret_for_approach(); break;
        default: break;
        }
        g_esi = MEM32(g_esi + PC_ACTOR_NEXT);
        phase = SKY_VISIT;
    }
    g_ecx = LOCAL(HOME_COUNT);
    g_ebx = ARG;
    g_edx = owner_of(g_ebx);
    g_edi = mission();
    unsigned previous = MEM8(g_edx + PC_CAPTAIN_MODE);
    LOCAL(SAVED_MODE) = previous;
    g_esi = candidate(FC_SKY_HOME_28);
    bool attacked = g_esi || candidate(FC_SKY_HOME_5);
    uint8_t next = fc_sky_after_scan(previous, attacked, fc_sky_signed(g_ecx));
    if (previous != next) change_mode(g_edx, next);
    return SKY_PROTECT;
}

static SkyPhase patrol_pursuit(void) {
    g_eax = owner_of(g_ebx);
    uint8_t mode = MEM8(g_eax + PC_CAPTAIN_MODE);
    g_ecx = low_byte(g_ecx, mode);
    if (mode != FC_SKY_PATROL) return SKY_MODE;
    /* The scan is complete. Until another actor runs, the chosen target
       and the registers used to approach it share this one ranking. */
    FcSkyRank ranks[FC_SKY_CANDIDATES] = {0};
    for (unsigned i = FC_SKY_PLAYER; i < FC_SKY_CANDIDATES; ++i)
        ranks[i] = read_rank(i);
    g_edx = FC_SKY_PLAYER_SCORE_LIMIT;
    bool player_wounded = false;
    g_esi = ranks[FC_SKY_PLAYER].handle;
    if (g_esi && ranks[FC_SKY_PLAYER].score < FC_SKY_PLAYER_SCORE_LIMIT) {
        int16_t maximum = signed_half(MEM16(g_esi + PC_ACTOR_MAX_HEALTH));
        g_ecx = (g_ecx & 0xffff0000u) | (uint16_t)fc_shift_signed((uint32_t)maximum, 2);
        player_wounded = fc_sky_wounded(signed_half(MEM16(g_esi + PC_ACTOR_HEALTH)), maximum);
    }
    FcSkyPursuit pursuit = fc_sky_pursuit(ranks, player_wounded);
    FcSkyChoice key = pursuit.target;
    if (key == FC_SKY_NO_TARGET) {
        g_eax = g_ecx = 0;
        g_esi = ranks[FC_SKY_OP_9_HIGH].handle;
        return SKY_IDLE;
    }
    /* Each route leaves the previous candidate in ESI. The fallback
       continuation expects the enemy turret in EAX even if it will
       choose the neutral turret first. */
    if (pursuit.fallback) {
        g_eax = ranks[FC_SKY_OP_36].handle;
        g_esi = ranks[FC_SKY_OP_9_HIGH].handle;
        return SKY_FALLBACK;
    }
    if (key == FC_SKY_NEUTRAL_36) {
        g_esi = ranks[FC_SKY_OP_5].handle;
        return SKY_NEUTRAL;
    }
    if (key == FC_SKY_OP_36) {
        g_eax = ranks[FC_SKY_OP_36].handle;
        g_ecx = 0x30000;
        g_esi = ranks[FC_SKY_OP_9_LOW].handle;
        return SKY_APPROACH;
    }
    g_esi = ranks[key].handle;
    if (has_course_and_aim(g_esi)) return SKY_OVERRIDE;
    bool held = MEM32(g_ebx + PC_AIRCRAFT_CADENCE + PC_CADENCE_TARGET) == g_esi;
    if (key == FC_SKY_PLAYER) {
        if (!held) {
            measure_target(key);
            if (in_range(g_eax, g_ecx)) set_aim(g_esi);
            g_edi = mission();
        }
        uint32_t current = MEM32(g_ebx + PC_AIRCRAFT_TARGET);
        if (current != g_esi) {
            flags(FK_CMP, current, g_esi);
            set_course(g_esi);
            store(mission() + PC_SESSION_EVENT, 4, 3);
            return SKY_OVERRIDE_REFRESH;
        }
        return SKY_OVERRIDE;
    }
    if (held) {
        if (key == FC_SKY_OP_9_LOW || key == FC_SKY_OP_9_HIGH) {
            g_ecx = 0x30000;
            g_eax = candidate(key == FC_SKY_OP_9_LOW ? FC_SKY_NEUTRAL_36 : FC_SKY_OP_36);
        }
        return SKY_COURSE;
    }
    measure_target(key);
    return SKY_RANGE_TEST;
}

/* A single pass can leave defense, enter escort and then return to
   patrol if the friendly units sit exactly on their scan boundaries. */
static SkyPhase choose_targets(SkyPhase phase) {
    if (phase == SKY_PROTECT) protect_home();
    if (phase == SKY_ESCORT_REFRESH) g_edi = mission();
    if (phase == SKY_PROTECT || phase == SKY_ESCORT_REFRESH) escort();
    if (phase == SKY_PATROL_REFRESH) g_edi = mission();
    if (phase <= SKY_PATROL_REFRESH) phase = patrol_pursuit();
    if (phase != SKY_MODE) approach_target(phase);
    return SKY_MODE;
}

static void resume_decision(SkyPhase phase) {
    if (phase <= SKY_ADVANCE) phase = scan_targets(phase);
    if (phase <= SKY_OVERRIDE) phase = choose_targets(phase);
    if (phase == SKY_MODE) phase = finalize_targets();
    if (phase >= SKY_CLAIMS && phase <= SKY_NEXT_POST) claim_posts(phase);
    place_orders();
    g_edi = MEM32(g_esp);
    g_esi = MEM32(g_esp + 4);
    g_ebx = MEM32(g_esp + 8);
    g_esp = g_ebp + 8;
    g_ebp = MEM32(g_ebp);
}

void fc_guest_strategy(void) { resume_decision(SKY_BEGIN); }
void fc_guest_resume_sky_visit(void) { resume_decision(SKY_VISIT); }
void fc_guest_resume_sky_inspect(void) { resume_decision(SKY_INSPECT); }
/* Keep the original callback names. The two "air" entries rank class 28,
   the stock Dreadnought. Actual air orders use PC_SESSION_CPU_AIR. */
void fc_guest_resume_sky_home_air(void) { resume_decision(SKY_HOME_DREADNOUGHT); }
void fc_guest_resume_sky_home_ground(void) { resume_decision(SKY_HOME_TANK); }
void fc_guest_resume_sky_home_heavy(void) { resume_decision(SKY_HOME_AIRCRAFT); }
void fc_guest_resume_sky_count_home(void) { resume_decision(SKY_COUNT_HOME); }
void fc_guest_resume_sky_opponent(void) { resume_decision(SKY_OPPONENT); }
void fc_guest_resume_sky_player(void) { resume_decision(SKY_PLAYER); }
void fc_guest_resume_sky_air(void) { resume_decision(SKY_DREADNOUGHT); }
void fc_guest_resume_sky_ground(void) { resume_decision(SKY_TANK); }
void fc_guest_resume_sky_heavy(void) { resume_decision(SKY_AIRCRAFT); }
void fc_guest_resume_sky_outpost(void) { resume_decision(SKY_CAPTURE_TARGET); }
void fc_guest_resume_sky_advance(void) { resume_decision(SKY_ADVANCE); }
void fc_guest_resume_sky_protect(void) { resume_decision(SKY_PROTECT); }
void fc_guest_resume_sky_escort_refresh(void) { resume_decision(SKY_ESCORT_REFRESH); }
void fc_guest_resume_sky_patrol_refresh(void) { resume_decision(SKY_PATROL_REFRESH); }
void fc_guest_resume_sky_range_root(void) { resume_decision(SKY_RANGE_ROOT); }
void fc_guest_resume_sky_range_test(void) { resume_decision(SKY_RANGE_TEST); }
void fc_guest_resume_sky_assign(void) { resume_decision(SKY_ASSIGN); }
void fc_guest_resume_sky_course_refresh(void) { resume_decision(SKY_COURSE_REFRESH); }
void fc_guest_resume_sky_course(void) { resume_decision(SKY_COURSE); }
void fc_guest_resume_sky_fallback(void) { resume_decision(SKY_FALLBACK); }
void fc_guest_resume_sky_neutral(void) { resume_decision(SKY_NEUTRAL); }
void fc_guest_resume_sky_approach(void) { resume_decision(SKY_APPROACH); }
void fc_guest_resume_sky_idle(void) { resume_decision(SKY_IDLE); }
void fc_guest_resume_sky_override_refresh(void) { resume_decision(SKY_OVERRIDE_REFRESH); }
void fc_guest_resume_sky_override(void) { resume_decision(SKY_OVERRIDE); }
void fc_guest_resume_sky_mode(void) { resume_decision(SKY_MODE); }
void fc_guest_resume_sky_orders(void) { resume_decision(SKY_ORDERS); }
void fc_guest_resume_sky_claims(void) { resume_decision(SKY_CLAIMS); }
void fc_guest_resume_sky_pick_post(void) { resume_decision(SKY_PICK_POST); }
void fc_guest_resume_sky_try_post(void) { resume_decision(SKY_TRY_POST); }
void fc_guest_resume_sky_next_post(void) { resume_decision(SKY_NEXT_POST); }

#undef LOCAL
#undef ARG
