/* A complete solo or split update with real timers, scheduled programs
   and mission variables. The actor and drawing doubles check the boundary
   between a shared world update and one or two camera submissions. */
#include "gameplay/missions/rewrite_spawns.h"
#include "gameplay/scripts/rewrite_messages.h"
#include "rendering/software/submit.h"
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "math/native_rng.h"
#include <assert.h>
#include <string.h>
#include <stdlib.h>
#include "platform/game_memory.h"
#include "gameplay/mission_view.h"
#include "rendering/view/rewrite_view_layout.h"
#include "ui/local_play.h"
#include "gameplay/actors/active_roster.h"
#include "gameplay/missions/regions.h"
#include "rendering/view/scene_view.h"
#include "rendering/view/camera.h"
#include "rendering/hud/hud.h"
#include "rendering/effects/effect_pass.h"
#include "resources/game_stream.h"
#include "audio/game_audio.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/scripts/native_expression.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "gameplay/scripts/rewrite_schedule.h"
#include "gameplay/scripts/rewrite_schedule_layout.h"
#include "gameplay/scripts/rewrite_timer.h"

FcRecordPage fc_record_pages[FC_RECORD_PAGES];
static uint32_t ram[0x520000/4];
#define WORD(key) ram[(key)/4]
#define BYTE(key) (((uint8_t *)ram)[key])
enum {
    PAGE=0x10000, USERS=0x12000, BOUND=0x12020, PLAYER=0x20000, STATE=0x30000, WORLD=0x40000,
    BANK=0x50000, RULES=0x60000, TEST=0x70000, FIRE=0x70100
};
static unsigned split,stage;
static unsigned prepared,contacts,submitted,drawn,dividers;
static unsigned map_mask,view_mask;
static FcRandomState expected;

static void draw_primary(void) {
    uint32_t next=fc_draw(&expected.stream[0]).value;
    assert(fc_random_primary()==next);
}
#define RULE(row,field) WORD(pc_rule_field(RULES,row,field))

void fc_select_roster(enum FcSelectionView view) {
    unsigned two=view==FC_TWO_CENTERS;
    assert(two==split && !stage);
    assert(WORD(BANK)==5 && !WORD(BANK+4) && WORD(BANK+8)==UINT32_MAX);
    assert(WORD(BANK+124)==9 && WORD(PC_SCRIPT_TIMERS)==BANK);
    ++stage;
}
void fc_process_actor_commands(void) { assert(stage==1); WORD(PC_MISSION_DELTA)=7; }
void fc_broadcast_active(uint32_t method,uint32_t delta,uint32_t extra) {
    assert(stage==1 && method==6 && delta==7 && !extra);
    ++stage;
}
void fc_process_active(void) { assert(stage==2); }
void fc_notify_nearest(void) {
    assert(stage==2 && submitted==1+split);
    /* Deferred decisions see the stream after both camera passes. */
    draw_primary();
    ++stage;
}
void fc_service_spawns(uint32_t elapsed) {
    assert(stage==3 && elapsed==7 && RULE(0,FC_COUNTDOWN)==2);
    WORD(PC_MISSION_DELTA)=3;
    ++stage;
}
uint32_t fc_stream_first(uint32_t key) {
    /* The countdown is reloaded before the predicate. A nested callback
       can replace the action and update the next row of the same table. */
    assert(RULE(0,FC_COUNTDOWN)==3);
    assert(RULE(0,FC_CONDITION)==TEST);
    if (stage==4) {
        assert(key==88 && WORD(PC_RULE_TABLE)==RULES && WORD(PC_MISSION_DELTA)==3);
        RULE(0,FC_ACTION_PROGRAM)=FIRE;
        WORD(PC_RULE_TABLE)=RULES+0x100;
        WORD(PC_RULE_COUNT)=2;
        WORD(PC_MISSION_DELTA)=11;
    } else {
        assert(stage==5 && key==89 && RULE(0,FC_ACTION_PROGRAM)==FIRE);
        RULE(0,FC_USES)=4;
        RULE(1,FC_USES)=1;
    }
    ++stage;
    return 1;
}
void fc_sweep_actors(void) {
    assert(stage==6 && WORD(PC_RULE_COUNT)==2 && RULE(0,FC_USES)==3);
    assert(RULE(1,FC_USES)==1 && !RULE(1,FC_COUNTDOWN));
    assert(WORD(USERS)==13 && WORD(USERS+4)==22);
    assert(WORD(USERS+8)==33 && WORD(BOUND)==44);
    ++stage;
}

#include "platform/mission_clock.h"
FcMissionClock fc_mission_clock;
uint64_t fc_monotonic_us(void) { return 0; }
void fc_clock_pause(FcMissionClock *c,uint64_t us) { (void)c; (void)us; }
void fc_clock_resume(FcMissionClock *c,uint64_t us) { (void)c; (void)us; }
uint32_t fc_play_ticks(const FcMissionClock *c,uint64_t us) { (void)c; (void)us; return 0; }
unsigned fc_replay_map_clock(unsigned live) { return live; }
void fc_enable_sound(int enabled) { assert(enabled); }
void fc_clear_sound(void) {}
void fc_sound_event(uint32_t event,uint32_t actor) {
    assert(event==62 && actor==PLAYER+((map_mask&1)?0:1024));
}
void fc_transform_lamp(void) {}
void fc_prepare_contacts(void) {
    assert(stage==2 && !contacts && !submitted && prepared==view_mask);
    ++contacts;
}
void fc_update_regions(uint32_t delta) { assert(stage==2 && delta==7); }
void fc_tick_effects(uint32_t delta) { assert(stage==2 && delta==7); }
void fc_submit_view(uint32_t view) {
    assert(view<=split && view==submitted && drawn==(2u<<view)-1);
    ++submitted;
}
void fc_sample_latch(uint32_t buttons,uint32_t latch) { (void)buttons; (void)latch; }
void fc_select_camera(uint32_t slot) { (void)slot; }
void fc_prepare_view(unsigned slot,uint32_t actor,uint32_t basis[9]) {
    assert(actor==PLAYER+1024*slot);
    assert(!contacts && !submitted && !(prepared&(1u<<slot)));
    prepared|=1u<<slot;
    basis[0]=slot+1;
}
void fc_draw_view(unsigned slot,uint32_t actor,const uint32_t basis[9]) {
    assert(actor==PLAYER+1024*slot && basis[0]==slot+1);
    assert(slot==submitted && (view_mask&(1u<<slot)) && contacts==(stage==2));
    drawn|=1u<<slot;
    /* Model effects such as a muzzle flash consume the primary stream
       during game drawing, even when the sprite itself is clipped. */
    draw_primary();
}
void fc_draw_radar(uint32_t actor,uint32_t p,uint32_t r) {
    assert(actor==PLAYER+1024*submitted && p==actor+0x50 && r==actor+0xa0);
}
void fc_draw_tactical(uint32_t actor,uint32_t center) {
    assert(actor==PLAYER+1024*submitted && center==STATE+1024*submitted+0x304);
    assert(map_mask&(1u<<submitted));
    drawn|=1u<<submitted;
}
void fc_view_fade(unsigned slot,int full) { assert(slot<=split && full==!split); }
void fc_draw_radio(uint32_t slot) { assert(split && slot<=1); }
void fc_update_radio(int draw) { assert(split && draw); }
void fc_draw_hud(uint32_t actor) { assert(actor==PLAYER || (split && actor==PLAYER+1024)); }
void fc_draw_panel(uint32_t ink,uint32_t x,uint32_t y,uint32_t w,uint32_t h,int trans) {
    assert(split && !submitted && ink==1 && x==318 && !y && w==2 && h==480 && !trans);
    ++dividers;
}
void fc_draw_text(const char *text,uint32_t x,uint32_t y,uint16_t ink) {
    (void)text; (void)x; (void)y; (void)ink; abort();
}
uint32_t fc_actor_dispatch(enum FcActorHandler target,FcActorMessage message) {
    (void)target; (void)message; abort();
}
uint32_t fc_stream_append(uint32_t key) { (void)key; abort(); }
int fc_stream_request(uint32_t key,uint32_t owner,int force) {
    (void)key; (void)owner; (void)force; abort();
}
#ifdef FC_TEST_MISSION_SCRIPT
void fc_test_program(uint32_t program,uint32_t event,uint32_t initial,uint32_t owner,int complete) {
    (void)program; (void)event; (void)initial; (void)owner;
    assert(complete==0 || complete==1);
}
#endif
uint32_t fc_read_actor_attribute(uint32_t number,uint32_t field) { (void)number; (void)field; abort(); }
int fc_queue_actor_message(uint32_t actor,uint32_t command,uint32_t value,int defer) {
    (void)actor; (void)command; (void)value; (void)defer;
    abort();
}
void fc_notify_actor_list(FcMessageSelector selector,uint32_t key,uint32_t command,uint32_t value) {
    (void)selector; (void)key; (void)command; (void)value;
    abort();
}
void fc_set_graph_node_flag(uint32_t graph,uint32_t close_node,uint32_t index) {
    (void)graph; (void)close_node; (void)index;
    abort();
}
void fc_edit_prop(uint32_t number,uint32_t command,uint32_t value) {
    (void)number; (void)command; (void)value;
    abort();
}
void fc_visit_spawns(FcSpawnSelection which,uint32_t selector,uint32_t method,uint32_t value) {
    (void)which; (void)selector; (void)method; (void)value;
    abort();
}

static void update(unsigned maps,int held) {
    map_mask=maps;
    view_mask=(split?3u:1u)^maps;
    for (unsigned slot=0;slot<=split;++slot) BYTE(STATE+1024*slot+0x310)=(maps>>slot)&1;
    prepared=contacts=submitted=drawn=dividers=0;
    if (split) fc_split_view();
    else fc_single_view();
    assert(submitted==1+split && prepared==view_mask && contacts==!held);
    assert(dividers==(split && (maps&1)));
    assert(BYTE(PC_MISSION_FROZEN)==held && WORD(PC_MISSION_PAUSED)==(unsigned)held);
    assert(!memcmp(fc_random_state(),&expected,sizeof expected));
}

static void mission(unsigned two,unsigned mode,unsigned maps,int held) {
    memset(ram,0,sizeof ram);
    fc_random_seed(0x515e0u);
    fc_seed_streams(&expected,0x515e0u);
    split=two;
    stage=0;
    WORD(PC_SESSION)=WORLD;
    WORD(PC_PLAYER_COUNT)=1+two;
    BYTE(PC_SPLIT)=two;
    WORD(WORLD+PC_SESSION_MODE)=mode;
    WORD(FC_LOCAL_ROLE)=UINT32_MAX;
    for (unsigned i=0;i<2;++i) {
        WORD(PC_PLAYER_ACTORS+4*i)=PLAYER+1024*i;
        WORD(PLAYER+1024*i+0xac)=STATE+1024*i;
    }
    WORD(PC_MISSION_DELTA)=8;
    WORD(PC_SCRIPT_TIMERS)=BANK;
    WORD(BANK)=13;
    WORD(BANK+4)=12;
    WORD(BANK+8)=UINT32_MAX;
    WORD(BANK+124)=17;
    WORD(PC_RULE_TABLE)=RULES;
    WORD(PC_RULE_COUNT)=1;
    RULE(0,FC_USES)=1;
    RULE(0,FC_PERIOD)=4;
    RULE(0,FC_COUNTDOWN)=2;
    RULE(0,FC_CONDITION)=TEST;
    RULE(1,FC_COUNTDOWN)=3;
    /* Both the user bank and a bound reference point inside the same
       record page. All four program writes must be visible to the sweep. */
    WORD(PC_SCRIPT_USERS)=USERS;
    WORD(WORLD+PC_SESSION_REFERENCES)=BOUND;
#define LIT(n) (0x80u+(n))
    const uint8_t test[]={LIT(88),EX_PRIORITY,LIT(0),EX_READ_TIMER,LIT(1),EX_EQUAL,0};
    const uint8_t fire[]={LIT(89),EX_PRIORITY,LIT(13),LIT(0),EX_SET_USER,
                          LIT(22),LIT(1),EX_SET_USER,LIT(33),LIT(2),EX_SET_USER,
                          LIT(44),LIT(0),EX_SET_REFERENCE,0};
    memcpy((uint8_t *)ram+TEST,test,sizeof test);
    memcpy((uint8_t *)ram+FIRE,fire,sizeof fire);
    update(maps,held);
    if (held) {
        assert(!stage && WORD(BANK)==13 && RULE(0,FC_COUNTDOWN)==2);
        update(0,0);
    }
    assert(stage==7 && WORD(BANK)==5 && WORD(PC_MISSION_DELTA)==11);
}

static void advance_bank(uint32_t base) {
    WORD(PC_SCRIPT_TIMERS)=base;
    fc_update_script_timers(8);
}
static void timer_aliases(void) {
    /* Timer storage near a page boundary includes an expiring value
       equal to the step. Later slots still use the original step. */
    memset(ram,0,sizeof ram);
    WORD(PAGE-4)=14;
    WORD(PAGE)=UINT32_MAX;
    WORD(PAGE+4)=8;
    WORD(PAGE+8)=13;
    WORD(PAGE+120)=21;
    advance_bank(PAGE-4);
    assert(WORD(PAGE-4)==6 && WORD(PAGE)==UINT32_MAX);
    assert(!WORD(PAGE+4) && WORD(PAGE+8)==5 && WORD(PAGE+120)==13);
    /* Updating the bank pointer itself must not redirect later writes. */
    WORD(PC_SCRIPT_TIMERS+124)=13;
    advance_bank(PC_SCRIPT_TIMERS);
    assert(WORD(PC_SCRIPT_TIMERS)==PC_SCRIPT_TIMERS-8 && WORD(PC_SCRIPT_TIMERS+124)==5);
}

static void overlapping_rule(void) {
    /* A rule ends at a page boundary. Even when inhibited an empty
       predicate succeeds. A nonempty inhibited action makes no changes. */
    memset(ram,0,sizeof ram);
    uint32_t table=PAGE-20;
    WORD(PC_RULE_COUNT)=1;
    WORD(PC_RULE_TABLE)=table;
    WORD(table)=1;
    WORD(table+4)=4;
    WORD(table+8)=2;
    WORD(table+12)=TEST;
    WORD(table+16)=FIRE;
    BYTE(FIRE)=EX_SPEECH;
    BYTE(0x4a3e58)=1;
    fc_update_mission_schedule(3);
    assert(!WORD(table) && WORD(table+4)==4 && WORD(table+8)==3);
    assert(WORD(table+12)==TEST && WORD(table+16)==FIRE);
    /* A program that aliases its own use counter replaces the count
       before the scheduler consumes one use. */
    BYTE(0x4a3e58)=0;
    WORD(table)=1;
    WORD(PC_SCRIPT_USERS)=table;
    const uint8_t change[]={LIT(9),LIT(0),EX_SET_USER,0};
    memcpy((uint8_t *)ram+FIRE,change,sizeof change);
    fc_update_mission_schedule(4);
    assert(WORD(table)==8 && WORD(table+4)==4 && WORD(table+8)==3);
}
int main(void) {
    for (unsigned i=0;i<sizeof ram/65536;i++)
        fc_record_pages[i]=(FcRecordPage){(uint8_t *)ram+i*65536,sizeof ram-i*65536};
    /* Solo freezes on the map in either mode. In local split play,
       Crime War holds the world while Precinct Assault keeps advancing. */
    for (unsigned mode=0;mode<2;++mode) {
        mission(0,mode,1,1);
        mission(1,mode,0,0);
    }
    for (unsigned maps=1;maps<=3;++maps) {
        mission(1,0,maps,1);
        mission(1,1,maps,0);
    }
    timer_aliases();
    overlapping_rule();
    return 0;
}
