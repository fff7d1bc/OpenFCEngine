/* Observations only. The diagnostic probes never decide a mission result. */
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/physics/rewrite_motion_layout.h"
#include "platform/records.h"
#include "gameplay/actors/actor_class.h"
#include "gameplay/actors/rewrite_actor_layout.h"

static unsigned origin, last_marker, marker_valid;
static uint32_t candidate, region, contact_actor;
static int32_t coord(uint32_t p, int ofs) { return (int32_t)fc_get_u32(p+ofs); }
static void actor(const char *role, uint32_t p) {
    if (!p) return;
    fprintf(stderr,"actor %u %u %s %x %u %u %u %u %d %d %d %d %d\n",
            updates,(Uint32)SDL_GetTicks()-origin,role,p,fc_get_u32(p+PC_ACTOR_ID),fc_get_u16(p+PC_ACTOR_NUMBER)&32767,
            fc_get_u8(p+PC_ACTOR_CLASS),fc_get_u8(p+PC_ACTOR_TEAM),(int16_t)fc_get_u16(p+PC_ACTOR_HEALTH),coord(p,PC_ACTOR_X),
            coord(p,PC_ACTOR_Z),coord(p,PC_MOTION_FACING_X),coord(p,PC_MOTION_FACING_Z));
}
static void observe_update(int loaded) {
    uint32_t g=fc_get_u32(PC_SESSION), u=fc_get_u32(PC_SCRIPT_USERS);
    if (loaded || updates==1) {
        candidate=0; marker_valid=0;
        origin=SDL_GetTicks();
        fprintf(stderr,"level mode=%u pa=%u cw=%u difficulty=%u\n",fc_get_u8(PC_SAVE_MODE),
                fc_get_u8(PC_SAVE_PA),fc_get_u8(PC_SAVE_CW),fc_get_u32(g+PC_SESSION_LEVEL));
    }
    if (loaded || updates%4==1) {
        actor("player",fc_get_u32(PC_PLAYER_ACTORS));
        /* Historical log labels "win" and "loss" expose script words
           16 and 25. Hollywood Keys uses 25 for speech. For a result
           use inspect_pa_result and visit-result at board dismissal. */
        fprintf(stderr,"session %u phase=%d mode=%d funds=%d ground=%d air=%d request=%d win=%d loss=%d countdown=%d\n",
               updates,coord(PC_PHASE,0),coord(g,PC_SESSION_MODE),coord(g,PC_SESSION_POINTS),coord(g,PC_SESSION_GROUND),coord(g,PC_SESSION_AIR),
               coord(u,44),coord(u,64),coord(u,100),(int32_t)fc_get_u32(PC_MISSION_COUNTDOWN));
    }
}
/* Sample before the tick consumes its commands, even when full entry
   tracing is disabled. Skip the auxiliary widescreen pass. */
static int observing_actor_ticks(void) {
#ifdef FC_DESKTOP_PLAYER
    return run && !fc_wide_running();
#else
    return run!=NULL;
#endif
}
void fc_session_animated_tick(uint32_t p) {
    if (observing_actor_ticks() && updates%4==1 && p && fc_get_u8(p+PC_ACTOR_CLASS)==FC_CLASS_ANIMATED)
        actor("unit",p);
}
void fc_session_marker_tick(uint32_t p) {
    if (!observing_actor_ticks() || !p) return;
    unsigned flags=fc_get_u32(p+PC_MARKER_MODES);
    if (!marker_valid || last_marker!=flags || fc_get_u8(p+PC_ACTOR_INBOX)) {
        fprintf(stderr,"marker %u id=%u flags=%u queue=%02x,%02x,%02x,%02x\n",
                updates,fc_get_u16(p+PC_ACTOR_NUMBER)&32767,flags,fc_get_u8(p+PC_ACTOR_INBOX),fc_get_u8(p+PC_ACTOR_INBOX+1),fc_get_u8(p+PC_ACTOR_INBOX+2),fc_get_u8(p+PC_ACTOR_INBOX+3));
        marker_valid=1; last_marker=flags;
    }
}
#ifdef ASSIST_TEST
int assist_filter(unsigned p, unsigned damage) {
    if (run && !fc_get_u8(PC_SAVE_MODE) && fc_get_u8(PC_SAVE_PA)==4 && fc_get_u8(p+PC_ACTOR_CLASS)==FC_CLASS_ANIMATED &&
        fc_get_u8(p+PC_ACTOR_TEAM)==1 && (fc_get_u16(p+PC_ACTOR_NUMBER)&32767)==75) {
        fprintf(stderr,"ASSIST update=%u tank=%u damage=%u hp=%d\n",updates,fc_get_u32(p+PC_ACTOR_ID),damage,(int16_t)fc_get_u16(p+PC_ACTOR_HEALTH));
        return 1;
    }
    return 0;
}
#endif
