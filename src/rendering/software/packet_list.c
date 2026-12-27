/* Depth buckets and draw commands share a linked list. The session sees
   the raw packets before software projection or material conversion. */
#include "platform/rewrite_display_layout.h"
#include "packet_store.h"
#include "rendering/hud/rewrite_radio_layout.h"
#include "resources/game_stream.h"
#include "packet.h"
#include "polygon.h"
#include "core/play_session.h"
#include "platform/player_exit.h"

static void set_clip(const FcDrawPacket *p,unsigned mode) {
    int32_t x=fc_packet_scale(p->xy[0].x,mode),y=fc_packet_scale(p->xy[0].y,mode);
    switch (p->style&31) {
    case 8: dp_viewport((uint32_t)x,(uint32_t)y); break;
    case 16: fc_set_u32(DP_FRAME,fc_get_u32(PC_DISPLAY_BACK_BITS)+(uint32_t)y*fc_get_u32(PC_DISPLAY_BACK_PITCH)+2u*x); break;
    }
}

static void polygon(FcRasterTarget target,const FcDrawPacket *p,const FcPacketBounds *b,
                    unsigned wide,uint32_t image) {
    if (b->top>=target.height) return;
    if (!wide) {
        FcDpRoute r=fc_dp_route(fc_dp_material(p->style,p->format),p->blend);
        if (r.draw==FC_DP_SPAN_NIBBLES || r.draw==FC_DP_SPAN_MODULATE || r.draw==FC_DP_SPAN_BYTE)
            fc_player_fatal("textured software spans require an RGB565 display");
    }
    FcPolygon face={
        .target=target,.width=target.width,.height=target.height,
        .top=b->top,.bottom=b->bottom,.first=b->first,.count=b->count,
        .style=p->style,.format=p->format,.blend=p->blend,.wide=(uint8_t)wide
    };
    face.target.width=(int32_t)fc_get_u32(DP_FACE_WIDTH);
    face.target.height=(int32_t)fc_get_u32(DP_FACE_HEIGHT);
    if (fc_dp_textured(p->style) && (p->format==3 || p->format==7)) {
        if (fc_radio_owns_texture(image,p->palette,p->pixels)) {
            if (!fc_game_readable(image,PC_RADIO_RESOURCE_BYTES+4) ||
                !fc_radio_texture_valid(image,fc_get_u32(image),fc_get_u32(image+PC_RADIO_RESOURCE_BYTES),
                                        p->palette,p->pixels,p->style,p->format,p->slot) ||
                !fc_game_readable(p->pixels,PC_RADIO_FRAME_BYTES)) return;
            face.target.texture_rows=PC_RADIO_ROWS;
        }
        face.target.texture=fc_game_pointer(p->pixels);
        face.target.palette=fc_game_pointer(p->palette);
    }
    face.target.multiply=fc_game_pointer(DP_MULTIPLY);
    memcpy(&face.uv_scale,fc_game_pointer(DP_UV_SCALE),sizeof face.uv_scale);
    for (unsigned i=0;i<b->count;i++) {
        face.vertices[i]=(FcPolygonVertex){
            p->xy[i].x,p->xy[i].y,p->uv[i].u,p->uv[i].v,
            p->color[i].level,p->color[i].red,p->color[i].green,p->color[i].blue
        };
    }
    fc_draw_polygon(&face);
}

static void draw_packet(uint32_t address,uint32_t image) {
    FcPacketBounds bounds;
    FcDrawPacket packet;
    unsigned mode=fc_get_u32(PC_DISPLAY_REQUEST);
    int32_t height=(int32_t)fc_get_u32(DP_HEIGHT);
    memcpy(&packet,fc_game_pointer(address),sizeof packet);
    if (!fc_packet_prepare(&packet,mode,fc_get_u8(PC_DISPLAY_DESATURATE),height,&bounds)) return;
    memcpy(fc_game_pointer(address),&packet,sizeof packet);
    unsigned kind=packet.style&7;
    if (!kind) {
        set_clip(&packet,mode);
        return;
    }
    if (kind==7) return;
    unsigned wide=fc_get_u8(PC_DISPLAY_RGB565);
    FcRasterTarget target={
        .pixels=fc_game_pointer(fc_get_u32(DP_FRAME)),.pitch=fc_get_u32(PC_DISPLAY_BACK_PITCH),
        .width=(int32_t)fc_get_u32(DP_WIDTH),.height=height
    };
    if (bounds.count>=3) polygon(target,&packet,&bounds,wide,image);
    else fc_packet_primitive(&target,&packet,&bounds,mode,wide,
                             fc_game_pointer(fc_get_u32(DP_RECIP)));
}

void fc_draw_packets(uint32_t head) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_draw(head);
#endif
    uint32_t image=fc_stream_image();
    /* Some commands modify the list. Read the next link after drawing. */
    for (uint32_t p=head;p;p=fc_get_u32(p))
        if (fc_get_u8(p+FC_DRAW_COMMAND)) draw_packet(p,image);
}
