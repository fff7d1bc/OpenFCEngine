/* An expanding ring is both a visible effect and a possible source of
   damage. The update stores the radius of the last hit, so targets in
   the wake of a wave are not struck again by the next expansion. */
#include "ring.h"
#include "ring_internal.h"
#include "dome.h"
#include "effect_callbacks.h"
#include "effect_pose.h"
#include "native_shape.h"
#include "rewrite_effect_layout.h"
#include "gameplay/combat/damage.h"
#include "gameplay/rewrite_session_layout.h"
#include "math/rewrite_angles.h"
#include "math/native_vector.h"
#include "platform/records.h"
#include "resources/game_pool.h"

static uint32_t channel(uint32_t ring,unsigned i) {
    return ring+COLOR+i+(i>=3);
}

uint32_t fc_create_ring(uint32_t def) {
    uint32_t ring=fc_pool_alloc(RING_BYTES,1);
    if (!ring) return 0;
    /* All later instances see the rounded segment count in the definition. */
    int count=fc_ring_divisions((int16_t)fc_get_u16(def+64));
    if (count<8) count=8;
    fc_set_u16(def+64,count);
    fc_set_u16(ring+DECELERATION,fc_get_u16(def+54));
    fc_set_u16(ring+SPEED,fc_get_u16(def+52));
    fc_set_u16(ring+DIVISIONS,count);
    fc_set_u16(ring+PC_FX_AUXILIARY,0);
    fc_set_u16(ring+BAND_WIDTH,fc_get_u16(def+58));
    fc_set_u16(ring+LIMIT,fc_get_u16(def+56));
    fc_set_u16(ring+OPTIONS,fc_get_u16(def+82));
    for (unsigned i=0;i<6;i++) fc_set_u8(channel(ring,i),fc_get_u8(def+66+i));
    fc_set_u16(ring+FADE,fc_get_u16(def+72));
    fc_set_u8(ring+140,fc_get_u8(def+74));
    fc_set_u16(ring+TILE,0);
    fc_set_u16(ring+TILE_TIME,20);
    fc_set_u16(ring+TILE_COUNT,5);
    static const uint16_t profile[]={0,226,0,226,32,25,5};
    for (unsigned i=0;i<7;i++) fc_set_u16(ring+START_U+2*i,profile[i]);
    fc_init_effect(ring,def);
    fc_set_u32(ring+PC_FX_METHOD,FC_FX_RING);
    fc_set_u16(ring+YAW,fc_get_u16(def+60));
    fc_set_u16(ring+PITCH,fc_get_u16(def+62));
    fc_set_u16(ring+SPIN,fc_get_u16(def+78));
    fc_set_u16(ring+TILT,fc_get_u16(def+80));
    fc_set_u16(ring+PC_FX_WIDTH,fc_get_u16(def+76));
    unsigned flags=fc_get_u16(ring+OPTIONS);
    unsigned segments=fc_get_u16(ring+DIVISIONS);
    if (flags&DOUBLE_SEGMENTS) segments*=2;
    fc_set_u16(ring+8,flags&TEXTURED?0:segments);
    fc_set_u16(ring+10,flags&TEXTURED?segments:0);
    return ring;
}

static uint16_t fade_rate(uint32_t ring) {
    if ((int16_t)fc_get_u16(ring+FADE)<16) return 0;
    unsigned peak=0;
    for (unsigned i=0;i<6;i++) {
        unsigned value=fc_get_u8(channel(ring,i));
        if (value>peak) peak=value;
    }
    uint32_t duration=(int16_t)fc_get_u16(fc_get_u32(ring+PC_FX_DEFINITION)+72);
    return (uint16_t)fc_ring_fade(duration,peak).attenuation;
}

static int start_ring(uint32_t ring) {
    fc_set_u16(ring+FADE,fade_rate(ring));
    fc_set_u16(ring+LAST_RADIUS,fc_get_u16(ring+PC_FX_WIDTH));
    unsigned options=fc_get_u16(ring+OPTIONS);
    fc_set_u16(ring+TILE,0);
    fc_set_u16(ring+TILE_TIME,20);
    fc_set_u16(ring+U,fc_get_u16(ring+START_U));
    fc_set_u16(ring+V,fc_get_u16(ring+START_V));
    if (options&SPHERICAL) {
        uint8_t flags=2;
        if (options&256) flags|=16;
        if (options&128) flags|=1;
        if (fc_get_u16(ring+PC_FX_POLICY)&0x104) flags|=8;
        uint32_t dome=fc_create_dome(256,flags);
        fc_set_u32(ring+DOME,dome);
        if (!dome) return 0;
    }
    return 1;
}

uint32_t fc_ring_effect(FcEffectMessage message) {
    uint32_t ring=message.owner;
    fc_prepare_effect(message);
    switch (message.method) {
    case FC_FX_METHOD_START: return start_ring(ring);
    case 1:
    case 9: return 0;
    case 6: return fc_get_u16(ring+FADE)==0;
    case FC_FX_METHOD_RELEASE:
        if (fc_get_u8(ring+OPTIONS)&SPHERICAL) fc_release_dome(fc_get_u32(ring+DOME));
        fc_pool_free(ring);
        return 0;
    default: return fc_common_effect_method(message);
    }
}

static uint32_t owner_of(uint32_t link) {
    return link && !fc_get_u8(link+PC_FX_LINK_KIND)?fc_get_u32(link+PC_FX_LINK_OWNER):0;
}

static uint16_t power_of(uint32_t ring) {
    return fc_get_u16(fc_get_u32(ring+PC_FX_DEFINITION)+PC_FX_DEF_RELAY);
}

static void strike(uint32_t ring) {
    uint32_t link=fc_get_u32(ring+PC_FX_ATTACHMENT);
    uint32_t source=link?fc_get_u32(link+PC_FX_LINK_SOURCE):0;
    unsigned flags=fc_get_u16(ring+OPTIONS);
    uint32_t basis=fc_effect_anchor(source,fc_get_u16(ring+PC_FX_POLICY),
                                    !!(flags&CONE),link,ring+PC_FX_POSE);
    uint32_t radius=(int16_t)fc_get_u16(ring+PC_FX_WIDTH);
    uint32_t band=(int16_t)fc_get_u16(ring+BAND_WIDTH);
    uint32_t outer=fc_ring_outer(radius,band,flags);
    const uint32_t *center=fc_game_pointer(basis+36);
    if (flags&CONE) {
        uint32_t sine,cosine;
        fc_sincos(flags&HALF_ARC?256:512,pc_quarter_wave(),&sine,&cosine);
        fc_cone_damage(center,power_of(ring),outer,radius<<4,
                       fc_game_pointer(basis+24),cosine,owner_of(link));
    } else {
        unsigned mode=fc_get_u8(ring+PC_FX_MODE);
        uint32_t owner=mode&8?fc_get_u32(PC_PLAYER_ACTORS):
                       mode&16?fc_get_u32(PC_PLAYER_ACTORS+4):owner_of(link);
        uint32_t inner=(uint32_t)(int16_t)fc_get_u16(ring+LAST_RADIUS)<<4;
        fc_ring_damage(center,power_of(ring),outer,inner,owner,(flags>>5)&2);
    }
    /* A hit can run actor code and change the effect before returning. */
    fc_set_u16(ring+LAST_RADIUS,fc_get_u16(ring+PC_FX_WIDTH));
}

static void finish(uint32_t ring) {
    fc_set_u8(ring+PC_FX_FLAGS,fc_get_u8(ring+PC_FX_FLAGS)|1);
}

static void darken(uint32_t ring,uint32_t elapsed) {
    if (fc_get_u8(ring+OPTIONS)&TEXTURED) return;
    int16_t rate=(int16_t)fc_get_u16(ring+FADE);
    if (!rate) return;
    int32_t loss=(int32_t)fc_ring_delta((uint32_t)rate,elapsed);
    unsigned exhausted=0;
    for (unsigned i=0;i<6;i++) {
        uint32_t key=channel(ring,i);
        int color=fc_get_u8(key);
        /* Reaching zero exactly leaves the channel alive this tick. */
        if (loss>color) {
            ++exhausted;
            fc_set_u8(key,0);
        } else fc_set_u8(key,(uint32_t)color-(uint32_t)loss);
    }
    if (exhausted==6) {
        if (power_of(ring)) strike(ring);
        finish(ring);
    }
}

static void animate(uint32_t ring,uint32_t elapsed) {
    int16_t remaining=(int16_t)(fc_get_u16(ring+TILE_TIME)-elapsed);
    fc_set_u16(ring+TILE_TIME,remaining);
    if (remaining>0) return;
    FcRingClock clock=fc_ring_clock(remaining);
    int16_t frame=(int16_t)(fc_get_u16(ring+TILE)+clock.advance);
    int16_t count=(int16_t)fc_get_u16(ring+TILE_COUNT);
    int16_t columns=(int16_t)fc_get_u16(ring+COLUMNS);
    FcRingTile tile=fc_ring_tile(frame,count,columns);
    fc_set_u16(ring+TILE_TIME,clock.countdown);
    fc_set_u16(ring+TILE,tile.tile);
    fc_set_u16(ring+U,fc_get_u16(ring+START_U)+tile.column*fc_get_u16(ring+TILE_WIDTH));
    fc_set_u16(ring+V,fc_get_u16(ring+START_V)+tile.row*fc_get_u16(ring+TILE_HEIGHT));
}

static void expand(uint32_t ring,uint32_t elapsed) {
    uint32_t speed=(int16_t)fc_get_u16(ring+SPEED);
    uint32_t delta=fc_ring_delta(speed,elapsed);
    fc_set_u16(ring+PC_FX_WIDTH,fc_get_u16(ring+PC_FX_WIDTH)+delta);
    uint32_t spin=(int16_t)fc_get_u16(ring+SPIN),tilt=(int16_t)fc_get_u16(ring+TILT);
    if (spin || tilt) {
        uint32_t yaw=fc_ring_rotate(fc_get_u16(ring+YAW),spin,elapsed);
        uint32_t pitch=fc_ring_rotate(fc_get_u16(ring+PITCH),tilt,elapsed);
        fc_set_u16(ring+YAW,yaw);
        fc_set_u16(ring+PITCH,pitch);
        fc_rotate_axes(fc_game_pointer(ring+PC_FX_POSE),FC_WORLD_ROTATION,
                       yaw,1024-pitch,0,pc_quarter_wave());
    }
    int16_t drag=(int16_t)fc_get_u16(ring+DECELERATION);
    if (drag>0) {
        speed-=fc_shift_signed((uint32_t)drag*elapsed,7);
        if ((int16_t)speed<4096) {
            speed=4096;
            fc_set_u16(ring+DECELERATION,0);
        }
        fc_set_u16(ring+SPEED,speed);
    }
}

void fc_update_rings(uint32_t first,uint32_t elapsed) {
    for (uint32_t ring=first;ring;ring=fc_get_u32(ring+PC_FX_NEXT)) {
        if (fc_get_u8(ring+PC_FX_FLAGS)&8) continue;
        darken(ring,elapsed);
        animate(ring,elapsed);
        expand(ring,elapsed);
        /* Check every fourth frame and once more at the outer edge if
           the periodic pass has not already covered this radius. */
        if (power_of(ring) && (fc_get_u32(PC_FRAME_SERIAL)&3)==3) strike(ring);
        int16_t radius=(int16_t)fc_get_u16(ring+PC_FX_WIDTH);
        if (radius<(int16_t)fc_get_u16(ring+LIMIT)) continue;
        if (power_of(ring) && fc_get_u16(ring+LAST_RADIUS)!=(uint16_t)radius) strike(ring);
        finish(ring);
    }
}
