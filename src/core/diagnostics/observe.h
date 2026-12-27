/* Observations only. The diagnostic probes never decide a mission result. */
#include "platform/records.h"
#include "gameplay/actors/actor_class.h"
#include "gameplay/actors/rewrite_actor_layout.h"

static unsigned origin, last_marker, marker_valid;
static uint32_t candidate, region, contact_actor;
static int32_t coord(uint32_t p, int ofs) { return (int32_t)fc_get_u32(p+ofs); }
static void actor(const char *role, uint32_t p) {
    if (!p) return;
    fprintf(stderr,"actor %u %u %s %x %u %u %u %u %d %d %d %d %d\n",
            updates,(Uint32)SDL_GetTicks()-origin,role,p,fc_get_u32(p+8),fc_get_u16(p+0x14)&32767,
            fc_get_u8(p+0x16),fc_get_u8(p+0x18),(int16_t)fc_get_u16(p+0x1c),coord(p,0x50),
            coord(p,0x58),coord(p,0xa0),coord(p,0xa8));
}
static void observe_update(int loaded) {
    uint32_t g=fc_get_u32(0x511f80), u=fc_get_u32(0x511e48);
    if (loaded || updates==1) {
        candidate=0; marker_valid=0;
        origin=SDL_GetTicks();
        fprintf(stderr,"level mode=%u pa=%u cw=%u difficulty=%u\n",fc_get_u8(0x511e03),
                fc_get_u8(0x511e00),fc_get_u8(0x511e01),fc_get_u32(g+0x4c));
    }
    if (loaded || updates%4==1) {
        actor("player",fc_get_u32(0x511fd0));
        /* Historical log labels "win" and "loss" expose script words
           16 and 25. Hollywood Keys uses 25 for speech. For a result
           use inspect_pa_result and visit-result at board dismissal. */
        fprintf(stderr,"session %u phase=%d mode=%d funds=%d ground=%d air=%d request=%d win=%d loss=%d countdown=%d\n",
               updates,coord(0x511fb8,0),coord(g,0x5c),coord(g,0x64),coord(g,0x6c),coord(g,0x70),
               coord(u,44),coord(u,64),coord(u,100),(int32_t)fc_get_u32(0x511fc0));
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
    unsigned flags=fc_get_u32(p+0xa4);
    if (!marker_valid || last_marker!=flags || fc_get_u8(p+0xc)) {
        fprintf(stderr,"marker %u id=%u flags=%u queue=%02x,%02x,%02x,%02x\n",
                updates,fc_get_u16(p+0x14)&32767,flags,fc_get_u8(p+12),fc_get_u8(p+13),fc_get_u8(p+14),fc_get_u8(p+15));
        marker_valid=1; last_marker=flags;
    }
}
#ifdef ASSIST_TEST
int assist_filter(unsigned p, unsigned damage) {
    if (run && !fc_get_u8(0x511e03) && fc_get_u8(0x511e00)==4 && fc_get_u8(p+0x16)==5 &&
        fc_get_u8(p+0x18)==1 && (fc_get_u16(p+0x14)&32767)==75) {
        fprintf(stderr,"ASSIST update=%u tank=%u damage=%u hp=%d\n",updates,fc_get_u32(p+8),damage,(int16_t)fc_get_u16(p+0x1c));
        return 1;
    }
    return 0;
}
#endif
