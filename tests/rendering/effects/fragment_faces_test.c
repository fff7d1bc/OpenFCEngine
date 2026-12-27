/* A selected triangle owns a child link, a second face is loose and a
   third command cannot form a piece. Exercise both cameras, the terminal
   pool node and nested expiry without loading a level. */
#include "rendering/effects/fragment_internal.h"
#include "rendering/effects/effect_callbacks.h"
#include "rendering/effects/effect_pose.h"
#include "rendering/effects/effect_request.h"
#include "rendering/effects/breakup.h"
#include "rendering/models/model_draw.h"
#include "rendering/models/rewrite_model_layout.h"
#include "rendering/view/rewrite_view_layout.h"
#include "rendering/rewrite_draw_layout.h"
#include "rendering/opengl/wide.h"
#include "gameplay/physics/floor.h"
#include "resources/game_pool.h"
#include "math/native_rng.h"
#include <assert.h>

FcRecordPage fc_record_pages[FC_RECORD_PAGES];
static _Alignas(uint32_t) uint8_t arena[0x520000];
enum {
    OWNER=0x1000, LINK=0x1100, MODEL=0x1200, GEOMETRY=0x1300,
    COMMANDS=0x2000, VERTICES=0x6000, NORMALS=0x6100, MATERIAL=0x6200,
    CAMERA=0x6300, CHILD=0x6400, PACKETS=0x7000, PARTS=0x10000,
    NODE_BYTES=88, SECOND=PARTS+NODE_BYTES, TERMINAL=SECOND+NODE_BYTES
};
static unsigned draws,births,requests,tags,releases,visits,flags,uv_calls;
static int exhausted,crowded;

int fc_arena_crowded(void) { return crowded; }
uint32_t fc_random_primary(void) { ++draws; return 255; }
void fc_pool_free(uint32_t address) { assert(address==OWNER); ++releases; }
uint32_t fc_prepare_effect(FcEffectMessage message) { assert(message.owner==OWNER); ++visits; return 0; }
uint32_t fc_common_effect_method(FcEffectMessage message) { return message.method; }
int fc_start_fragments(uint32_t owner,const void *overrides) {
    return fc_emit_fragments(owner,overrides);
}
int fc_fragment_base(uint32_t owner,const void *overrides,volatile uint32_t motion[3]) {
    (void)motion;
    assert(owner==OWNER && !overrides);
    return 0;
}
void fc_piece_speed(uint32_t owner,volatile uint32_t center[3],const volatile uint32_t *motion,
                    volatile uint16_t *pitch,volatile uint16_t *yaw,
                    volatile uint32_t *gravity,volatile uint32_t velocity[3]) {
    assert(owner==OWNER && !motion && !center[2]);
    *pitch=*yaw=0;
    *gravity=0;
    for (unsigned i=0;i<3;i++) velocity[i]=0;
}
uint32_t fc_attach_effect(uint32_t actor,uint32_t code,uint32_t bank,
                          const void *placement,uint32_t handler,int force) {
    assert(!actor && !code && !bank && !placement && !handler && !force);
    return exhausted?0:CHILD;
}
uint32_t fc_spawn_effect(uint32_t link,uint32_t parent,uint32_t code,const void *placement,uint32_t bank) {
    assert(link==CHILD && !parent && code==17 && !placement && bank==1);
    assert(fc_get_u32(OWNER+FRAGMENT_HEAD)==PARTS);
    assert(fc_get_u16(CHILD+PC_FX_LINK_COUNT)==1);
    ++births;
    return 1;
}
uint32_t fc_request_effect(uint32_t owner,uint32_t code,const void *placement,uint32_t bank,uint32_t handler) {
    assert(!owner && code==21 && bank==1 && !handler);
    const uint8_t *bytes=placement;
    assert(bytes[73]==5);
    assert(!memcmp(bytes+16,fc_game_pointer(CHILD+FRAGMENT_LINK_POSITION),12));
    ++requests;
    return 1;
}
uint32_t fc_floor_height(const volatile uint32_t point[3],volatile uint32_t normal[3],
                         volatile uint32_t *material,volatile uint32_t *support) {
    assert(!normal && !material && !support);
    return point[1]-1;
}
uint32_t fc_effect_source_pose(uint32_t owner) { assert(owner==OWNER); return owner+PC_FX_POSE; }
void fc_set_model_uv(uint32_t u,uint32_t v) {
    if (!uv_calls) assert(tags==2 && u==0x21 && v==0xb4);
    else assert(tags==4 && !u && !v);
    ++uv_calls;
}
int fc_wide_margin(void) { return 0; }
uint32_t fc_wide_horizontal(uint32_t value) { return value; }
uint8_t *fc_wide_model_columns(const uint8_t *clips,unsigned count,unsigned *margin) {
    (void)clips; (void)margin;
    assert(count==3 || count==4);
    return NULL;
}
void fc_wide_fragment_depth(uint32_t packet,uint32_t attachment,const FcProjectedPoint *points,unsigned count) {
    assert(packet==PACKETS+tags*FC_DRAW_PACKET_BYTES && attachment==LINK);
    assert(count==(tags%2?3u:4u));
    for (unsigned i=0;i<count;i++) assert(points[i].z==2048);
    assert(fc_get_u32(FC_DRAW_CURSOR)==packet+FC_DRAW_PACKET_BYTES);
    flags|=1u<<count;
    ++tags;
}

static void setup(unsigned nodes) {
    memset(arena,0,sizeof arena);
    fc_set_u32(OWNER+PC_FX_ATTACHMENT,LINK);
    fc_set_u32(LINK+PC_FX_LINK_SOURCE,MODEL);
    fc_set_u32(MODEL,GEOMETRY);
    fc_set_u32(GEOMETRY+PC_MODEL_VERTICES,VERTICES);
    fc_set_u32(GEOMETRY+PC_MODEL_NORMALS,NORMALS);
    fc_set_u32(GEOMETRY+PC_MODEL_MATERIALS,MATERIAL);
    fc_set_u32(GEOMETRY+PC_MODEL_LINKS,COMMANDS);
    fc_set_u32(VERTICES+4,VERTICES+12);
    fc_set_u32(NORMALS+4,NORMALS+12);
    fc_set_u32(PC_VIEW,CAMERA);
    for (unsigned i=0;i<9;i+=4) {
        fc_set_u32(MODEL+4+4*i,65536);
        fc_set_u32(CAMERA+PC_VIEW_MATRIX+4*i,65536);
    }
    fc_set_u32(MODEL+48,32768);
    for (unsigned i=0;i<4;i++) {
        fc_set_u16(VERTICES+16+8*i,(i==0 || i==3)?-32:32);
        fc_set_u16(VERTICES+18+8*i,i<2?-32:32);
    }
    fc_set_u32(COMMANDS,3);
    for (unsigned i=0;i<3;i++) {
        uint32_t command=COMMANDS+4+MODEL_COMMAND_BYTES*i;
        fc_set_u32(command,((3+i)<<8)|0x10);
        fc_set_u32(command+4,0x03020100);
    }
    fc_set_u32(FRAGMENT_FREE,PARTS);
    for (unsigned i=0;i<nodes;i++) fc_set_u32(PARTS+NODE_BYTES*i+PART_NEXT,PARTS+NODE_BYTES*(i+1));
    fc_set_u8(OWNER+PC_FX_MODE,2);
    fc_set_u32(FC_DRAW_CURSOR,PACKETS);
    draws=0;
}

static void lifecycle(void) {
    setup(2);
    fc_set_u16(OWNER+FRAGMENT_DURATION,3);
    fc_set_u8(OWNER+FRAGMENT_CHILD,17);
    fc_set_u8(OWNER+FRAGMENT_QUOTA,1);
    fc_set_u8(OWNER+FRAGMENT_SUCCESSOR,21);
    fc_set_u32(FRAGMENT_COUNT,2);
    FcEffectMessage message={.owner=OWNER,.method=FC_FX_METHOD_START};
    assert(fc_fragment_effect(message)==1);
    assert(draws==3 && births==1 && fc_get_u32(FRAGMENT_COUNT)==4);
    assert(fc_get_u32(OWNER+FRAGMENT_HEAD)==SECOND && fc_get_u32(SECOND+PART_NEXT)==PARTS);
    assert(fc_get_u32(FRAGMENT_FREE)==TERMINAL && !fc_get_u16(OWNER+FRAGMENT_DURATION));
    assert(fc_get_u32(PARTS+PART_LINK)==CHILD && fc_get_u16(PARTS+PART_LIFETIME)==258);
    assert(fc_get_u8(PARTS+PART_KIND)==(FC_FRAGMENT_ATTACHED|3));
    assert(fc_get_u8(SECOND+PART_KIND)==4);
    uint32_t eye[3]={0};
    fc_draw_fragments(OWNER,eye);
    assert(!uv_calls);
    fc_set_u8(LINK+64,0x21);
    fc_set_u8(LINK+65,0xb4);
    fc_set_u8(PC_SPLIT,1);
    fc_draw_fragments(OWNER,eye);
    assert(tags==4 && flags==24 && uv_calls==2);
    fc_set_u8(OWNER+PC_FX_FLAGS,FC_FX_DEFER);
    fc_update_fragments(OWNER,258);
    assert(fc_get_u16(PARTS+PART_LIFETIME)==258);
    fc_set_u8(OWNER+PC_FX_FLAGS,0);
    fc_set_u8(OWNER+FRAGMENT_SUCCESSOR,0);
    fc_set_u16(PARTS+PART_LIFETIME,259);
    fc_update_fragments(OWNER,258);
    assert(fc_get_u16(SECOND+PART_LIFETIME)==UINT16_MAX && fc_get_u16(PARTS+PART_LIFETIME)==1);
    fc_remove_fragments(OWNER);
    assert(fc_get_u32(OWNER+FRAGMENT_HEAD)==PARTS && fc_get_u32(FRAGMENT_FREE)==SECOND);
    fc_set_u8(OWNER+FRAGMENT_SUCCESSOR,21);
    fc_update_fragments(OWNER,1);
    fc_remove_fragments(OWNER);
    assert(!fc_get_u32(OWNER+FRAGMENT_HEAD) && fc_get_u32(FRAGMENT_FREE)==PARTS);
    assert(fc_get_u32(FRAGMENT_COUNT)==2 && requests==1 && !(fc_get_u16(CHILD+PC_FX_LINK_COUNT)));
    assert(fc_get_u8(CHILD+PC_FX_LINK_FLAGS)&1);
    assert(fc_get_u8(OWNER+PC_FX_FLAGS)&FC_FX_REMOVE);
    message.method=FC_FX_METHOD_RELEASE;
    assert(!fc_fragment_effect(message));
    assert(visits==2 && releases==1);
}

static void whole_model(void) {
    setup(0);
    fc_set_u8(LINK+PC_FX_LINK_FLAGS,2);
    fc_set_u32(OWNER+FRAGMENT_MODEL_STATE,PARTS);
    fc_set_u8(OWNER+FRAGMENT_FLAGS,FC_FRAGMENT_MODEL);
    fc_set_u16(PARTS+24,8);
    fc_update_fragments(OWNER,8);
    fc_remove_fragments(OWNER);
    assert(!fc_get_u16(PARTS+24) && !fc_get_u8(OWNER+PC_FX_FLAGS));
    fc_set_u16(PARTS+24,7);
    fc_update_fragments(OWNER,8);
    fc_remove_fragments(OWNER);
    assert(fc_get_u16(PARTS+24)==UINT16_MAX);
    assert(fc_get_u8(OWNER+PC_FX_FLAGS)&FC_FX_REMOVE);
}

static void selection(void) {
    setup(0);
    assert(!fc_emit_fragments(OWNER,NULL));
    assert(fc_get_u32(FRAGMENT_FREE)==PARTS && !fc_get_u32(FRAGMENT_COUNT));
    setup(2);
    exhausted=1;
    fc_set_u8(OWNER+FRAGMENT_CHILD,17);
    fc_set_u8(OWNER+FRAGMENT_QUOTA,1);
    assert(fc_emit_fragments(OWNER,NULL));
    assert(fc_get_u8(PARTS+PART_KIND)==3 && births==1);
    fc_free_fragment_owner(OWNER);
    assert(!fc_get_u32(FRAGMENT_COUNT) && releases==2);
    setup(200);
    /* All draws start at 255. The next 199 collisions must advance
       beyond the eighth word without clobbering the motion vector. */
    fc_set_u32(COMMANDS,512);
    for (unsigned i=255;i<455;i++) fc_set_u32(COMMANDS+4+i*MODEL_COMMAND_BYTES,3<<8);
    assert(fc_emit_fragments(OWNER,NULL));
    assert(draws==201 && fc_get_u32(FRAGMENT_COUNT)==200);
    assert(fc_get_u32(FRAGMENT_FREE)==PARTS+200*NODE_BYTES);
    setup(200);
    crowded=1;
    fc_set_u32(FRAGMENT_COUNT,199);
    assert(!fc_emit_fragments(OWNER,NULL));
    assert(draws==0 && fc_get_u32(FRAGMENT_COUNT)==199);
}

int main(void) {
    for (unsigned i=0;i<sizeof arena/65536;i++)
        fc_record_pages[i]=(FcRecordPage){arena+i*65536,sizeof arena-i*65536};
    lifecycle();
    whole_model();
    selection();
    return 0;
}
