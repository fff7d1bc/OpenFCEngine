/* Speech publishes one 64 x 48 indexed frame. The software renderer
   reads it in four strips, each with a separate texture origin. */
#include "hud_internal.h"
#include "rewrite_radio_layout.h"
#include "rendering/view/rewrite_view_layout.h"
#include "platform/rewrite_display_layout.h"
#include "resources/game_stream.h"
#include "audio/game_audio.h"
#include "gameplay/missions/native_progression.h"

enum { RADIO_HIDDEN=0x511c10 };

static void radio_image(uint32_t camera) {
    if (!fc_get_u32(PC_RADIO_FRAME) || fc_get_u32(RADIO_HIDDEN)) return;
    int split=fc_get_u8(PC_SPLIT)!=0;
    uint32_t x=split?(camera?0:256):508;
    int hardware=(int32_t)fc_get_u32(PC_DISPLAY_RENDERER)>0;
    uint32_t packet=fc_hud_packet();
    fc_set_u32(packet,0);
    fc_set_u8(packet+FC_DRAW_COMMAND,0x85);
    uint32_t players=fc_get_u32(PC_PLAYER_COUNT);
    int narrow=players==2?split:players!=1;
    fc_set_u8(packet+FC_DRAW_UV,narrow && camera?32:0);
    fc_set_u8(packet+FC_DRAW_UV+1,0);
    fc_set_u8(packet+FC_DRAW_UV+2,narrow?32:64);
    fc_set_u8(packet+FC_DRAW_UV+3,hardware?48:12);
    if (!hardware && (!narrow || camera==1))
        fc_set_u8(packet+FC_DRAW_UV+2,fc_get_u8(packet+FC_DRAW_UV+2)-1);
    fc_set_u16(fc_draw_y(packet,0),380);
    fc_set_u16(fc_draw_x(packet,0),x);
    fc_set_u8(packet+FC_DRAW_BLEND,0);
    if (hardware) {
        fc_set_u8(packet+FC_DRAW_SLOT,13);
        return;
    }
    fc_set_u8(packet+FC_DRAW_FORMAT,7);
    fc_set_u32(packet+FC_DRAW_PALETTE,fc_stream_palette());
    fc_set_u32(packet+FC_DRAW_PIXELS,fc_get_u32(PC_RADIO_FRAME));
    fc_set_u8(packet+FC_DRAW_SLOT,13);
    for (unsigned i=1;i<4;i++) {
        uint32_t next=fc_hud_packet();
        memcpy(fc_game_pointer(next),fc_game_pointer(packet),FC_DRAW_PACKET_BYTES);
        fc_set_u16(fc_draw_y(next,0),fc_get_u16(fc_draw_y(next,0))+24);
        fc_set_u8(next+FC_DRAW_UV,fc_get_u8(next+FC_DRAW_UV)+64);
        packet=next;
    }
}

void fc_draw_radio(uint32_t camera) {
    if (fc_get_u8(PC_SPLIT)) fc_wide_hud_next(camera?-2:2);
    radio_image(camera);
    if (fc_get_u8(PC_SPLIT)) fc_wide_hud_next(0);
}

void fc_update_radio(int draw) {
    if (fc_get_u32(PC_PHASE)==FC_PHASE_PLAY) {
        uint32_t sound=fc_get_u32(PC_PENDING_SOUND);
        if (sound && sound<130) fc_sound_event(sound,0);
        if (sound) fc_set_u32(PC_PENDING_SOUND,0);
    }
    fc_set_u32(PC_RADIO_STREAM,fc_stream_speech_key());
    uint32_t frame=fc_stream_radio_frame();
    fc_set_u32(PC_RADIO_FRAME,frame);
    if (draw && frame && fc_get_u32(PC_PLAYER_COUNT)==1) {
        fc_wide_hud_next(1);
        fc_draw_radio(0);
        fc_wide_hud_next(0);
    }
}
