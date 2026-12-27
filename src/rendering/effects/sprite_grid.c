/* The cell list owns sprite records. Time-limited entries prepend and
   permanent entries append. A protected entry stops the collector. */
#include "sprites.h"
#include "native_sprites.h"
#include "native_ribbon.h"
#include "rewrite_sprite_layout.h"
#include "rewrite_ribbon_layout.h"
#include "gameplay/actors/native_props.h"
#include "gameplay/physics/floor.h"
#include "platform/records.h"
#include "rendering/models/native_packed.h"
#include "resources/game_pool.h"
#include "math/native_rng.h"
#include "math/rewrite_angles.h"

static uint32_t slot(uint32_t cell) { return fc_get_u32(PC_SPRITE_GRID)+4*cell; }
static uint32_t next(uint32_t node) { return fc_get_u32(node+PC_SPRITE_NEXT); }
static uint32_t clock_now(void) { return fc_get_u32(PC_SPRITE_CLOCK); }
static uint8_t flags(uint32_t node) { return fc_get_u8(node+PC_SPRITE_FLAGS); }

static void detach(uint32_t node,uint32_t cell) {
    uint32_t first=slot(cell);
    FcSpriteCursor old=fc_sprite_find(fc_get_u32(first),node,next);
    if (old.current==node) fc_set_u32(old.previous?old.previous+PC_SPRITE_NEXT:first,next(node));
}

void fc_remove_sprite(uint32_t node) {
    int16_t cell=(int16_t)fc_get_u16(node+PC_SPRITE_CELL);
    if (cell>=0) detach(node,cell);
    fc_pool_return(fc_get_u32(PC_SPRITE_POOL),node);
}

void fc_collect_sprites(void) {
    if (!fc_get_u32(PC_SPRITE_GRID)) return;
    uint32_t count=fc_get_u32(PC_SPRITE_ROWS)*fc_get_u32(PC_SPRITE_STRIDE);
    for (uint32_t cell=count-1;(int32_t)cell>=0;cell--) {
        uint32_t previous=0,node=fc_get_u32(slot(cell));
        while (node) {
            int32_t expiry=fc_get_u32(node+PC_SPRITE_EXPIRY);
            enum FcSpriteVisit step=fc_sprite_visit(node,expiry,flags,clock_now);
            if (step==FC_SPRITE_STOP_CELL) break;
            uint32_t following=next(node);
            if (step==FC_SPRITE_KEEP) previous=node;
            else {
                fc_set_u32(previous?previous+PC_SPRITE_NEXT:slot(cell),following);
                fc_pool_return(fc_get_u32(PC_SPRITE_POOL),node);
                if (previous) following=next(previous);
            }
            node=following;
        }
    }
}

static void relink(uint32_t node,uint32_t cell) {
    int16_t previous=(int16_t)fc_get_u16(node+PC_SPRITE_CELL);
    enum FcSpriteMove move=fc_sprite_move(previous,cell);
    if (move==FC_SPRITE_STAY) return;
    if (move==FC_SPRITE_RELINK) detach(node,previous);

    fc_set_u16(node+PC_SPRITE_CELL,cell);
    uint32_t first=slot(cell),head=fc_get_u32(first);
    if (fc_sprite_permanent(fc_get_u32(node+PC_SPRITE_EXPIRY)) && head) {
        uint32_t tail=fc_sprite_find(head,0,next).previous;
        fc_set_u32(tail+PC_SPRITE_NEXT,node);
        fc_set_u32(node+PC_SPRITE_NEXT,0);
    } else {
        fc_set_u32(node+PC_SPRITE_NEXT,head);
        fc_set_u32(first,node);
    }
}

void fc_place_sprite(uint32_t node,const uint32_t origin[3],uint32_t width,uint32_t height,
                     uint32_t yaw,uint32_t pitch,uint32_t roll) {
    uint32_t x=origin[0],y=origin[1],z=origin[2];
    relink(node,fc_sprite_cell(x,z,fc_get_u32(PC_SPRITE_STRIDE)));
    uint8_t style=flags(node);
    fc_set_u32(node+PC_SPRITE_BOUND,fc_sprite_bound(width,height).bound);
    if (style&FC_SPRITE_BILLBOARD) {
        FcSpriteBillboard box=fc_sprite_billboard(x,z,width,height);
        fc_set_u16(node+PC_SPRITE_X,box.x);
        fc_set_u16(node+PC_SPRITE_Y,y>>4);
        fc_set_u16(node+PC_SPRITE_Z,box.z);
        fc_set_u16(node+PC_SPRITE_HEIGHT,box.height);
        fc_set_u16(node+PC_SPRITE_WIDTH,box.width);
        if (yaw) {
            style|=FC_SPRITE_ROTATED;
            fc_set_u16(node+PC_SPRITE_ANGLE,yaw);
        } else style&=(uint8_t)~FC_SPRITE_ROTATED;
        fc_set_u8(node+PC_SPRITE_FLAGS,style);
    } else {
        uint32_t pose[12];
        pose[9]=x&FC_SPRITE_CELL_MASK;
        pose[10]=y;
        pose[11]=z&FC_SPRITE_CELL_MASK;
        fc_rotate_axes(pose,FC_WORLD_ROTATION,yaw,pitch,roll,pc_quarter_wave());
        FcSpriteXZ quad[FC_SPRITE_POINT_COUNT];
        fc_sprite_quad(width,height,quad);
        uint16_t points[FC_SPRITE_POINT_COUNT][4]={{0}};
        for (unsigned i=0;i<FC_SPRITE_POINT_COUNT;i++) {
            points[i][0]=quad[i].x;
            points[i][2]=quad[i].z;
        }
        fc_model_batch(FC_MODEL_LOCAL,pose,points,fc_game_pointer(node+PC_SPRITE_POINTS),
                       FC_SPRITE_POINT_COUNT);
    }
    FcSpriteXZ half=fc_sprite_halves(width,height);
    FcPropMask mask=fc_props_mask(z,x,z-half.z,z+half.z,x-half.x,x+half.x);
    fc_set_u16(node+PC_SPRITE_MASK,mask.bits);
}

static uint32_t angle(int16_t value) {
    return value<0?fc_random_primary()&FC_SPRITE_ANGLE_MASK:(uint32_t)value;
}

static uint32_t create(const FcSpriteTemplate *request,int32_t lifetime) {
    if (request->width<FC_SPRITE_MIN_SIZE && request->height<FC_SPRITE_MIN_SIZE) return 0;
    if (!fc_get_u32(PC_SPRITE_GRID)) return 0;
    int32_t key=request->type;
    if (!fc_sprite_animated(key)) {
        uint32_t bank=fc_get_u32(PC_SPRITE_BITMAPS);
        int32_t count=fc_get_u32(bank);
        uint32_t id=bank+PC_SPRITE_BITMAP_HEADER+PC_SPRITE_BITMAP_ID;
        for (key=0;key<count;key++,id+=PC_SPRITE_BITMAP_BYTES)
            if (fc_get_u8(id)==request->type) break;
        if (key>=count) return 0;
    }

    uint32_t node=fc_pool_take(fc_get_u32(PC_SPRITE_POOL));
    if (!node) {
        fc_collect_sprites();
        node=fc_pool_take(fc_get_u32(PC_SPRITE_POOL));
        if (!node) return 0;
    }
    fc_set_u16(node+PC_SPRITE_KEY,key);
    if (fc_sprite_animated(key)) {
        fc_set_u32(node+PC_SPRITE_STARTED,clock_now());
        fc_set_u16(node+PC_SPRITE_INTERVAL,request->interval);
    }
    fc_set_u8(node+PC_SPRITE_RED,request->red);
    fc_set_u8(node+PC_SPRITE_GREEN,request->green);
    fc_set_u8(node+PC_SPRITE_BLUE,request->blue);
    fc_set_u8(node+PC_SPRITE_FLAGS,request->flags);
    fc_set_u32(node+PC_SPRITE_EXPIRY,fc_sprite_deadline(lifetime,clock_now));
    FcSpriteFloor floor=fc_sprite_floor(request->floor);
    uint32_t y=floor.query?fc_ranked_floor(request->position,floor.layer):0;
    fc_set_u16(node+PC_SPRITE_CELL,UINT16_MAX);
    /* Negative angles consume a draw in axis order, even on billboards. */
    uint32_t yaw=angle(request->yaw);
    uint32_t pitch=angle(request->pitch);
    uint32_t roll=angle(request->roll);
    uint32_t origin[]={request->position[0],y+((uint32_t)request->elevation<<4),request->position[2]};
    fc_place_sprite(node,origin,(uint32_t)request->width<<4,(uint32_t)request->height<<4,
                    yaw,pitch,roll);
    return node;
}

void fc_insert_permanent_sprite(uint32_t definition) {
    FcSpriteTemplate request={
        .type=(int8_t)fc_get_u8(definition+PC_SPRITE_TEMPLATE_TYPE),
        .floor=(int8_t)fc_get_u8(definition+PC_SPRITE_TEMPLATE_FLOOR),
        .elevation=(int16_t)fc_get_u16(definition+PC_SPRITE_TEMPLATE_ELEVATION),
        .width=(int16_t)fc_get_u16(definition+PC_SPRITE_TEMPLATE_WIDTH),
        .height=(int16_t)fc_get_u16(definition+PC_SPRITE_TEMPLATE_HEIGHT),
        .yaw=(int16_t)fc_get_u16(definition+PC_SPRITE_TEMPLATE_YAW),
        .pitch=(int16_t)fc_get_u16(definition+PC_SPRITE_TEMPLATE_PITCH),
        .roll=(int16_t)fc_get_u16(definition+PC_SPRITE_TEMPLATE_ROLL),
        .flags=fc_get_u8(definition+PC_SPRITE_TEMPLATE_FLAGS),
        .red=fc_get_u8(definition+PC_SPRITE_TEMPLATE_RED),
        .green=fc_get_u8(definition+PC_SPRITE_TEMPLATE_GREEN),
        .blue=fc_get_u8(definition+PC_SPRITE_TEMPLATE_BLUE)
    };
    if (request.type<0) request.interval=(int16_t)fc_get_u16(definition+PC_SPRITE_TEMPLATE_INTERVAL);
    for (unsigned i=0;i<3;i++) request.position[i]=fc_get_u32(definition+PC_SPRITE_TEMPLATE_X+4*i);
    create(&request,-1);
}

FcSpriteSpawn fc_spawn_sprite(int32_t id,FcSpriteTemplate request) {
    int32_t count=fc_get_u32(PC_PYR_COUNT);
    uint32_t definitions=fc_get_u32(PC_PYR_DEFINITIONS);
    for (int32_t index=0;index<count;index++) {
        uint32_t row=fc_get_u32(definitions+4*index);
        if ((int16_t)fc_get_u16(row)!=id) continue;
        request.type=(int8_t)~index;
        uint32_t duration=fc_ribbon_template_duration(fc_get_u8(row+2),request.interval);
        return (FcSpriteSpawn){create(&request,duration),duration};
    }
    return (FcSpriteSpawn){0};
}

static void leaf_color(uint32_t leaf) {
    for (unsigned i=0;i<3;i++) {
        uint32_t node=fc_get_u32(leaf+PC_LEAF_SPRITE);
        fc_set_u8(node+PC_SPRITE_RED+i,fc_get_u8(leaf+PC_LEAF_RED+i));
    }
}

void fc_spawn_ribbon_sprite(uint32_t leaf) {
    uint32_t origin[3];
    for (unsigned i=0;i<3;i++) origin[i]=fc_get_u32(leaf+PC_LEAF_X+4*i);
    uint32_t yaw=fc_random_primary()&FC_SPRITE_ANGLE_MASK;
    fc_set_u16(leaf+PC_LEAF_ANGLE,yaw);
    uint16_t diameter=fc_get_u16(leaf+PC_LEAF_RADIUS)<<1;
    FcSpriteTemplate request={
        .position={origin[0],origin[1],origin[2]},
        .width=diameter,.height=diameter,.flags=22,.floor=-1,
        .elevation=fc_asr32(origin[1],4),.yaw=yaw,.interval=-1,
        .red=fc_get_u8(leaf+PC_LEAF_RED),.green=fc_get_u8(leaf+PC_LEAF_GREEN),
        .blue=fc_get_u8(leaf+PC_LEAF_BLUE)
    };
    fc_set_u32(leaf+PC_LEAF_SPRITE,0);
    FcSpriteSpawn sprite=fc_spawn_sprite(10,request);
    fc_set_u32(leaf+PC_LEAF_SPRITE,sprite.node);
    if (sprite.node) leaf_color(leaf);
}

void fc_update_ribbon_sprite(uint32_t leaf) {
    uint32_t width=(uint32_t)(int16_t)fc_get_u16(leaf+PC_LEAF_RADIUS)<<5;
    uint32_t node=fc_get_u32(leaf+PC_LEAF_SPRITE);
    enum FcRibbonSpriteAction action=fc_ribbon_sprite_action(width,node!=0);
    if (action==FC_RIBBON_WAIT) return;
    uint32_t origin[3];
    for (unsigned i=0;i<3;i++) origin[i]=fc_get_u32(leaf+PC_LEAF_X+4*i);
    if (action==FC_RIBBON_UPDATE_SPRITE) {
        leaf_color(leaf);
        uint32_t yaw=(int16_t)fc_get_u16(leaf+PC_LEAF_ANGLE);
        fc_place_sprite(fc_get_u32(leaf+PC_LEAF_SPRITE),origin,width,width,yaw,0,0);
    } else fc_spawn_ribbon_sprite(leaf);
}

void fc_release_ribbon_sprite(uint32_t leaf) {
    uint32_t node=fc_get_u32(leaf+PC_LEAF_SPRITE);
    if (!node) return;
    fc_remove_sprite(node);
    fc_set_u32(leaf+PC_LEAF_SPRITE,0);
}
