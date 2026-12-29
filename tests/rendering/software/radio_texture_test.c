/* A sloping world video tile can sample just before the first row or
   just past the last one. Use the same packets in software and HD. */
#include "rendering/hud/rewrite_radio_layout.h"
#include "rendering/scene_data.h"
#include "rendering/rewrite_draw_layout.h"
#include "platform/records.h"
#include <stddef.h>
#include "platform/rewrite_display_layout.h"
#include "platform/player_exit.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>

uint32_t fc_game_allocate_buffer(uint32_t bytes);
void fc_test_draw_packets(uint32_t head,uint32_t owner,uint32_t width,uint32_t height);
enum { DP_FRAME=0x511dc4, DP_UV_SCALE=0x4845f0 };

/* Both consumers start with these identical 56 packet bytes. */
typedef struct {
    uint32_t link;
    uint8_t style,format,blend,slot;
    struct { uint8_t u,v; } uv[4];
    uint32_t palette,pixels;
    struct { uint8_t level,red,green,blue; } color[4];
    struct { int16_t x,y; } xy[4];
} FcDrawPacket;

_Static_assert(sizeof(FcDrawPacket)==FC_DRAW_PACKET_BYTES &&
               offsetof(FcDrawPacket,style)==FC_DRAW_COMMAND &&
               offsetof(FcDrawPacket,uv)==FC_DRAW_UV &&
               offsetof(FcDrawPacket,palette)==FC_DRAW_PALETTE &&
               offsetof(FcDrawPacket,pixels)==FC_DRAW_PIXELS &&
               offsetof(FcDrawPacket,color)==FC_DRAW_COLOUR &&
               offsetof(FcDrawPacket,xy)==FC_DRAW_XY,"packet layout");

enum { WIDTH=640, HEIGHT=480, PITCH=2*WIDTH, PAGE=65536 };
static uint32_t image,screen,packet,first,sheet;
static unsigned reads;
static hd_scene *scene;

_Noreturn void fc_player_fatal(const char *format,...) { (void)format; abort(); }

static const uint8_t *read_span(void *context,uint32_t key,size_t bytes) {
    (void)context;
    if (key>=first && key<first+PC_RADIO_CAPACITY*PC_RADIO_FRAME_BYTES) {
        assert((key-first)%PC_RADIO_FRAME_BYTES==0);
        assert(bytes==PC_RADIO_FRAME_BYTES);
        ++reads;
    }
    return fc_game_readable(key,bytes)?fc_game_pointer(key):NULL;
}

static const hd_texture *capture(FcDrawPacket p,int valid) {
    memcpy(fc_game_pointer(packet),&p,sizeof p);
    hd_stats stats;
    hd_frame f={.read=read_span,.head=packet,.source_width=WIDTH,.source_height=HEIGHT,
                .width=WIDTH,.height=HEIGHT,.radio_image=image};
    assert(hd_scene_decode(scene,&f,&stats)==valid);
    const hd_camera *camera=hd_scene_camera(scene,HD_VIEW_SINGLE);
    if (!valid) {
        assert(!camera && stats.refused_address==p.pixels);
        return NULL;
    }
    assert(camera && camera->texture_count==1);
    return camera->textures;
}

static uint16_t at(unsigned x,unsigned y) {
    return fc_get_u16(screen+y*PITCH+2*x);
}

static void draw(FcDrawPacket p) {
    memset(fc_game_pointer(screen),0,PITCH*HEIGHT);
    memcpy(fc_game_pointer(packet),&p,sizeof p);
    fc_test_draw_packets(packet,image,WIDTH,HEIGHT);
}

static FcDrawPacket panel(uint32_t pixels,int tilt) {
    return (FcDrawPacket){.style=0x84,.format=7,.slot=13,.pixels=pixels,.palette=first-512,
        .uv={{0,0},{32,0},{32,12},{0,12}},
        .xy={{960,288},{1144,288+4*tilt},{1144,360+4*tilt},{960,360}}};
}

static void fill(uint32_t pixels,uint8_t top,uint8_t bottom) {
    memset(fc_game_pointer(pixels),1,PC_RADIO_FRAME_BYTES);
    memset(fc_game_pointer(pixels),top,256);
    memset(fc_game_pointer(pixels+11*256),bottom,256);
}

static void palette(uint32_t address) {
    for (unsigned i=1;i<=5;i++) fc_set_u16(address+2*i,(uint16_t)(0x1111*i));
}

static void world(void) {
    FcDrawPacket up=panel(first,3),down=panel(first,-3);
    /* Rows 12 and 255 are live bytes of later frames. */
    fill(first,1,2);
    fill(first+PC_RADIO_FRAME_BYTES,3,4);
    memset(fc_game_pointer(first+255*256),5,256);
    draw(up);
    assert(at(270,74)==0x1111);
    draw(down);
    assert(at(270,88)==0x2222);
    const hd_texture *page=capture(up,1);
    assert(reads==1 && page->indices[255*256+21]==1 && page->indices[12*256+21]==2);
    assert(!memcmp(page->indices,fc_game_pointer(first),PC_RADIO_FRAME_BYTES));
    uint64_t revision=page->revision;
    fill(first+PC_RADIO_FRAME_BYTES,4,3);
    memset(fc_game_pointer(first+255*256),3,256);
    draw(up);
    assert(at(270,74)==0x1111);
    draw(down);
    assert(at(270,88)==0x2222);
    assert(capture(up,1)->revision==revision);
    fc_set_u8(first+21,5);
    page=capture(up,1);
    assert(page->revision==revision+1 && page->indices[255*256+21]==5);
    draw(up);
    assert(at(270,74)==0x5555);

    /* A different sheet with the same slot and UVs must keep wrapping. */
    fill(sheet,1,2);
    palette(sheet-512);
    memset(fc_game_pointer(sheet+12*256),3,256);
    memset(fc_game_pointer(sheet+255*256),4,256);
    up.pixels=down.pixels=sheet;
    up.palette=down.palette=sheet-512;
    draw(up);
    assert(at(270,74)==0x4444);
    draw(down);
    assert(at(270,88)==0x3333);
    page=capture(up,1);
    assert(page->indices[255*256+21]==4 && page->indices[12*256+21]==3);
}

static void hud(void) {
    uint32_t last=first+(PC_RADIO_CAPACITY-1)*PC_RADIO_FRAME_BYTES;
    FcDrawPacket p={.style=0x85,.format=7,.slot=13,.pixels=last,.palette=first-512,
                    .uv={{0,0},{63,12}},.xy={{508,380}}};
    for (unsigned strip=0;strip<4;strip++) {
        memset(fc_game_pointer(last+strip*64),strip+1,64);
        memset(fc_game_pointer(last+11*256+strip*64),4-strip,64);
    }
    for (unsigned strip=0;strip<4;strip++) {
        p.uv[0].u=(uint8_t)(strip*64);
        p.xy[0].y=(int16_t)(380+24*strip);
        draw(p);
        for (unsigned x=508;x<634;x++) {
            assert(at(x,p.xy[0].y)==0x1111*(strip+1));
            assert(at(x,p.xy[0].y+23)==0x1111*(4-strip));
        }
        const hd_texture *page=capture(p,1);
        assert(page->indices[255*256+strip*64]==strip+1 && page->indices[12*256+strip*64]==4-strip);
    }
}

static void rejected(FcDrawPacket p) {
    unsigned before=reads;
    draw(p);
    for (unsigned i=0;i<PITCH*HEIGHT;i++) assert(!fc_get_u8(screen+i));
    assert(!capture(p,0) && reads==before);
}

static void malformed(void) {
    FcDrawPacket p=panel(first,3);
    const uint32_t wrong[]={first-1,first+1,first+PC_RADIO_CAPACITY*PC_RADIO_FRAME_BYTES,UINT32_MAX};
    for (unsigned i=0;i<sizeof wrong/sizeof *wrong;i++) rejected(panel(wrong[i],3));
    p.palette+=2;
    rejected(p);
    p.palette-=2;
    p.slot=12;
    rejected(p);
    p.slot=13;
    p.format=3;
    rejected(p);
    p.format=7;
    fc_set_u32(image+PC_RADIO_RESOURCE_BYTES,1);
    rejected(panel(first+PC_RADIO_FRAME_BYTES,3));
    fc_set_u32(image+PC_RADIO_RESOURCE_BYTES,0);
    rejected(p);
    fc_set_u32(image+PC_RADIO_RESOURCE_BYTES,PC_RADIO_CAPACITY+1);
    rejected(p);
    fc_set_u32(image+PC_RADIO_RESOURCE_BYTES,PC_RADIO_CAPACITY);
    fc_set_u32(image,image+PC_RADIO_RESOURCE_BYTES+1);
    rejected(p);
}

int main(void) {
    assert(fc_game_storage_begin());
    image=fc_game_allocate_buffer(PC_RADIO_STORAGE_BYTES);
    screen=fc_game_allocate_buffer(PITCH*HEIGHT);
    packet=fc_game_allocate_buffer(FC_DRAW_PACKET_BYTES);
    sheet=fc_game_allocate_buffer(PAGE+512);
    scene=hd_scene_create(2048);
    assert(image && screen && packet && sheet && scene);
    sheet+=512;
    first=image+PC_RADIO_RESOURCE_BYTES+PC_RADIO_HEADER_BYTES;
    fc_set_u32(image,image+PC_RADIO_RESOURCE_BYTES);
    fc_set_u32(image+PC_RADIO_RESOURCE_BYTES,PC_RADIO_CAPACITY);
    palette(first-512);
    fc_set_u32(PC_DISPLAY_REQUEST,4);
    fc_set_u32(PC_DISPLAY_BACK_PITCH,PITCH);
    fc_set_u8(PC_DISPLAY_RGB565,1);
    fc_set_u32(DP_FRAME,screen);
    const float unit=65536.0f;
    memcpy(fc_game_pointer(DP_UV_SCALE),&unit,sizeof unit);

    world();
    hud();
    malformed();
    hd_scene_destroy(scene);
    fc_game_storage_end();
    return 0;
}
