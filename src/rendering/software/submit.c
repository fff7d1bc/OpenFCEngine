/* Reuse each packet's depth word for its next link. Insert from the
   tail so equal-depth records retain the order chosen by producers. */
#include "ui/local_play.h"
#include "rendering/view/rewrite_view_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "platform/rewrite_display_layout.h"
#include "submit.h"
#include "packet_store.h"
#include "packet.h"
#include "platform/game_memory.h"
#include "platform/rewrite_display.h"
#include "platform/display.h"
#include "math/native_vector.h"
#include "core/play_session.h"
#ifdef FC_DESKTOP_PLAYER
#include "rendering/opengl/wide.h"
#endif

enum { PACKET_CAPACITY=0x13a0, BUCKET_COUNT=0x400, BUCKET_SIZE=8 };

static void reset_buckets(void) {
    uint32_t first=fc_get_u32(DP_BUCKETS);
    for (uint32_t n=fc_get_u32(DP_COUNT);n;n--) {
        uint32_t at=first+BUCKET_SIZE*n;
        fc_set_u32(at,at-BUCKET_SIZE);
    }
    fc_set_u32(first,0);
}

static void setup_colors(void) {
    /* Three adjacent halfword tables hold the shifted channels. The
       byte lookup below uses the opposite index order. */
    enum {
        LEVELS=128, COMPONENTS=32, CHANNEL_BYTES=2*LEVELS*COMPONENTS,
        SHADE_RED=0x499b70, SHADE_GREEN=SHADE_RED+CHANNEL_BYTES,
        SHADE_BLUE=SHADE_GREEN+CHANNEL_BYTES
    };
    _Static_assert(SHADE_BLUE+CHANNEL_BYTES==DP_WIDTH,"channel lookup extent");
    unsigned shift=fc_get_u8(PC_DISPLAY_RGB565)!=0;
    for (unsigned level=0;level<LEVELS;level++)
        for (unsigned component=0;component<COMPONENTS;component++) {
            uint32_t lane=2*(LEVELS*component+level);
            uint32_t shade=fc_dp_intensity(level,component);
            fc_set_u16(SHADE_RED+lane,(uint16_t)(shade<<(10+shift)));
            fc_set_u16(SHADE_GREEN+lane,(uint16_t)(shade<<(5+shift)));
            fc_set_u16(SHADE_BLUE+lane,(uint16_t)shade);
        }
#ifdef FC_DESKTOP_PLAYER
    fc_session_check_pixel_format();
#endif
    for (unsigned level=0;level<LEVELS;level++)
        for (unsigned component=0;component<COMPONENTS;component++)
            fc_set_u8(DP_MULTIPLY+COMPONENTS*level+component,(uint8_t)fc_dp_intensity(level,component));
}

void fc_packet_setup(void) {
    uint32_t table=fc_game_allocate(FC_LINE_RECIPROCALS*4);
    fc_set_u32(DP_RECIP,table);
    fc_set_u32(table,0);
    for (unsigned i=1;i<FC_LINE_RECIPROCALS;i++) fc_set_u32(table+4*i,0x40000000u/i);
    uint32_t records=fc_game_allocate(FC_DRAW_PACKET_BYTES*PACKET_CAPACITY);
    fc_set_u32(FC_DRAW_RECORDS,records);
    fc_set_u32(FC_DRAW_CURSOR,records);
    fc_set_u32(FC_DRAW_VIEW_INDEX,0);
    uint32_t buckets=fc_game_allocate(BUCKET_SIZE*(BUCKET_COUNT+1));
    fc_set_u32(DP_BUCKETS,buckets);
    fc_set_u32(DP_COUNT,BUCKET_COUNT);
    for (unsigned i=0;i<=BUCKET_COUNT;i++)
        fc_set_u8(buckets+BUCKET_SIZE*i+FC_DRAW_COMMAND,0);
    reset_buckets();
    setup_colors();
}

static uint32_t order_packets(uint32_t start,uint32_t end) {
    int32_t high=-0x40000000,low=0x40000000;
    for (uint32_t p=start;p<end;p+=FC_DRAW_PACKET_BYTES) {
        int32_t key=(int32_t)fc_get_u32(p);
        if (!key) continue;
        if (key>high) high=key;
        if (key<low) low=key;
    }
    uint32_t count=fc_get_u32(DP_COUNT),range=(uint32_t)high-(uint32_t)low;
    int32_t numerator=(int32_t)(count+range-1);
    uint32_t width=(uint32_t)(numerator/(int32_t)count);
    unsigned shift=fc_bit_index(width)+1;
    uint32_t buckets=fc_get_u32(DP_BUCKETS);
    for (uint32_t p=end;p>start;) {
        p-=FC_DRAW_PACKET_BYTES;
        unsigned index=fc_dp_bucket(fc_get_u32(p),(uint32_t)low,shift);
        uint32_t bucket=buckets+BUCKET_SIZE*index;
        fc_set_u32(p,fc_get_u32(bucket));
        fc_set_u32(bucket,p);
    }
    /* A zero key always goes in bucket zero. An exact -0x400000
       maximum selects the first nonzero bucket. */
    unsigned first=high==-0x400000?0:fc_dp_asr(range,shift);
    return buckets+BUCKET_SIZE*(first+1);
}

static void prefix_command(uint32_t head,uint8_t style,uint16_t x,uint16_t y) {
    uint32_t p=fc_get_u32(FC_DRAW_CURSOR);
    fc_set_u32(FC_DRAW_CURSOR,p+FC_DRAW_PACKET_BYTES);
    fc_set_u8(p+FC_DRAW_COMMAND,style);
    fc_set_u16(fc_draw_x(p,0),x);
    fc_set_u16(fc_draw_y(p,0),y);
    fc_set_u32(p,fc_get_u32(head));
    fc_set_u32(head,p);
}

static int viewport_visible(void) {
    uint32_t slot=pc_display_mode(fc_get_u32(PC_DISPLAY_REQUEST));
    fc_set_u32(DP_FRAME,fc_get_u32(PC_DISPLAY_BACK_BITS));
    dp_viewport(fc_get_u32(slot+PC_MODE_WIDTH),fc_get_u32(slot+PC_MODE_HEIGHT));
    uint32_t role=fc_get_u32(FC_LOCAL_ROLE);
    return (int32_t)role<0 || fc_get_u8(PC_SPLIT) || fc_get_u32(PC_CAMERA_INDEX)==(role&15);
}

void fc_submit_packets(int full_width) {
#ifdef FC_DESKTOP_PLAYER
    fc_wide_capture(full_width);
#endif
    uint32_t start=fc_get_u32(FC_DRAW_RECORDS),end=fc_get_u32(FC_DRAW_CURSOR);
    if (start==end) return;
    uint32_t head=order_packets(start,end);
    if (fc_get_u8(PC_SPLIT) || full_width) {
        prefix_command(head,16,!full_width && fc_get_u32(FC_DRAW_VIEW_INDEX)?320:0,0);
        prefix_command(head,8,full_width?640:320,480);
    }
    fc_set_u32(FC_DRAW_CURSOR,start);
    fc_display_lock_back();
    if (viewport_visible()) {
        fc_select_software_display();
        fc_draw_packets(head);
    }
    fc_display_unlock_back();
    reset_buckets();
}

void fc_submit_view(uint32_t view) {
    fc_set_u32(PC_CAMERA_INDEX,view);
    fc_submit_packets(0);
    uint32_t next=fc_get_u32(FC_DRAW_VIEW_INDEX)+1;
    fc_set_u32(FC_DRAW_VIEW_INDEX,(int32_t)next>=(int32_t)fc_get_u32(PC_PLAYER_COUNT)?0:next);
}
