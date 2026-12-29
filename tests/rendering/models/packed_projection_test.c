/* Model geometry, display clipping and glow command publication. */
#include "rendering/view/rewrite_view_layout.h"
#include "rendering/opengl/wide.h"
#include "rendering/rewrite_draw_layout.h"
#include "platform/records.h"
#include <assert.h>

typedef struct { uint8_t clip[256]; uint32_t captured; } FcModelColumns;
_Static_assert(sizeof(FcModelColumns)==260 && _Alignof(FcModelColumns)==4,"clip storage");
enum FcGlowStyle { FC_GLOW_FAN, FC_GLOW_STAR };
void fc_draw_glow(enum FcGlowStyle style,const void *projected,
                  uint32_t primary,uint32_t secondary,uint32_t cap,
                  uint32_t size,uint32_t bias,uint32_t phase);

enum { PACKETS=0x630000 };
static uint8_t world[65536],packets[4*FC_DRAW_PACKET_BYTES];
static uint16_t wave[32768];
FcRecordPage fc_record_pages[FC_RECORD_PAGES]={
    [0x48]={(uint8_t *)wave,sizeof wave},
    [0x51]={world,sizeof world},
    [0x63]={packets,sizeof packets}
};


static int allowed;
static uint8_t masks[3];
void fc_check_columns(void *,uint8_t *,uint32_t,FcModelColumns *,uint32_t);
int fc_wide_running(void) { return 1; }
int fc_wide_fan_room(uint32_t cap) { assert(cap==4);return allowed; }
int fc_wide_margin(void) { return 0; }


void fc_project_points(void *points,uint8_t *masks,uint32_t count);

static void projection(void) {
    int16_t points[][4]={{-1281,5,4096,14},{16159,0,1030,15},{99,98,1029,16}};
    FcModelColumns extra={0};
    fc_check_columns(points,masks,3,&extra,160);
    assert(extra.captured==3);
    assert(points[0][0]==-1 && points[0][1]==955);
    assert(masks[0]==0x80 && extra.clip[0]==0xc0);
    /* 65539 wraps to three, but remains outside both views. */
    assert(points[1][0]==3 && masks[1]==0x80 && extra.clip[1]==0x80);
    assert(points[2][0]==99 && points[2][1]==98 && masks[2]==1 && extra.clip[2]==1);
    fc_set_u8(PC_SPLIT,1);
    points[0][0]=0;
    fc_project_points(points,masks,3);
    assert(points[0][0]==640 && points[0][2]==4096 && points[0][3]==14);
}

static void glow(void) {
    const int16_t point[3]={120,80,4096};
    uint32_t primary=0x11223344,secondary=0x55667788;
    fc_set_u16(0x48b8c8+2*1024,32768);
    memset(packets,0xab,sizeof packets);
    fc_set_u32(FC_DRAW_CURSOR,PACKETS);
    fc_draw_glow(FC_GLOW_FAN,point,primary,secondary,4,64,512,0);
    assert(fc_get_u32(FC_DRAW_CURSOR)==PACKETS && packets[0]==0xab);
    allowed=1;
    fc_draw_glow(FC_GLOW_FAN,point,primary,secondary,4,64,512,0);
    assert(fc_get_u32(FC_DRAW_CURSOR)==PACKETS+sizeof packets);
    assert(fc_get_u32(PACKETS)==3584 && fc_get_u8(PACKETS+FC_DRAW_SLOT)==0xab);
    assert(fc_get_u32(fc_draw_colour(PACKETS,0))==0x11223300);
    assert(fc_get_u32(fc_draw_colour(PACKETS,1))==secondary);
    assert(fc_get_u16(fc_draw_x(PACKETS,0))==120 && fc_get_u16(fc_draw_y(PACKETS,0))==80);
    assert(fc_get_u16(fc_draw_x(PACKETS,1))==184 && fc_get_u16(fc_draw_y(PACKETS,2))==144);
    fc_set_u32(FC_DRAW_CURSOR,PACKETS);
    fc_draw_glow(FC_GLOW_STAR,point,primary,secondary,4,64,512,1);
    assert(fc_get_u32(fc_draw_colour(PACKETS,0))==0x55667700);
    assert(fc_get_u32(fc_draw_colour(PACKETS,2))==primary);
    assert(fc_get_u16(fc_draw_y(PACKETS,0))==144);
    assert(fc_get_u16(fc_draw_x(PACKETS,1))==88 && fc_get_u16(fc_draw_x(PACKETS,2))==152);
}

int main(void) {
    projection();
    glow();
    return 0;
}
