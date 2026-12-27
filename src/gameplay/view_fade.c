#include "mission_view.h"
#include "math/native_geometry.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "native_viewloop.h"
#include "rewrite_session_layout.h"
#include "gameplay/actors/rewrite_teleport_layout.h"
#include "rendering/rewrite_draw_layout.h"
#include "platform/records.h"
#include "audio/game_audio.h"
#ifdef FC_DESKTOP_PLAYER
#include "rendering/opengl/appearance.h"
#endif

void fc_trigger_exit(uint32_t actor) {
    uint32_t player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    uint32_t age=pc_player_exit_age((int8_t)fc_get_u8(player+PC_PLAYER_INDEX));
    if (fc_get_u16(age)) return;
    fc_set_u16(age,1);
    if (!fc_get_u8(player+PC_PLAYER_LOSS_MARKER)) fc_sound_point(24,0,0);
}

void fc_flash_range(const volatile uint32_t point[3]) {
    for (int32_t i=0;i<(int32_t)fc_get_u32(PC_PLAYER_COUNT);i++) {
        uint32_t actor=fc_get_u32(PC_PLAYER_ACTORS+4*i);
        uint32_t distance=fc_separation(point,fc_game_pointer(actor+PC_ACTOR_X));
        fc_set_u16(pc_player_flash(i),vl_flash_power(distance));
    }
}

static void flash_rect(uint32_t shade,int full_width) {
    uint32_t packet=fc_get_u32(FC_DRAW_CURSOR),right=full_width?2560:1280;
    fc_set_u32(FC_DRAW_CURSOR,packet+FC_DRAW_PACKET_BYTES);
    fc_set_u32(packet,0);
    fc_set_u16(packet+40,0);
    fc_set_u16(packet+42,0);
    fc_set_u16(packet+44,right);
    fc_set_u16(packet+46,0);
    fc_set_u16(packet+48,right);
    fc_set_u16(packet+50,1920);
    fc_set_u16(packet+52,0);
    fc_set_u16(packet+54,1920);
    fc_set_u8(packet+4,60);
    fc_set_u8(packet+5,7);
    fc_set_u8(packet+6,2);
    uint32_t tint=vl_packed(shade,shade,shade);
#ifdef FC_DESKTOP_PLAYER
    tint=fc_screen_flash(fc_appearance(),tint);
#endif
    fc_set_u32(packet+24,tint);
}

void fc_view_fade(unsigned slot,int full_width) {
    /* An active exit leaves the shared teleport and range flash untouched. */
    uint32_t age=pc_player_exit_age(slot);
    int16_t elapsed=(int16_t)fc_get_u16(age);
    if (elapsed) {
        if (elapsed>=900) fc_set_u32(PC_PHASE,FC_PHASE_RETRY);
        else fc_set_u16(age,elapsed+fc_get_u32(PC_MISSION_DELTA));
        return;
    }
    uint32_t intensity=pc_player_flash(slot);
    int16_t before=(int16_t)fc_get_u16(intensity);
    if (!before) return;
    uint32_t after=vl_decay(before,fc_get_u32(PC_MISSION_DELTA));
    fc_set_u16(intensity,after);
    if (after) flash_rect(vl_shade(after),full_width);
}
