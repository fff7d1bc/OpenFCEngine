/* Model geometry, display clipping and glow command publication. */
#include "rendering/models/native_packed.h"
#include "rendering/models/glow.h"
#include "rendering/view/project_points.h"
#include "rendering/view/rewrite_view_layout.h"
#include "rendering/opengl/wide.h"
#include "rendering/rewrite_draw_layout.h"
#include "platform/records.h"
#include <assert.h>

enum { PACKETS=0x630000 };
static uint8_t world[65536],packets[4*FC_DRAW_PACKET_BYTES];
static uint16_t wave[32768];
FcRecordPage fc_record_pages[FC_RECORD_PAGES]={
    [0x48]={(uint8_t *)wave,sizeof wave},
    [0x51]={world,sizeof world},
    [0x63]={packets,sizeof packets}
};

uint32_t fc_wide_horizontal(uint32_t side) { return side; }

static int allowed;
static uint8_t masks[3],display[3];
int fc_wide_running(void) { return 1; }
int fc_wide_fan_room(uint32_t cap) { assert(cap==4);return allowed; }
int fc_wide_margin(void) { return 0; }
uint8_t *fc_wide_model_columns(const uint8_t *out,unsigned count,unsigned *margin) {
    assert(out==masks && count==3);
    *margin=160;
    return display;
}

static void transforms(void) {
    const uint32_t identity[12]={4096,0,0,0,4096,0,0,0,4096,11,22,33};
    uint32_t basis[12];
    int16_t point[4]={4096,-2,3,601};
    /* A single point samples each row after the previous store. A batch
       snapshots the complete pose so that writing the same rows differs. */
    memcpy(basis,identity,sizeof basis);
    fc_model_point(basis,point,basis+1);
    assert(basis[1]==4107 && basis[2]==4127 && basis[3]==4163);
    memcpy(basis,identity,sizeof basis);
    fc_model_batch(FC_MODEL_WORLD,basis,point,basis+1,1);
    assert(basis[1]==4107 && basis[2]==20 && basis[3]==36);
    for (unsigned j=0;j<12;j++) basis[j]=16*identity[j];
    fc_model_batch(FC_MODEL_VECTOR,basis,point,point,1);
    assert(point[0]==4096 && point[1]==-2 && point[2]==3 && point[3]==601);
    fc_model_batch(FC_MODEL_LOCAL,basis,point,point,1);
    assert(point[0]==4107 && point[1]==20 && point[2]==36 && point[3]==601);
}

static void projection(void) {
    int16_t points[][4]={{-1281,5,4096,14},{16159,0,1030,15},{99,98,1029,16}};
    fc_project_points(points,masks,3);
    assert(points[0][0]==-1 && points[0][1]==955);
    assert(masks[0]==0x80 && display[0]==0xc0);
    /* 65539 wraps to three, but remains outside both views. */
    assert(points[1][0]==3 && masks[1]==0x80 && display[1]==0x80);
    assert(points[2][0]==99 && points[2][1]==98 && masks[2]==1 && display[2]==1);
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
    transforms();
    projection();
    glow();
    return 0;
}
