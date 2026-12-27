/* Solo and split screen share an ordered roster. A second player extends
   the selection area but doesn't get a second update of the same actor. */
#include "active_roster.h"
#include "rewrite_actor_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/scripts/native_commands.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "rendering/effects/native_generation.h"
#include "audio/game_audio.h"
#include "platform/records.h"

typedef struct { uint32_t x,z; } Center;

static Center center(uint32_t actor) {
    return (Center){fc_get_u32(actor+PC_ACTOR_X),fc_get_u32(actor+PC_ACTOR_Z)};
}

static uint32_t distance_to(Center actor,Center first,Center second,enum FcSelectionView view) {
    uint32_t range=fc_selection_distance(actor.x-first.x,actor.z-first.z).distance;
    /* Within the small radius the first player has priority, even for
       a closer second player. This also decides which script runs. */
    if (view==FC_ONE_CENTER || fc_selection_near(range)) return range;
    return fc_selection_closer(range,fc_selection_distance(actor.x-second.x,actor.z-second.z).distance);
}

static void update_sound(uint32_t actor,unsigned flags,int nearby) {
    int active=(flags&FC_ACTOR_CHANNEL_ACTIVE)!=0;
    int index=(int8_t)fc_get_u8(actor+PC_ACTOR_CHANNEL_HANDLE);
    if (!nearby) {
        if (active) {
            fc_stop_actor_sound(index);
            fc_set_u32(actor+PC_ACTOR_FLAGS,fc_get_u32(actor+PC_ACTOR_FLAGS)&~FC_ACTOR_CHANNEL_ACTIVE);
        }
        return;
    }
    unsigned sound=fc_get_u8(actor+PC_ACTOR_CHANNEL);
    if (!sound) return;
    Center pos=center(actor);
    if (active) {
        fc_move_actor_sound(index,pos.x,pos.z);
    } else {
        index=fc_add_actor_sound(sound,fc_get_u32(actor+PC_ACTOR_ID),pos.x,pos.z);
        fc_set_u8(actor+PC_ACTOR_CHANNEL_HANDLE,index);
        if ((int8_t)index>=0)
            fc_set_u32(actor+PC_ACTOR_FLAGS,fc_get_u32(actor+PC_ACTOR_FLAGS)|FC_ACTOR_CHANNEL_ACTIVE);
    }
}

/* The sign of the health word selects the event in a nonempty script.
   Recheck it after selection and the last sound callback. */
static void run_selected_event(uint32_t actor) {
    uint32_t program=fc_get_u32(actor+PC_ACTOR_EVENT_SCRIPT);
    if (!program || !fc_get_u8(program)) return;
    uint16_t health=fc_get_u16(actor+PC_ACTOR_HEALTH);
    fc_run_expression(program,(int16_t)health<0,UINT32_MAX,actor);
}

void fc_select_roster(enum FcSelectionView view) {
    uint32_t session=fc_get_u32(PC_SESSION);
    uint32_t mode=fc_get_u32(session+PC_SESSION_MODE);
    uint32_t configured=mode==FC_SESSION_ASSAULT?0:fc_get_u32(session+PC_SESSION_PLAYERS);
    fc_set_u32(PC_ACTIVE_LIMIT,fc_selection_capacity(view,mode,configured));
    uint32_t guide=fc_get_u32(PC_ACTIVATION_CENTER);
    Center first=center(guide?guide:fc_get_u32(PC_PLAYER_ACTORS));
    Center second=view==FC_TWO_CENTERS && !guide?center(fc_get_u32(PC_PLAYER_ACTORS+4)):first;

    /* Only the slot count restarts on overflow. A tied event stays with
       the first actor, including an actor seen on an earlier pass. */
    uint32_t best=0,best_distance=0x40000000,radius=FC_SELECTION_RADIUS;
    int due=0;
    for (;;) {
        FcSelectionTick tick=fc_selection_tick(fc_get_u32(PC_MISSION_CLOCK),
                                                fc_get_u32(PC_SELECTION_DEADLINE));
        if (tick.due) {
            due=1;
            fc_set_u32(PC_SELECTION_DEADLINE,tick.deadline);
        }
        unsigned count=0;
        uint32_t actor=fc_get_u32(PC_ACTOR_HEAD);
        for (;actor;actor=fc_get_u32(actor+PC_ACTOR_NEXT)) {
            if (!fc_roster_member(fc_get_u32(actor+PC_ACTOR_ID))) continue;
            uint32_t distance=distance_to(center(actor),first,second,view);
            FcActorAdmission admission=fc_select_actor(fc_get_u32(actor+PC_ACTOR_FLAGS),distance,radius);
            fc_set_u32(actor+PC_ACTOR_FLAGS,admission.flags);
            int nearby=admission.selected && fc_selection_near(distance);
            if (nearby && fc_selection_script(due,admission.flags) &&
                fc_selection_candidate(fc_get_u8(actor+PC_ACTOR_CLASS)) &&
                (int32_t)distance<(int32_t)best_distance) {
                best=actor;
                best_distance=distance;
            }
            update_sound(actor,admission.flags,nearby);
            if (!admission.selected) continue;
            /* Sound callbacks can replace the next link or the limit.
               Finish this actor's flags and sound before checking space. */
            if ((int32_t)count>=(int32_t)fc_get_u32(PC_ACTIVE_LIMIT)) break;
            fc_set_u32(PC_ACTIVE_SLOTS+4*count++,actor);
        }
        if (actor) {
            FcSelectionRetry retry=fc_tighten_selection(radius);
            if (retry.restart) {
                radius=retry.radius;
                continue;
            }
        }
        fc_set_u32(PC_ACTIVE_COUNT,count);
        break;
    }
    if (best) run_selected_event(best);
}
