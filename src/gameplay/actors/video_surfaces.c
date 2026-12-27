/* A video surface projects a 3 by 5 grid into eight quads. A separate
   marker actor supplies the per-player screen settings. */
#include "platform/rewrite_display_layout.h"
#include "actor_callbacks.h"
#include "interactions.h"
#include "native_world.h"
#include "rewrite_actor_order.h"
#include "core/play_session.h"
#include "gameplay/physics/floor.h"
#include "gameplay/player/player_state.h"
#include "gameplay/scripts/actor_inbox.h"
#include "math/native_math.h"
#include "math/rewrite_angles.h"
#include "platform/records.h"
#include "rendering/hud/rewrite_radio_layout.h"
#include "rendering/models/model_draw.h"
#include "rendering/models/native_packed.h"
#include "rendering/rewrite_draw_layout.h"
#include "rendering/view/project_points.h"
#include "resources/game_stream.h"

enum {
    VIDEO_SIDES=161, VIDEO_RADIUS=162,
    VIDEO_POINTS=168, VIDEO_COLUMNS=3, VIDEO_ROWS=5, VIDEO_VERTICES=VIDEO_COLUMNS*VIDEO_ROWS
};

static void initialize_surface(FcActorMessage message) {
    fc_common_actor_method(message);
    uint32_t actor=message.actor,def=fc_actor_definition(message);
    int16_t roll=fc_get_u16(def+44),pitch=fc_get_u16(def+42),yaw=fc_get_u16(def+40);
    fc_rotate_axes(fc_game_pointer(actor+PC_ACTOR_BASIS),FC_WORLD_ROTATION,yaw,pitch,roll,pc_quarter_wave());
    uint32_t floor=fc_floor_height(fc_game_pointer(actor+PC_ACTOR_X),NULL,NULL,NULL);
    uint32_t y=floor+((uint32_t)(int16_t)fc_get_u16(def+46)<<4);
    fc_set_u8(actor+VIDEO_FLAGS,0);
    fc_set_u32(actor+PC_ACTOR_Y,y);
    fc_set_u16(actor+VIDEO_STREAM,-10);
    for (unsigned i=0;i<3;i++)
        fc_set_u32(actor+PC_ACTOR_BOUND_CENTER+4*i,fc_get_u32(actor+PC_ACTOR_X+4*i));
    uint32_t flags=fc_get_u32(actor+PC_ACTOR_FLAGS);
    fc_set_u32(actor+PC_ACTOR_FLAGS,(flags&0xffffdcf7)|0x320005);
    fc_set_u8(actor+VIDEO_SIDES,fc_get_u8(def+48));

    uint32_t w=fc_grid_half((int16_t)fc_get_u16(def+36));
    uint32_t h=fc_grid_half((int16_t)fc_get_u16(def+38));
    uint32_t half=fc_grid_half(h);
    const uint32_t xs[]={w,0,0u-w},ys[]={h,half,0,0u-half,0u-h};
    for (unsigned i=0;i<VIDEO_VERTICES;i++) {
        uint32_t p=actor+VIDEO_POINTS+8*i;
        fc_set_u16(p,xs[i%VIDEO_COLUMNS]);
        fc_set_u16(p+2,ys[i/VIDEO_COLUMNS]);
        fc_set_u32(p+4,0);
    }
    fc_set_u16(actor+VIDEO_RADIUS,fc_root_q16(fc_shift_signed(w*w+h*h,8))>>4);
}

static void grid_uv(uint32_t packet,unsigned offset) {
    int tiled=(int32_t)fc_get_u32(PC_DISPLAY_RENDERER)>0;
    uint32_t u=tiled?offset&63:offset;
    uint32_t v=tiled?fc_grid_row(offset):0;
    /* In a single row the last right edge stops at 255. */
    uint32_t right=u+(!tiled && offset>=224?31:32);
    fc_set_u8(packet+8,u);
    fc_set_u8(packet+9,v);
    fc_set_u8(packet+10,right);
    fc_set_u8(packet+11,v);
    fc_set_u8(packet+12,right);
    fc_set_u8(packet+13,v+12);
    fc_set_u8(packet+14,u);
    fc_set_u8(packet+15,v+12);
}

typedef struct {
    uint32_t screen;
    int16_t depth,padding;
} VideoPoint;
_Static_assert(sizeof(VideoPoint)==8,"packed video point");

static void submit_tile(uint32_t palette,unsigned offset,const VideoPoint *p,const uint8_t *masks) {
    if ((masks[0]|masks[1]|masks[3]|masks[4])!=192) return;
    uint32_t packet=fc_get_u32(FC_DRAW_CURSOR);
    fc_set_u32(FC_DRAW_CURSOR,packet+FC_DRAW_PACKET_BYTES);
    fc_set_u8(packet+4,0x84);
    fc_set_u8(packet+6,0);
    fc_set_u8(packet+5,7);
    fc_set_u32(packet+16,palette);
    uint32_t frame=fc_get_u32(PC_RADIO_FRAME);
    fc_set_u8(packet+7,13);
    fc_set_u32(packet+20,frame);
    fc_set_u32(packet+40,p[0].screen);
    fc_set_u32(packet+44,p[1].screen);
    fc_set_u32(packet+48,p[4].screen);
    fc_set_u32(packet+52,p[3].screen);
    fc_set_u32(packet,fc_grid_depth(p[0].depth,p[1].depth,p[3].depth,p[4].depth));
    grid_uv(packet,offset);
}

static void draw_surface(uint32_t actor) {
    if (!fc_get_u32(PC_RADIO_FRAME)) return;
    uint32_t pose[12];
    int16_t center[3];
    fc_model_view(actor+PC_ACTOR_BASIS,pose);
    for (unsigned i=0;i<3;i++) center[i]=fc_asr32(pose[9+i],4);
    uint32_t radius=(uint32_t)(int16_t)fc_get_u16(actor+VIDEO_RADIUS)<<4;
    if (fc_clip_point(center,radius,FC_PACKED_VOLUME)!=FC_POINT_INSIDE) return;
    if (!(fc_get_u8(actor+VIDEO_SIDES)&1)) {
        uint32_t dot=center[0]*pose[6]+center[1]*pose[7]+center[2]*pose[8];
        if ((int32_t)dot>0) return;
    }
    VideoPoint points[VIDEO_VERTICES];
    uint8_t masks[VIDEO_VERTICES];
    fc_model_batch(FC_MODEL_LOCAL,pose,fc_game_pointer(actor+VIDEO_POINTS),points,VIDEO_VERTICES);
    fc_project_points(points,masks,VIDEO_VERTICES);
    uint32_t palette=fc_stream_palette();
    for (unsigned row=0;row<VIDEO_ROWS-1;row++) {
        unsigned i=VIDEO_COLUMNS*row;
        submit_tile(palette,row*64,points+i,masks+i);
        submit_tile(palette,row*64+32,points+i+1,masks+i+1);
    }
}

uint32_t fc_video_surface_method(FcActorMessage message) {
    uint32_t actor=message.actor;
    switch (message.method) {
    case FC_ACTOR_SIZE_METHOD: return 288;
    case FC_ACTOR_INIT_METHOD: initialize_surface(message); return 0;
    case FC_ACTOR_DRAW_METHOD:
        if (!(fc_get_u8(actor+VIDEO_FLAGS)&1) || (fc_get_u8(actor+PC_ACTOR_FLAGS)&32)) return 0;
        draw_surface(actor);
        return 1;
    case FC_ACTOR_TICK_METHOD: fc_tick_video_surface(actor); return 0;
    case 12: return fc_common_actor_method(message);
    default: return message.method-1<14?0:fc_common_actor_method(message);
    }
}

static void attach_marker(uint32_t actor,int remove) {
    FcScreenRange views=fc_screen_range(fc_get_u8(actor+PC_MARKER_VIEW));
    for (unsigned i=views.first;i<views.end;i++) {
        uint32_t owner=fc_get_u32(pc_order_player(i));
        if (!owner) continue;
        uint32_t player=fc_get_u32(owner+PC_ACTOR_PLAYER);
        if (player && (!remove || fc_get_u32(player+PC_PLAYER_TRACKING)==actor))
            fc_set_u32(player+PC_PLAYER_TRACKING,remove?0:actor);
    }
}

static void marker_commands(uint32_t actor) {
    for (unsigned i=0;i<FC_INBOX_SIZE;) {
        uint32_t slot=pc_inbox_slot(actor,i);
        uint8_t command=fc_get_u8(slot+PC_MESSAGE_COMMAND);
        if (!command) break;
        uint32_t value=fc_get_u8(slot+PC_MESSAGE_ARGUMENT);
        if (command==75) {
            uint32_t group=value>>3;
            if (group<PC_MARKER_SLOTS) {
                unsigned shift=PC_MARKER_MODE_BITS*group;
                uint32_t flags=fc_get_u32(actor+PC_MARKER_MODES);
                fc_set_u32(actor+PC_MARKER_MODES,(flags&~(7u<<shift))|((value&7)<<shift));
            }
        } else if (command==76) {
            uint32_t address=pc_marker_style(actor,value>>5);
            fc_set_u8(address,(fc_get_u8(address)&0xe0)|(value&31));
        } else {
            ++i;
            continue;
        }
        fc_remove_message(actor,i);
    }
}

uint32_t fc_map_marker_method(FcActorMessage message) {
    uint32_t actor=message.actor;
    switch (message.method) {
    case FC_ACTOR_SIZE_METHOD: return PC_MARKER_BYTES;
    case FC_ACTOR_INIT_METHOD: fc_initialize_marker(message); return 0;
    case FC_ACTOR_TICK_METHOD:
#ifdef FC_DESKTOP_PLAYER
        fc_session_marker_tick(actor);
#endif
        if (fc_get_u8(actor+PC_MARKER_PENDING)) {
            attach_marker(actor,0);
            fc_set_u8(actor+PC_MARKER_PENDING,0);
        }
        if (fc_get_u8(actor+PC_ACTOR_INBOX)) marker_commands(actor);
        return 0;
    case FC_ACTOR_RELEASE_METHOD: attach_marker(actor,1); return 0;
    case 12: return fc_common_actor_method(message);
    default: return message.method-1<14?0:fc_common_actor_method(message);
    }
}
