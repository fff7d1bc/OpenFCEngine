/* Terrain, model and effect views. The stock producers, shared visibility,
   contacts, software arena and resource owners still execute unchanged.
   Auxiliary terrain has a private table, basis, point scratch and arena.
   Terrain and eligible model packets replace their original ranges only
   in a separate, stably bucketed GPU list. */
#include "rendering/models/glow.h"
#include "rendering/view/project_points.h"
#include "rendering/models/model_draw.h"
#include "platform/player_exit.h"
#include "rendering/view/native_projection.h"
#include "rendering/view/terrain.h"
#include "rendering/effects/native_cloud.h"
#include "rendering/effects/sprites.h"
#include "rendering/models/native_modelsvc.h"
#include "gameplay/actors/native_moving_platform.h"
#include "gameplay/missions/native_progression.h"
#include "gameplay/actors/actor_callbacks.h"
#include "rendering/effects/rewrite_cloud_layout.h"
#include "rendering/effects/rewrite_sprite_layout.h"
#include "rendering/effects/rewrite_effect_layout.h"
#include "gameplay/actors/rewrite_component_layout.h"
#include "platform/rewrite_display_layout.h"
#include "rendering/models/rewrite_model_layout.h"
#include "rendering/models/rewrite_modelsvc_pose.h"
#include "gameplay/actors/rewrite_moving_platform_layout.h"
#include "gameplay/physics/rewrite_terrain_layout.h"
#include "rendering/view/rewrite_view_layout.h"
#include "rendering/view/rewrite_terrain_packet.h"
#include "rendering/rewrite_draw_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef FC_DESKTOP_PLAYER
#define WIN32_LEAN_AND_MEAN
#ifdef _WIN32
#include <windows.h>
#endif
#endif
#include "platform/records.h"
#include "wide.h"
#include "rendering/scene.h"
#include "occlusion.h"
#include "rendering/impact_depth.h"

enum { DATA=0x486000, DATA_N=0x8e000, POINT_N=PC_TERRAIN_POINT_BYTES,
       PACKET=FC_DRAW_PACKET_BYTES, MAX_PACKETS=8192, ARENA_N=MAX_PACKETS*PACKET,
       BASIS_N=36,
       TERRAIN_OFF=0, MERGE_OFF=ARENA_N, TABLE_OFF=2*ARENA_N,
       BASIS_OFF=TABLE_OFF+PC_VIEW_STRIDE, POINT_OFF=BASIS_OFF+BASIS_N,
       MODEL_OFF=POINT_OFF+POINT_N, MODEL_VERTEX_OFF=MODEL_OFF+128,
       MODEL_FLAG_OFF=MODEL_VERTEX_OFF+2048,
       PRIVATE_N=(MODEL_FLAG_OFF+256+65535)&~65535 };

struct hud_group {uint32_t first,end;int side;};
struct view_splice {uint32_t begin,end,first,count;};
struct cloud_point {
    uint32_t cursor;
    int16_t x,y,depth;
    uint8_t size,command,blend,red,green,blue;
};
enum { MAX_SLICES=129 };
enum { MAX_HUD_GROUPS=7 }; /* radio, ammo, badge, health, radar, divider, PA */
enum draw_pass { REGION, TERRAIN, PACKETS, RIGID_POSE, PARTS_POSE, GLOW };
/* Only one auxiliary producer runs at a time. Its table, basis, points,
   instance, clip bytes and output packets already have private storage. */
struct terrain_state {
    uint8_t points[4],selected,lights[256],scroll[2],uv[8];
};
struct model_state {
    uint8_t clip[4],points[MODEL_LIGHT-MODEL_POINTS+12];
    uint8_t matrix[MODEL_BASE_LIGHT-MODEL_VERTEX_BASE];
    uint8_t normals[MODEL_POINTS-PC_MODEL_NORMAL_DATA];
};
_Static_assert(MODEL_BASE_LIGHT-MODEL_TRANSFORMS==8*PC_MATRIX_BYTES,"All eight pose slots");
_Static_assert(MODEL_POINTS-PC_MODEL_NORMAL_DATA==256*PC_POINT_BYTES,"All transformed normals");
static struct {
    struct hud_group pending[MAX_HUD_GROUPS],hud[MAX_HUD_GROUPS];
    unsigned pending_count,hud_count;
    uint32_t base,old_base,old_begin,old_end,terrain_count,merged_count,head;
    uint32_t aux_count,source_end;
    struct view_splice slices[MAX_SLICES];
    struct cloud_point points[FC_CLOUD_LIMIT];
    unsigned point_count,point_slot;
    unsigned slice_count,model_attempts,models,model_packets,model_skips;
    unsigned articulated,with_effects,extra_packets,glows,glow_packets;
#ifdef FC_CHECK_MODEL_RESTORE
    unsigned restored[GLOW+1],empty,rejected;
#endif
    unsigned sections,extra_sections,frames,refused,submitted;
    struct fc_occlusion_list stock_occluders,extra_occluders,merged_occluders;
    int running,margin,failed,terrain_ready,sorted_ready;
    uint8_t *saved_data,cursor[4];
    union { struct terrain_state terrain; struct model_state model; } saved;
    const char *failure;
#ifdef FC_DESKTOP_PLAYER
    unsigned validation_checks;
#endif
} wide;

/* Preserve the identity of each model invocation across a wider projection.
   The effect pass reads the same packet arena (original or spliced) as the
   renderer, including on a frame that falls back to the original view. */
static struct {
    struct fc_impact_pass stock,extra,merged;
    unsigned next,model,extra_end,unit,has_units;
} impact;
_Static_assert((unsigned)MAX_PACKETS<=FC_IMPACT_PACKETS,
               "Impact slots must cover the whole packet arena");

static void begin_impacts(uint32_t base){
    impact.model=impact.next=impact.extra_end=0;
    impact.unit=impact.has_units=0;
    impact.stock.base=fc_scene_capturing()?base:0;
    impact.stock.count=impact.extra.count=impact.merged.count=0;
    if(!impact.stock.base)return;
    memset(impact.stock.face,0,sizeof impact.stock.face);
}
void fc_wide_face_depth(uint32_t packet,uint32_t a,uint32_t b,uint32_t c,uint32_t d,uint32_t bias){
    if(!impact.model || impact.model>UINT16_MAX || !impact.stock.base)return;
    struct fc_impact_pass *pass=wide.running?&impact.extra:&impact.stock;
    uint32_t off=packet-pass->base;
    if(off%PACKET || off/PACKET>=FC_IMPACT_PACKETS)return;
    if(!a || !b || !c || !d || (a|b|c|d|bias)>INT16_MAX)return;
    pass->face[off/PACKET]=(struct fc_impact_face){.model=impact.model,.depth={a,b,c,d},.bias=bias,
                                                 .unit=impact.unit};
    if(impact.unit)impact.has_units=1;
    if(wide.running && impact.extra_end<=off/PACKET)impact.extra_end=off/PACKET+1;
}
/* Loose pieces are projected by the effect system into the original
   arena. Its scratch points expire when the piece draw returns. */
void fc_wide_fragment_depth(uint32_t packet,uint32_t attachment,const FcProjectedPoint *points,unsigned corners){
    if(!impact.stock.base || !attachment || !points || wide.running ||
       (corners!=3 && corners!=4))return;
    uint32_t off=packet-impact.stock.base;
    if(off%PACKET || off/PACKET>=FC_IMPACT_PACKETS)return;
    struct fc_impact_face piece={.attachment=attachment};
    for(unsigned i=0;i<corners;i++){
        piece.depth[i]=points[i].z;
        if(piece.depth[i]<=0)return;
    }
    impact.stock.face[off/PACKET]=piece;
}
static void record_flash(struct fc_impact_pass *pass,uint32_t first,uint32_t end,
                         uint32_t instance,int depth){
    if(!impact.stock.base || pass->count>=FC_IMPACT_FLASHES || first<pass->base ||
       end<=first || end-pass->base>FC_IMPACT_PACKETS*PACKET ||
       (first-pass->base)%PACKET || (end-first)%PACKET)return;
    struct fc_impact_flash flash={.first=first,.key=(int32_t)fc_get_u32(first),
                                  .wedges=(end-first)/PACKET};
    if(instance && depth>0){
        int radius=(int16_t)fc_get_u16(instance+PC_FX_WIDTH);
        uint32_t link=fc_get_u32(instance+PC_FX_ATTACHMENT);
        if(link && radius>0){
            flash.attachment=link;
            flash.front=depth-radius;
        }
    }
    pass->flash[pass->count++]=flash;
}
void fc_wide_flash_depth(uint32_t first,uint32_t end,uint32_t instance,int depth){
    record_flash(&impact.stock,first,end,instance,depth);
}
const struct fc_impact_pass *fc_wide_impacts(int expanded){
    if(expanded && !wide.sorted_ready)return NULL;
    const struct fc_impact_pass *pass=expanded?&impact.merged:&impact.stock;
    return pass->count || impact.has_units?pass:NULL;
}

static int readable(uint32_t va,uint32_t n) {
    if(!va || !n || n>4*1024*1024 || va>0x7f000000u-n)return 0;
#ifdef FC_DESKTOP_PLAYER
    wide.validation_checks++;
    return fc_game_readable(va,n);
#else
    return 1;
#endif
}
static void fail(const char *why) {wide.failed=1;if(!wide.failure)wide.failure=why;}
static void report_refusal(void) {
    if(wide.refused++<8)fprintf(stderr,"wide refused: %s\n",wide.failure?wide.failure:"invalid source state");
}
static int allocate(void) {
    if(wide.base)return 1;
    if (!fc_game_draw_scratch(PRIVATE_N)) { fail("drawing scratch unavailable"); return 0; }
    wide.base=FC_DRAW_SCRATCH;
    return 1;
}

/* Use one description of what each producer borrows, including the
   empty and rejected paths. The original producers run before this save. */
enum transfer { SAVE, RESTORE };
static inline void field(enum transfer action,void *saved,uint32_t key,size_t bytes) {
    if(action==SAVE)memcpy(saved,fc_game_pointer(key),bytes);
    else memcpy(fc_game_pointer(key),saved,bytes);
}
static void draw_fields(enum transfer action,enum draw_pass pass) {
    if(pass==REGION){
        field(action,wide.saved_data,DATA,DATA_N);
        return;
    }
    field(action,wide.cursor,FC_DRAW_CURSOR,sizeof wide.cursor);
    if(pass==GLOW)return;
    if(pass==TERRAIN){
        struct terrain_state *t=&wide.saved.terrain;
        field(action,t->points,PC_TERRAIN_POINTS,sizeof t->points);
        field(action,&t->selected,PC_LIGHT_GRID_CURRENT,sizeof t->selected);
        field(action,t->lights,FC_TERRAIN_LIGHTS,sizeof t->lights);
        field(action,t->scroll,FC_TERRAIN_SCROLL,sizeof t->scroll);
        field(action,t->uv,FC_TERRAIN_UV_SCRATCH,sizeof t->uv);
        return;
    }
    struct model_state *m=&wide.saved.model;
    field(action,m->clip,MODEL_CLIP,sizeof m->clip);
    if(pass==PACKETS){
        /* Reusing projected vertices also reuses their pose and light.
           A camera material still selects the reflection style. */
        field(action,m->matrix,MODEL_REFLECTION,1);
        return;
    }
    field(action,m->points,MODEL_POINTS,sizeof m->points);
    if(pass==PARTS_POSE){
        field(action,m->matrix,MODEL_VERTEX_BASE,sizeof m->matrix);
        field(action,m->normals,PC_MODEL_NORMAL_DATA,sizeof m->normals);
    }else{
        field(action,m->matrix,MODEL_VERTEX_BASE,MODEL_TRANSFORMS-MODEL_VERTEX_BASE+PC_MATRIX_BYTES);
    }
}
#ifdef FC_CHECK_MODEL_RESTORE
/* Deliberately independent of the restore ranges. Compare every world
   byte, including the ends outside the old general snapshot. */
static uint8_t before_draw[FC_WORLD_BYTES];
#endif
static int save_draw(enum draw_pass pass) {
    if(pass==REGION && !wide.saved_data){
        wide.saved_data=malloc(DATA_N);
        if(!wide.saved_data)return 0;
    }
#ifdef FC_CHECK_MODEL_RESTORE
    memcpy(before_draw,fc_game_pointer(FC_WORLD_START),sizeof before_draw);
#endif
    draw_fields(SAVE,pass);
    return 1;
}
static void restore_draw(enum draw_pass pass) {
    draw_fields(RESTORE,pass);
    wide.running=0;
#ifdef FC_CHECK_MODEL_RESTORE
    const uint8_t *current=fc_game_pointer(FC_WORLD_START);
    if(memcmp(before_draw,current,sizeof before_draw)){
        unsigned i=0;
        while(before_draw[i]==current[i])i++;
        fprintf(stderr,"wide pass=%d changed world %08x from %02x to %02x\n",
                pass,FC_WORLD_START+i,before_draw[i],current[i]);
        abort();
    }
    wide.restored[pass]++;
#endif
}
int fc_wide_running(void){return wide.running;}
int fc_wide_margin(void){return wide.running?wide.margin:0;}
uint32_t fc_wide_horizontal(uint32_t value) {
    if(!wide.running)return value;
    /* Widen only the conservative horizontal bound; near and vertical source
       predicates still execute. Positive source magnitudes are expected. */
    if(value>INT32_MAX){fail("horizontal fixed-point overflow");return value;}
    unsigned center=fc_projection_center(fc_get_u8(PC_SPLIT));
    return (uint32_t)((uint64_t)value*center/(center+(unsigned)wide.margin));
}
static int packet_room(unsigned count) {
    if(!wide.running)return 1;
    uint32_t p=fc_get_u32(FC_DRAW_CURSOR),lo=wide.base+TERRAIN_OFF;
    if(wide.failed || p<lo || p-lo>ARENA_N-count*PACKET || (p-lo)%PACKET){
        fail("private packet capacity or cursor");return 0;
    }
    return 1;
}
int fc_wide_packet_room(void){return packet_room(1);}
static int fan_cap(uint32_t cap){return cap==4 || cap==8 || cap==12;}
static int glow_cap(uint32_t cap){return fan_cap(cap) || cap==16 || cap==20;}
int fc_wide_fan_room(uint32_t cap) {
    if(!wide.running)return 1;
    if(!glow_cap(cap)){fail("unsupported fan");return 0;}
    return packet_room(cap);
}
static int policy(void) {
    int margin=fc_scene_wide();
    /* Terrain runs before 00414e80 locks the software surface. Its pitch is
       transient/zero between frames, so it cannot gate source-independent
       packet production here. scene.c validates pitch at actual consumption. */
    int valid=fc_get_u8(PC_SPLIT)?(margin==214 || margin==128):(margin==427 || margin==256);
    return valid && fc_get_u32(PC_PHASE)==FC_PHASE_PLAY && fc_get_u8(PC_DISPLAY_RGB565)?margin:0;
}
static int clamp(int x,int lo,int hi){return x<lo?lo:x>hi?hi:x;}

static int validate_grid(int z,int x,int *z_count,int *x_count) {
    uint32_t grid=fc_get_u32(PC_TERRAIN_GRID),sections=fc_get_u32(PC_TERRAIN_SECTIONS);
    if(!readable(grid,PC_TERRAIN_FIRST_CELL)){fail("grid header unreadable");return 0;}
    uint32_t w=fc_get_u32(grid+PC_TERRAIN_WIDTH),h=fc_get_u32(grid+PC_TERRAIN_HEIGHT);
    uint32_t declared=fc_get_u32(grid);
    /* GRDB+12 fields retain disk stride w. +0x24 already skips the first
       sentinel column, and the final sentinel row is outside the runtime
       domain. arg0 Z is the inner column; arg1 X is the outer row. */
    if(w<=FC_VIEW_TILES || h<=FC_VIEW_TILES || w>512 || h>512){
        fail("grid dimensions unsupported");return 0;
    }
    if(!declared || declared>0x3fff){fail("declared section count unsupported");return 0;}
    int columns=(int)w-1,rows=(int)h-1;
    if(z<0 || x<0 || z>columns-FC_VIEW_TILES || x>rows-FC_VIEW_TILES){
        fail("stock terrain origin outside runtime grid");
        if(wide.refused<8)fprintf(stderr,"wide grid origin z=%d x=%d disk=%ux%u runtime=%ux%u\n",z,x,w,h,w-1,h-1);
        return 0;
    }
    if(!readable(grid,PC_TERRAIN_FIRST_CELL+4*(w*(h-1)-1))){fail("runtime grid cells unreadable");return 0;}
    int z0=clamp(z-1,0,columns-1),z1=clamp(z+FC_VIEW_TILES,0,columns-1);
    int x0=clamp(x-1,0,rows-1),x1=clamp(x+FC_VIEW_TILES,0,rows-1);
    /* The source lookup has no bounds or section-pointer guard. Validate the
       full cells that any clamped 5x5 auxiliary preparation can visit. */
    for(int row=x0;row<=x1;row++)for(int col=z0;col<=z1;col++){
        uint32_t cell=fc_get_u32(grid+pc_terrain_cell_offset(row,col,w));
        uint32_t id=pc_terrain_section_offset(cell)/4;
        if(!id || id>declared){
            fail("runtime section ID outside declared count");
            if(wide.refused<8)fprintf(stderr,"wide grid cell z=%d x=%d id=%u declared=%u\n",col,row,id,declared);
            return 0;
        }
        if(sections>UINT32_MAX-4*id || !readable(sections+4*id,4) ||
           !readable(fc_get_u32(sections+4*id),PC_TERRAIN_SECTION_HEADER)){
            fail("shifted section pointer unreadable");
            if(wide.refused<8)fprintf(stderr,"wide grid cell z=%d x=%d id=%u word=%08x disk=%ux%u\n",col,row,id,cell,w,h);
            return 0;
        }
    }
    *z_count=columns;*x_count=rows;return 1;
}
static void auxiliary(int z,int x,int z_count,int x_count) {
    uint32_t table=wide.base+TABLE_OFF,basis=wide.base+BASIS_OFF;
    /* validate_grid puts the central 5x5 window inside the runtime grid.
       Clamping can only shorten a one-cell shift. Relative to (z-1,x-1)
       every cell fits in seven X rows with seven Z bits per row. */
    static const int offsets[5][2]={{0,0},{-1,-1},{1,-1},{-1,1},{1,1}};
    enum { SPAN=FC_VIEW_TILES+2 };
    _Static_assert(SPAN<=8,"One bit per column, including both margins");
    uint8_t visited[SPAN]={0};
    uint32_t masks[SPAN][SPAN]={0};
    wide.sections=wide.extra_sections=0;
    for(unsigned window=0;window<5 && !wide.failed;window++){
        int window_z=clamp(z+offsets[window][0],0,z_count-FC_VIEW_TILES);
        int window_x=clamp(x+offsets[window][1],0,x_count-FC_VIEW_TILES);
        /* The preparer writes only the mask for an invisible tile.
           Start every window with an empty private table. */
        memset(fc_game_pointer(table),0,PC_VIEW_STRIDE);
        fc_prepare_terrain(window_z,window_x,table,fc_game_pointer(basis));
        /* Keep the central pass first for its integer coordinates. Even an
           empty entry owns its cell when a later window overlaps it. */
        unsigned first_row=window_x-(x-1),first_column=window_z-(z-1);
        for(unsigned ix=0;ix<FC_VIEW_TILES;ix++){
            uint8_t *row=&visited[first_row+ix];
            for(unsigned iz=0;iz<FC_VIEW_TILES;iz++){
                uint32_t entry=table+pc_view_tile_offset(ix,iz);
                uint8_t bit=(uint8_t)(1u<<(first_column+iz));
                if(*row&bit){fc_set_u32(entry,0);continue;}
                *row|=bit;
                if(fc_get_u32(entry)){
                    if(!readable(fc_get_u32(entry+4),PC_TERRAIN_SECTION_HEADER)){fail("prepared section unreadable");return;}
                    masks[first_row+ix][first_column+iz]=fc_get_u32(entry);
                    wide.sections++;if(window)wide.extra_sections++;
                }
            }
        }
        fc_draw_terrain(window_z,window_x,table,fc_game_pointer(basis));
    }
    /* Each sprite belongs to one cell and emits at most one packet.
       Keep the terrain boundary so a full frame can omit just the decals. */
    uint32_t bytes=fc_get_u32(FC_DRAW_CURSOR)-(wide.base+TERRAIN_OFF);
    wide.terrain_count=bytes/PACKET;
    if(!bytes || bytes>(MAX_PACKETS-PC_SPRITE_CAPACITY)*PACKET)return;
    /* Keep decals after all terrain, including the shifted windows. Only
       these private masks see the sides of the display. */
    for(int row=0;row<SPAN && !wide.failed;row++)
        for(int col=0;col<SPAN;col++)
            if(masks[row][col])fc_draw_margin_decals(z-1+col,x-1+row,masks[row][col]);
}
void fc_wide_terrain(uint32_t z,uint32_t x,uint32_t table,const uint32_t basis[9]) {
    uint32_t begin=fc_get_u32(FC_DRAW_CURSOR),old_base=fc_get_u32(FC_DRAW_RECORDS);
    fc_draw_terrain(z,x,table,basis);
    uint32_t end=fc_get_u32(FC_DRAW_CURSOR);
    wide.terrain_ready=wide.sorted_ready=0;wide.failure=NULL;wide.failed=0;
    wide.slice_count=wide.aux_count=wide.model_attempts=0;
    wide.point_count=0;
    wide.stock_occluders.count=wide.extra_occluders.count=wide.merged_occluders.count=0;
    begin_impacts(old_base);
    int margin=policy(),z_count=0,x_count=0;
    if(!margin)return;
    if(begin<old_base || end<=begin || (begin-old_base)%PACKET || (end-begin)%PACKET ||
       end-old_base>FC_DRAW_CAPACITY*PACKET){fail("stock terrain arena range");report_refusal();return;}
    if(!readable(table,PC_VIEW_STRIDE)){fail("stock prepared table unreadable");report_refusal();return;}
    if(!readable(fc_get_u32(PC_TERRAIN_POINTS),POINT_N)){fail("stock point scratch unreadable");report_refusal();return;}
    if(!validate_grid((int32_t)z,(int32_t)x,&z_count,&x_count)){report_refusal();return;}
    if(!allocate()){report_refusal();return;}
    impact.extra.base=wide.base;
    impact.merged.base=wide.base+MERGE_OFF;
    memset(impact.extra.face,0,sizeof impact.extra.face);
#ifdef FC_NATIVE_MODEL_PASS
    const enum draw_pass pass=TERRAIN;
#else
    const enum draw_pass pass=REGION;
#endif
    if(!save_draw(pass)){fail("host snapshot allocation");report_refusal();return;}
    memcpy(fc_game_pointer(wide.base+POINT_OFF),fc_game_pointer(fc_get_u32(PC_TERRAIN_POINTS)),POINT_N);
    memcpy(fc_game_pointer(wide.base+BASIS_OFF),basis,BASIS_N);
    memset(fc_game_pointer(wide.base+TERRAIN_OFF),0,ARENA_N);
    wide.running=1;wide.margin=margin;
    fc_set_u32(FC_DRAW_CURSOR,wide.base+TERRAIN_OFF);
    fc_set_u32(PC_TERRAIN_POINTS,wide.base+POINT_OFF);
    auxiliary((int32_t)z,(int32_t)x,z_count,x_count);
    uint32_t cursor=fc_get_u32(FC_DRAW_CURSOR),lo=wide.base+TERRAIN_OFF;
    if(cursor<lo || cursor-lo>ARENA_N || (cursor-lo)%PACKET)fail("terrain output cursor");
    restore_draw(pass);
    if(wide.failed || !wide.terrain_count){if(!wide.failed)fail("empty wider terrain");report_refusal();return;}
    wide.old_base=old_base;wide.old_begin=begin;wide.old_end=end;wide.terrain_ready=1;
    wide.aux_count=(cursor-lo)/PACKET;
    wide.slices[0].begin=begin;wide.slices[0].end=end;
    wide.slices[0].first=0;wide.slices[0].count=wide.aux_count;wide.slice_count=1;
    if(!(wide.frames++%500))fprintf(stderr,"wide terrain sections=%u extra=%u packets=%u stock=%u margin=%d restored=1\n",
        wide.sections,wide.extra_sections,wide.terrain_count,(end-begin)/PACKET,margin);
}

/* 00419d50 leaves the 3DHY and 3DMI payloads twelve bytes beyond their
   chunk headers. Check their actual byte lengths before walking the rig. */
static uint32_t payload(uint32_t address,uint32_t tag,unsigned limit) {
    if(address<12 || !readable(address-12,12) || fc_get_u32(address-12)!=tag)return 0;
    uint32_t bytes=fc_get_u32(address-8);
    if(bytes<=12 || bytes-12>limit || !readable(address,bytes-12))return 0;
    return bytes-12;
}
static int covered(uint8_t *used,unsigned first,unsigned count,unsigned limit) {
    if(first+count>limit)return 0;
    for(unsigned i=first;i<first+count;i++)if(used[i]++)return 0;
    return 1;
}
static int hierarchy(uint32_t resource,unsigned frame,unsigned nv,unsigned nn) {
    uint32_t parts=fc_get_u32(resource+PC_MODEL_HIERARCHY),channels=fc_get_u32(resource+PC_MODEL_POSE_CHANNELS);
    unsigned bytes=payload(parts,0x33444859,32*PC_MODEL_DESCRIPTOR_BYTES);
    unsigned values=payload(channels,0x33444d49,2*(65536+4096))/2;
    if(!bytes || bytes%PC_MODEL_DESCRIPTOR_BYTES || !values)return 0;
    /* 00428380 composes slot d from d-1. Slots 0..7 at 004a05c0 end
       before the view light. 004280f0 projects the terminal row, too.
       Require one writer per point and normal, so stale scratch cannot enter
       the draw. The stock transforms still run in descriptor order. */
    uint8_t vertices[256]={0},normals[256]={0};
    unsigned depth=0,written_v=0,written_n=0;
    for(unsigned i=0;i<bytes;i+=PC_MODEL_DESCRIPTOR_BYTES){
        uint32_t row=parts+i;
        unsigned d=fc_get_u8(row+PC_MODEL_SLOT),flags=fc_get_u8(row+PC_MODEL_SELECTORS);
        if(!d || d>7 || d>depth+1 || fc_model_last_part(flags)!=(i+PC_MODEL_DESCRIPTOR_BYTES==bytes))return 0;
        depth=d;
        unsigned normal_count=fc_get_u8(row+PC_MODEL_NORMAL_COUNT);
        unsigned point_count=fc_get_u8(row+PC_MODEL_POINT_COUNT);
        if(!covered(normals,fc_get_u8(row+PC_MODEL_NORMAL_START),normal_count,nn) ||
           !covered(vertices,fc_get_u8(row+PC_MODEL_POINT_START),point_count,nv))return 0;
        written_n+=normal_count;written_v+=point_count;
        for(unsigned j=FC_MODEL_MOVE_X;j<=FC_MODEL_TURN_Z;j++){
            uint16_t field=fc_get_u16(row+pc_model_component_offset(j));
            FcModelSample sample=fc_model_sample(j,flags,field,frame);
            if(sample.indexed && sample.index>=values)return 0;
        }
    }
    return written_v==nv && written_n==nn;
}
enum { RIGID=1, ARTICULATED=2, EFFECTS=4, REFLECTED=8 };
enum { REFLECTION_SHEET=9, FACE_PAIR=2*PACKET };
/* Copy the complete instance. From the resource header we need only
   the fields through the pointer to the per-frame boxes. */
enum { INSTANCE_BYTES=80, RESOURCE_BYTES=PC_MODEL_BOXES+4 };
/* Some rigid, unlit models ask for reflection normal zero but store no
   normals. The PC computes its UVs using the first six bytes following
   that empty list. Accept only the known layout where those bytes are
   part of a complete, adjacent radii header. Never invent a normal or
   use this exception for lighting. */
static int empty_reflection_basis(uint32_t normals,uint32_t radii) {
    return normals<=UINT32_MAX-16 && radii==normals+16 &&
           payload(normals,0x34444e4c,4)==4 && fc_get_u32(normals-4)==1 &&
           payload(radii,0x3344524c,4)==4 && fc_get_u32(radii-4)==1 && !fc_get_u32(radii);
}
static int model_kind(uint32_t instance,const void *flags,unsigned *vertex_count,unsigned *capacity) {
    if(!readable(instance,INSTANCE_BYTES) || !flags || (*(const uint8_t *)flags&0x20))return 0;
    uint32_t resource=fc_get_u32(instance+PC_SHAPE_MODEL);
    if(!readable(resource,RESOURCE_BYTES))return 0;
    unsigned current=fc_get_u16(instance+PC_SHAPE_FRAME);
    if(current>4095 || current>=fc_get_u16(resource+PC_MODEL_FEATURES))return 0;
    /* A rigid draw may use a smaller restore set. Use the same geometry
       decision as the producer before allowing that path. */
    FcModelGeometry geometry=fc_model_geometry_path(fc_get_u32(resource+PC_MODEL_FEATURES));
    int model=geometry==FC_MODEL_RIGID?RIGID:ARTICULATED;
    /* Articulated meshes share frame zero geometry, bounds center and
       parameters. Only channels use the instance frame. Keep its radius. */
    unsigned frame=model==ARTICULATED?0:current;
    uint32_t vertices=fc_get_u32(resource+PC_MODEL_VERTICES),normals=fc_get_u32(resource+PC_MODEL_NORMALS);
    uint32_t slot=pc_model_frame_offset(frame);
    if(!readable(vertices,slot+4) || !readable(normals,slot+4) ||
       frame>=fc_get_u32(vertices) || frame>=fc_get_u32(normals))return 0;
    uint32_t vb=fc_get_u32(vertices+slot),nb=fc_get_u32(normals+slot);
    if(!readable(vb,4) || !readable(nb,4))return 0;
    uint32_t nv=fc_get_u32(vb),nn=fc_get_u32(nb);
    if(!nv || nv>256 || nn>256 || !readable(vb,4+8*nv) || !readable(nb,4+8*nn))return 0;
    if(model==ARTICULATED && !hierarchy(resource,current,nv,nn))return 0;
    *vertex_count=nv;
    uint32_t commands=fc_get_u32(resource+PC_MODEL_LINKS),materials=fc_get_u32(resource+PC_MODEL_MATERIALS);
    uint32_t params=fc_get_u32(resource+PC_MODEL_RADII);
    if(!readable(commands,4) || !readable(params,slot+4) || frame>=fc_get_u32(params) ||
       !readable(fc_get_u32(resource+PC_MODEL_BOXES),16+16*frame))return 0;
    uint32_t n=fc_get_u32(commands);
    if(!n || n>2048 || !readable(commands,4+MODEL_COMMAND_BYTES*n) || n>MAX_PACKETS-wide.aux_count)return 0;
    /* A mesh can interleave ordinary faces, reflections and effects. Each
       reflected polygon needs a second slot, even if the old camera culled
       it. Reserve the full output before touching the auxiliary arena. */
    uint32_t extents=fc_get_u32(params+slot),limit=n;
    int empty_basis=!nn && model==RIGID && empty_reflection_basis(nb,extents);
    for(unsigned i=0;i<n;i++){
        uint32_t p=commands+4+MODEL_COMMAND_BYTES*i,word=fc_get_u32(p);
        FcModelCommand command=fc_model_command(word);
        unsigned kind=command.shape;
        FcModelShade style=fc_model_shade(word);
        if(kind==FC_MODEL_SQUARE || kind==FC_MODEL_STRIP || kind==FC_MODEL_FAN){
            model|=EFFECTS;
            if(!readable(extents,4) || fc_get_u32(extents)>256 ||
               !readable(extents,4+2*fc_get_u32(extents)) || fc_get_u8(p+4)>=nv)return 0;
            if(kind==FC_MODEL_FAN){
                /* Fans emit their own wedges and return no surface for
                   reflection. Even a flagged fan uses inline colours and
                   a wedge count, never a material offset or a second layer. */
                unsigned cap=word>>16;
                if(!fan_cap(cap) || fc_get_u8(p+8)>=fc_get_u32(extents))return 0;
                limit+=cap-1;
                if(limit>MAX_PACKETS-wide.aux_count)return 0;
                continue;
            }
            if(command.reflected || (style!=FC_MODEL_FLAT_MONO && style!=FC_MODEL_SPECIAL_RGB) ||
               fc_get_u8(p+6)>=fc_get_u32(extents) ||
               (kind==FC_MODEL_STRIP && (fc_get_u8(p+5)>=nv || fc_get_u8(p+7)>=fc_get_u32(extents))))return 0;
        }else{
            if(kind!=FC_MODEL_TRIANGLE && kind!=FC_MODEL_QUAD)return 0;
            for(unsigned j=0;j<kind;j++)if(fc_get_u8(p+4+j)>=nv)return 0;
        }
        uint32_t offset=word>>16;
        int textured=word&FC_MODEL_TEXTURED;
        if((word&7)!=(kind==FC_MODEL_TRIANGLE?3u:4u) || style>FC_MODEL_SPECIAL_RGB ||
           !readable(materials,offset+(textured?16:4)) ||
           (textured && !readable(fc_get_u32(materials+offset+12),0x34)))return 0;
        unsigned normal_count=0;
        if(style==FC_MODEL_FACE_MONO || style==FC_MODEL_FACE_RGB)normal_count=1;
        if(style==FC_MODEL_VERTEX_MONO || style==FC_MODEL_VERTEX_RGB)normal_count=kind;
        /* Reflection coordinates read a normal per corner even on a flat face. */
        if(command.reflected){
            model|=REFLECTED;
            normal_count=kind;
            if(++limit>MAX_PACKETS-wide.aux_count)return 0;
        }
        unsigned available=nn;
        if(empty_basis && command.reflected && style==FC_MODEL_FLAT_MONO)available=1;
        for(unsigned j=0;j<normal_count;j++)if(fc_get_u8(p+8+j)>=available)return 0;
    }
    if((model&REFLECTED) &&
       (!(model&RIGID) || !(fc_get_u8(instance+PC_SHAPE_DRAW_FLAGS)&FC_MODEL_CAMERA) ||
        !readable(fc_get_u32(PC_VIEW),12) ||
        !readable(fc_get_u32(fc_draw_sheet_slot(REFLECTION_SHEET)),52)))return 0;
    if(capacity)*capacity=limit;
    return model;
}
/* The model draw is shared. Only tag a registered class 10 support or
   the standalone class 11 purchase sign. Its six quads and one triangle
   are shared across levels, with different resources and artwork. */
static int occlusion_model(uint32_t instance,const void *flags,unsigned *nv){
    if(!fc_scene_capturing() || instance<PC_ACTOR_MODEL)return OCC_OTHER;
    uint32_t actor=instance-PC_ACTOR_MODEL;
    if(flags!=fc_game_pointer(actor+PC_ACTOR_FLAGS) || !readable(actor,PC_ACTOR_MODEL+INSTANCE_BYTES))return OCC_OTHER;
    if(fc_get_u8(actor+PC_ACTOR_CLASS)==FC_CLASS_MOVING_SUPPORT &&
       fc_get_u32(actor+PC_ACTOR_METHOD)==FC_ACTOR_MOVING_SUPPORT){
        uint32_t count=fc_get_u32(PC_PLATFORM_SUPPORT_COUNT);
        if(count>FC_PLATFORM_SUPPORTS)return OCC_OTHER;
        for(unsigned i=0;i<count;i++)
            if(fc_get_u32(PC_PLATFORM_SUPPORT_LIST+PC_PLATFORM_SUPPORT_BYTES*i)==actor &&
               model_kind(instance,flags,nv,NULL)==RIGID)return OCC_DECK;
    }else if(fc_get_u8(actor+PC_ACTOR_CLASS)==FC_CLASS_LINKED_MODEL &&
             fc_get_u32(actor+PC_ACTOR_METHOD)==FC_ACTOR_LINKED_MODEL &&
             readable(actor,PC_LINKED_PARENT+4) && !fc_get_u32(actor+PC_LINKED_PARENT) &&
             model_kind(instance,flags,nv,NULL)==RIGID && *nv==10){
        /* model_kind validated the complete command span and indices. */
        uint32_t commands=fc_get_u32(fc_get_u32(instance+PC_SHAPE_MODEL)+PC_MODEL_LINKS);
        if(fc_get_u32(commands)!=7)return OCC_OTHER;
        for(unsigned i=0;i<7;i++)
            if(fc_get_u16(commands+4+MODEL_COMMAND_BYTES*i)!=(i==6?0x03c3:0x04c4))return OCC_OTHER;
        return OCC_SIGN;
    }
    return OCC_OTHER;
}

/* The producer can omit faces. Match actual packet corners against the
   still-live projection before the next model reuses its scratch space.
   Ambiguous coincidences and unprojected vertices retain stock order. */
static void tag_faces(struct fc_occlusion_list *list,uint32_t begin,uint32_t end,
                      uint32_t points,unsigned nv,int role,int32_t height){
    if(!nv || end<=begin || (end-begin)%PACKET || (end-begin)/PACKET>FC_OCCLUSION_FACES-list->count ||
       !readable(begin,end-begin) || !readable(points,8*nv))return;
    for(uint32_t p=begin;p<end;p+=PACKET){
        unsigned code=fc_get_u8(p+4),corners=code&7;
        if(fc_get_u8(p+5)!=7 || (role==OCC_DECK?code!=0xa4:(code!=0xc4 && code!=0xc3)))continue;
        struct fc_occlusion_face face={.packet=p,.tag={.role=role,.height=height}};
        unsigned j=0;
        for(;j<corners;j++){
            uint32_t xy=fc_get_u32(p+40+4*j);
            int depth=0;
            for(unsigned k=0;k<nv;k++){
                uint32_t v=points+8*k;
                if(fc_get_u32(v)!=xy)continue;
                int z=(int16_t)fc_get_u16(v+4);
                if(z<=0 || (depth && z!=depth)){depth=0;break;}
                depth=z;
            }
            if(!depth)break;
            face.tag.depth[j]=(int16_t)depth;
        }
        if(j==corners)list->face[list->count++]=face;
    }
}

/* Surface shading always writes style 2..5. Only the reflection pass
   emits a textured command with style zero, immediately before its mate. */
static int reflection_layer(uint32_t packet){
    return (fc_get_u8(packet+FC_DRAW_COMMAND)&0xf0)==FC_MODEL_TEXTURED;
}

static int same_face(uint32_t a,uint32_t b,unsigned corners){
    return fc_get_u32(a)==fc_get_u32(b) &&
           !memcmp(fc_game_pointer(a+FC_DRAW_XY),fc_game_pointer(b+FC_DRAW_XY),4*corners);
}

/* Preserve the entire stock stream as an ordered subsequence. A strip can
   already be present outside the old width, so match before testing X.
   Never split a reflection from its surface or reuse a stale blend byte. */
static int merge_reflections(uint32_t begin,uint32_t end,uint32_t lo,uint32_t cursor){
    if(end!=begin && !readable(begin,end-begin))return 0;
    int width=2*(int)fc_projection_center(fc_get_u8(PC_SPLIT));
    for(uint32_t p=lo;p<cursor;){
        unsigned corners=fc_get_u8(p+FC_DRAW_COMMAND)&7;
        if(corners!=3 && corners!=4)return 0;
        unsigned span=reflection_layer(p)?FACE_PAIR:PACKET;
        if(span==FACE_PAIR &&
           (cursor-p<span || reflection_layer(p+PACKET) ||
            (fc_get_u8(p+PACKET+FC_DRAW_COMMAND)&7)!=corners ||
            !same_face(p,p+PACKET,corners)))return 0;
        unsigned matched=0;
        while(matched<span && matched<end-begin &&
              fc_get_u8(begin+matched+FC_DRAW_COMMAND)==fc_get_u8(p+matched+FC_DRAW_COMMAND) &&
              same_face(begin+matched,p+matched,corners))matched+=PACKET;
        if(matched==span){
            memcpy(fc_game_pointer(p),fc_game_pointer(begin),span);
            begin+=span;
            p+=span;
            continue;
        }
        if(matched)return 0;
        int left=1,right=1;
        for(unsigned j=0;j<corners;j++){
            int x=(int16_t)fc_get_u16(fc_draw_x(p,j));
            if(x>=0)left=0;
            if(x<width)right=0;
        }
        if(!left && !right)return 0;
        if(span==FACE_PAIR)fc_set_u8(p+FC_DRAW_BLEND,1);
        p+=span;
    }
    return begin==end;
}

/* model_kind validated the ranges and the hierarchy. A descriptor or
   command that aliases mutable draw state may change during projection.
   Keep the general snapshot for those draws and for arbitrary producers. */
#ifdef FC_NATIVE_MODEL_PASS
static int stable_region(uint32_t p,uint32_t bytes) {
    return p>=FC_WORLD_START+FC_WORLD_BYTES && p<wide.base && bytes<=wide.base-p;
}
static enum draw_pass model_pass(uint32_t instance,const void *flags,unsigned vertices,int kind,int projected) {
    if(!stable_region(instance,INSTANCE_BYTES))return REGION;
    uintptr_t offset=(uintptr_t)flags-(uintptr_t)fc_game_pointer(FC_WORLD_START);
    if(offset<FC_WORLD_BYTES)return REGION;
    uint32_t resource=fc_get_u32(instance+PC_SHAPE_MODEL);
    if(!stable_region(resource,RESOURCE_BYTES))return REGION;
    uint32_t commands=fc_get_u32(resource+PC_MODEL_LINKS);
    if(!stable_region(commands,4) ||
       !stable_region(commands,4+MODEL_COMMAND_BYTES*fc_get_u32(commands)))return REGION;
    if(projected)return PACKETS;
    uint32_t frame=(kind&ARTICULATED)?0:fc_get_u16(instance+PC_SHAPE_FRAME);
    uint32_t slot=pc_model_frame_offset(frame);
    uint32_t points=fc_get_u32(resource+PC_MODEL_VERTICES);
    uint32_t normals=fc_get_u32(resource+PC_MODEL_NORMALS);
    if(!stable_region(points,slot+4) || !stable_region(normals,slot+4) ||
       !stable_region(fc_get_u32(points+slot),4+8*vertices))return REGION;
    if(kind&ARTICULATED){
        /* hierarchy() requires at most 32 descriptors. In particular
           the slot and normal ranges must stay valid through the draw. */
        uint32_t parts=fc_get_u32(resource+PC_MODEL_HIERARCHY);
        if(!stable_region(parts,32*PC_MODEL_DESCRIPTOR_BYTES))return REGION;
        return PARTS_POSE;
    }
    return RIGID_POSE;
}
#else
static enum draw_pass model_pass(uint32_t instance,const void *flags,unsigned vertices,int kind,int projected) {
    (void)instance;(void)flags;(void)vertices;(void)kind;(void)projected;
    return REGION;
}
#endif

/* One projection, two clip masks. Articulated models may project the
   parts in any order. Never use points left by a previous model. */
static struct {
    uint8_t clip[256];
    unsigned captured;
} display_projection;

uint8_t *fc_wide_model_columns(const uint8_t *clips,unsigned count,unsigned *margin){
    if(!impact.model || wide.running || !wide.terrain_ready || !count)return NULL;
    uintptr_t offset=(uintptr_t)clips-(uintptr_t)fc_game_pointer(fc_get_u32(MODEL_CLIP));
    if(offset>=sizeof display_projection.clip || count>sizeof display_projection.clip-offset)return NULL;
    *margin=wide.margin;
    display_projection.captured+=count;
    return display_projection.clip+offset;
}

/* The model path also draws scenery, particles and menu previews. Only
   a game unit's own model and flag block establish an eligible surface. */
static int unit_model(uint32_t instance,const void *flags){
    if(!impact.stock.base || instance<PC_ACTOR_MODEL)return 0;
    uint32_t actor=instance-PC_ACTOR_MODEL;
    if(flags!=fc_game_pointer(actor+PC_ACTOR_FLAGS) || !readable(actor,PC_ACTOR_MODEL+INSTANCE_BYTES))return 0;
    switch(fc_get_u8(actor+PC_ACTOR_CLASS)){
    case FC_CLASS_PLAYER:case FC_CLASS_ANIMATED:case FC_CLASS_TURRET:
    case FC_CLASS_AIRCRAFT:case FC_CLASS_PLAYER_PROXY:case FC_CLASS_CARRIER:
    case FC_CLASS_SQUAD:case FC_CLASS_CAPTAIN:return 1;
    default:return 0;
    }
}
int fc_wide_model(uint32_t source,const void *attributes,uint32_t groups) {
    uint32_t begin=fc_get_u32(FC_DRAW_CURSOR);
    unsigned model=impact.model=++impact.next;
    impact.unit=unit_model(source,attributes);
    display_projection.captured=0;
    int visible=fc_admit_model(source,attributes,groups);
    impact.model=0;
    uint32_t end=fc_get_u32(FC_DRAW_CURSOR);
    unsigned nv=0;
    int role=occlusion_model(source,attributes,&nv);
    int32_t height=role?(int32_t)fc_get_u32(source+PC_SHAPE_ORIGIN+4):0;
    if(role)tag_faces(&wide.stock_occluders,begin,end,fc_get_u32(MODEL_POINTS),nv,role,height);
    if(!wide.terrain_ready || !policy() || wide.model_attempts++>=128)return visible;
    if(begin<wide.old_end || end<begin || (begin-wide.old_base)%PACKET ||
       (end-begin)%PACKET || end-wide.old_base>FC_DRAW_CAPACITY*PACKET ||
       wide.slice_count>=MAX_SLICES){wide.model_skips++;return visible;}
    unsigned capacity=0;
    int kind=role?RIGID:model_kind(source,attributes,&nv,&capacity);
    if(!kind){wide.model_skips++;return visible;}
    /* A rejected bounding sphere has no pose. Only then do we need
       the full camera path. A projected model keeps its exact vertices,
       lighting, animation and normals. */
    int projected=visible && display_projection.captured==nv;
    if(projected){
        uint32_t codes=fc_get_u32(MODEL_CLIP);
        if(!readable(codes,nv) || !readable(fc_get_u32(MODEL_POINTS),8*nv)){wide.model_skips++;return visible;}
        if(!memcmp(fc_game_pointer(codes),display_projection.clip,nv))return visible;
    }else if(kind!=RIGID && visible){
        uint32_t codes=fc_get_u32(MODEL_CLIP);
        if(!readable(codes,nv)){wide.model_skips++;return visible;}
        unsigned i=0;while(i<nv && (fc_get_u8(codes+i)&0x41))i++;
        if(i==nv)return visible;
    }
    enum draw_pass pass=model_pass(source,attributes,nv,kind,projected);
    if(!save_draw(pass)){wide.model_skips++;return visible;}
    uint32_t instance=wide.base+MODEL_OFF,flags;
    memcpy(fc_game_pointer(instance),fc_game_pointer(source),INSTANCE_BYTES);
    memcpy(&flags,attributes,sizeof flags);
    wide.running=1;wide.failed=0;wide.failure=NULL;
    uint32_t first=wide.aux_count,lo=wide.base+first*PACKET;
    if(kind&REFLECTED)memset(fc_game_pointer(lo),0,capacity*PACKET);
    fc_set_u32(FC_DRAW_CURSOR,lo);
    fc_set_u32(MODEL_CLIP,wide.base+MODEL_FLAG_OFF);
    impact.model=model;
    if(projected){
        memcpy(fc_game_pointer(fc_get_u32(MODEL_CLIP)),display_projection.clip,nv);
        fc_model_packets(instance,(flags>>25)&1,groups);
    }else{
        fc_set_u32(MODEL_POINTS,wide.base+MODEL_VERTEX_OFF);
        fc_admit_model(instance,&flags,groups);
    }
    impact.model=0;
    uint32_t cursor=fc_get_u32(FC_DRAW_CURSOR);
    if(cursor<lo || cursor>wide.base+ARENA_N || (cursor-lo)%PACKET)fail("model packet cursor");
    unsigned count=wide.failed?0:(cursor-lo)/PACKET;
    restore_draw(pass);
#ifdef FC_CHECK_MODEL_RESTORE
    if(wide.failed)wide.rejected++;
    else if(!count)wide.empty++;
#endif
    if(wide.failed){wide.model_skips++;wide.failed=0;}
    /* A rejected projection gives its slots back to the next model. A
       billboard or a different primitive can then reuse a quad's address. */
    unsigned original=(end-begin)/PACKET;
    if(kind!=RIGID && count<=original)count=0;
    if(count && (kind&REFLECTED) &&
       (count>capacity || !merge_reflections(begin,end,lo,cursor)))count=0;
    if(impact.extra_end>first+count){
        memset(impact.extra.face+first+count,0,(impact.extra_end-first-count)*sizeof *impact.extra.face);
        impact.extra_end=first+count;
    }
    if(!count)return visible;
    if(role)tag_faces(&wide.extra_occluders,lo,cursor,
                      projected?fc_get_u32(MODEL_POINTS):wide.base+MODEL_VERTEX_OFF,nv,role,height);
    if(kind&ARTICULATED)wide.articulated++;
    if(kind&EFFECTS)wide.with_effects++;
    if(kind!=RIGID)wide.extra_packets+=count-original;
    unsigned s=wide.slice_count++;
    wide.slices[s].begin=begin;wide.slices[s].end=end;
    wide.slices[s].first=first;wide.slices[s].count=count;
    wide.aux_count+=count;wide.models++;wide.model_packets+=count;
    return visible;
}

/* 0042aa70 has already transformed this cell. Keep its stock rejection:
   only the private camera needs the square, and simulation may recycle
   the cell before the draw list is consumed. In split play the PC still
   accepts 1280..2559, including all of the extra right margin. */
void fc_wide_cloud(uint32_t cloud,uint32_t cell,const FcProjectedPoint *projected,uint8_t flag) {
    if(wide.running || !wide.terrain_ready || !wide.slice_count || wide.point_count>=FC_CLOUD_LIMIT ||
       policy()!=wide.margin || !projected)return;
    int split=!!fc_get_u8(PC_SPLIT);
    int x=projected->x,y=(uint16_t)projected->y,z=projected->z;
    /* projectpoints leaves X/Y in camera space at or behind its near plane. */
    if(fc_get_u32(PC_PLAYER_COUNT)!=1u+split || (uint16_t)x<FC_PROJECT_WIDTH ||
       y>=FC_PROJECT_HEIGHT || z<=FC_PROJECT_LIST_NEAR)return;
    /* Kind 5 packs whole source pixels. Round negative quarters down,
       then test the rectangle, including a partially visible left edge. */
    int px=(int32_t)fc_asr32((uint32_t)x,2);
    int right=2*(int)fc_projection_center(split)+wide.margin;
    if(px*4>=right || (px+FC_CLOUD_SIZE_MAX)*4<=-wide.margin ||
       !readable(cell,PC_CELL_BYTES) || !readable(cloud,PC_CLOUD_DRAW+1))return;
    int size=fc_cloud_size(fc_get_u16(cell+PC_CELL_AGE_SIZE));
    if((px+size)*4<=-wide.margin)return;

    uint32_t cursor=fc_get_u32(FC_DRAW_CURSOR);
    unsigned n=wide.point_count;
    if(!n)wide.point_slot=wide.slice_count;
    if(wide.point_slot!=wide.slice_count ||
       cursor<(n?wide.points[n-1].cursor:wide.slices[wide.point_slot-1].end) ||
       cursor-wide.old_base>FC_DRAW_CAPACITY*PACKET || (cursor-wide.old_base)%PACKET)return;
    wide.points[n]=(struct cloud_point){cursor,px,y/4,z-256,size,0x35|(flag&8),
        fc_cloud_blend(fc_get_u8(cloud+PC_CLOUD_DRAW)),fc_get_u8(cell+PC_CELL_RED),
        fc_get_u8(cell+PC_CELL_GREEN),fc_get_u8(cell+PC_CELL_BLUE)};
    wide.point_count=n+1;
}

/* Count the stock packets left after replacement. Extra decals follow the
   terrain in the first slice, so trimming its tail preserves later draws. */
static void fit_margin_effects(uint32_t end) {
    unsigned n=wide.point_count,at=wide.point_slot;
    if(!n && wide.slices[0].count==wide.terrain_count)return;
    unsigned retained=(end-wide.old_base)/PACKET;
    for(unsigned i=0;i<wide.slice_count;i++)
        retained-=(wide.slices[i].end-wide.slices[i].begin)/PACKET;
    if(retained>MAX_PACKETS-wide.aux_count){
        wide.slices[0].count=wide.terrain_count;
        return;
    }
    /* Cloud draws precede glow draws. Consecutive misses at a single
       stock cursor share one insertion. */
    if(!n)return;
    uint32_t limit=at<wide.slice_count?wide.slices[at].begin:end;
    if(wide.points[n-1].cursor>limit)return;
    unsigned groups=1;
    for(unsigned i=1;i<n;i++)groups+=wide.points[i].cursor!=wide.points[i-1].cursor;
    if(wide.slice_count+groups>MAX_SLICES || wide.aux_count+n>MAX_PACKETS ||
       retained>MAX_PACKETS-(wide.aux_count+n))return;
    memmove(wide.slices+at+groups,wide.slices+at,(wide.slice_count-at)*sizeof *wide.slices);
    wide.slice_count+=groups;
    for(unsigned i=0;i<n;i++){
        struct cloud_point p=wide.points[i];
        if(!i || p.cursor!=wide.points[i-1].cursor)
            wide.slices[at++]=(struct view_splice){p.cursor,p.cursor,wide.aux_count,0};
        wide.slices[at-1].count++;
        uint32_t dest=wide.base+wide.aux_count++*PACKET;
        memset(fc_game_pointer(dest),0,PACKET);
        fc_set_u32(dest,p.depth);
        fc_set_u8(dest+FC_DRAW_COMMAND,p.command);fc_set_u8(dest+FC_DRAW_BLEND,p.blend);
        fc_set_u8(dest+FC_DRAW_COLOUR+1,p.red);fc_set_u8(dest+FC_DRAW_COLOUR+2,p.green);
        fc_set_u8(dest+FC_DRAW_COLOUR+3,p.blue);
        fc_set_u16(fc_draw_x(dest,0),p.x);fc_set_u16(fc_draw_y(dest,0),p.y);
        fc_set_u16(fc_draw_x(dest,1),p.size);fc_set_u16(fc_draw_y(dest,1),p.size);
    }
}

/* Only the late glow pass (0042de42), after the original owner, lifetime,
   distance and view transforms. The 00457200 result was 0. Keep its Y
   bound and add just the new horizontal margin to its X bound. Never run
   the effect traversal or change stock visibility / the source arena. */
static unsigned depth_bounds(unsigned bounds,int32_t key,uint32_t begin,uint32_t end) {
    for(uint32_t p=begin;p<end;p+=PACKET){
        int32_t k=(int32_t)fc_get_u32(p);
        if(k)bounds|=(k<=key) | ((k>=key)<<1);
        if(bounds==3)break;
    }
    return bounds;
}
static int inside_depth_range(int32_t key,uint32_t cursor) {
    /* A new extremum could move unrelated geometry into different buckets.
       Include retained model packets even when the display clip mask was
       identical. Only the gaps between replacements survive the merge. */
    unsigned bounds=depth_bounds(0,key,wide.base,wide.base+wide.aux_count*PACKET);
    if(bounds==3)return 1;
    uint32_t p=wide.old_end;
    if(cursor<p || !readable(p,cursor-p))return 0;
    for(unsigned i=1;i<wide.slice_count;i++){
        struct view_splice slice=wide.slices[i];
        if(slice.begin<p || slice.end<slice.begin || slice.end>cursor)return 0;
        bounds=depth_bounds(bounds,key,p,slice.begin);
        p=slice.end;
    }
    return depth_bounds(bounds,key,p,cursor)==3;
}
uint32_t fc_wide_glow(uint32_t instance,const FcProjectedPoint *view) {
    int split=!!fc_get_u8(PC_SPLIT);
    if(wide.running || !wide.terrain_ready || !policy() || fc_get_u32(PC_PLAYER_COUNT)!=(unsigned)(1+split) ||
       wide.slice_count>=MAX_SLICES || !readable(instance,0x92) || !view)return 0;
    int x=view->x,y=view->y,z=view->z;
    int radius=(int16_t)fc_get_u16(instance+0x12),r=radius*16;
    if(z<1030 || radius<=0 || radius>z ||
       abs(y)*1024>64*r+((111*r)>>6)+240*z)return 0;
    /* 4572E5 doubles horizontal precision for local split projection. */
    int dx=split?abs(x)*512-(32*r+((3*r)>>3)+80*z):abs(x)*256-(16*r+((3*r)>>2)+80*z);
    if(dx<=0 || dx>(wide.margin*z)/(split?8:16))return 0;
    uint32_t flags=fc_get_u8(instance+0x8c),cap=fc_get_u8(instance+0x8e);
    if((flags&6)==4 || !glow_cap(cap))return 0; /* star producer is different */
    uint32_t source=fc_get_u32(FC_DRAW_CURSOR);
    if(source<wide.slices[wide.slice_count-1].end || (source-wide.old_base)%PACKET ||
       source-wide.old_base>FC_DRAW_CAPACITY*PACKET || !inside_depth_range(z-512,source))return 0;
    /* Leave space for every possible later source packet. */
    if(wide.aux_count+cap+FC_DRAW_CAPACITY-(wide.old_end-wide.old_begin)/PACKET>MAX_PACKETS)return 0;
    uint32_t phase=(flags&2)?((uint32_t)(int32_t)(int16_t)fc_get_u16(instance+0x90)<<8) |
        fc_get_u8(instance+0x8f):0;
    uint32_t lo=wide.base+wide.aux_count*PACKET;
    uint32_t primary=fc_get_u32(instance+0x78),secondary=fc_get_u32(instance+0x7c);
    FcProjectedPoint point=*view;
    uint8_t mask;
    if(!save_draw(GLOW))return 0;
    wide.running=1;wide.failed=0;wide.failure=NULL;
    fc_set_u32(FC_DRAW_CURSOR,lo);
    fc_project_points(&point,&mask,1);
    int px=point.x,py=point.y,pr=(radius*4096)/z;
    int extent=2*fc_projection_center(split);
    if(pr && (px+pr<=0 || px-pr>=extent) && px+pr>-wide.margin &&
       px-pr<extent+wide.margin && py+pr>0 && py-pr<1920)
        fc_draw_glow(FC_GLOW_FAN,&point,primary,secondary,cap,radius,512,phase);
    uint32_t cursor=fc_get_u32(FC_DRAW_CURSOR);
    restore_draw(GLOW);
    if(wide.failed || cursor<=lo || cursor>lo+cap*PACKET || (cursor-lo)%PACKET){
        wide.failed=0;return 0;
    }
    unsigned count=(cursor-lo)/PACKET,s=wide.slice_count++;
    wide.slices[s].begin=wide.slices[s].end=source;
    wide.slices[s].first=wide.aux_count;wide.slices[s].count=count;
    wide.aux_count+=count;wide.glows++;wide.glow_packets+=count;
    record_flash(&impact.extra,lo,cursor,instance,z);
    return lo;
}

/* 0040CA10 uses the stock minimum and span to decide which depths tie.
   Extra geometry at either edge must not move those boundaries. Otherwise
   an additive decal can switch sides of a surface inside the original view. */
static int depth_range(uint32_t base,unsigned count,int32_t *low,int32_t *high) {
    *low=INT32_MAX;*high=INT32_MIN;
    for(unsigned i=0;i<count;i++){
        int32_t key=(int32_t)fc_get_u32(base+PACKET*i);
        if(!key)continue;
        if(key<=-0x40000000 || key>=0x40000000)return 0;
        if(key<*low)*low=key;
        if(key>*high)*high=key;
    }
    return 1;
}
static int bucket(uint32_t base,unsigned count,uint32_t stock,unsigned stock_count,uint32_t *out) {
    int32_t low,high,first,last;
    if(!depth_range(stock,stock_count,&low,&high)||!depth_range(base,count,&first,&last))return 0;
    if(high<low){low=first;high=last;}
    int64_t span=high<low?0:(int64_t)high-low;
    if(span>INT32_MAX-1023)return 0;
    uint32_t q=(uint32_t)(span+1023)/1024;unsigned shift=1;
    while(q>1){q>>=1;shift++;}

    /* Expand the grid in whole buckets even when the new minimum is below
       the old one. The unsigned difference keeps the low bits for either
       sign. All distances fit in 32 bits under the bounds above. */
    uint32_t mask=(1u<<shift)-1;
    uint32_t origin=(uint32_t)first-(((uint32_t)first-(uint32_t)low)&mask);
    uint32_t top=last<first?0:(((uint32_t)last-origin)>>shift)+1;
    /* A wide view can exceed 1024 buckets. A stable radix pass costs
       space proportional to the packet limit even for sparse, far-away
       keys. Typical frames need just one pass. Keep zero keys last. */
    enum { BITS=11, BINS=1<<BITS };
    struct item {uint32_t packet,rank;};
    static struct item scratch[2][MAX_PACKETS];
    struct item *src=scratch[0],*dst=scratch[1];
    for(unsigned i=0;i<count;i++){
        uint32_t p=base+PACKET*i,key=fc_get_u32(p);
        src[i]=(struct item){p,key?((key-origin)>>shift)+1:0};
    }
    while(top){
        unsigned offsets[BINS]={0},next=0;
        for(unsigned i=0;i<count;i++)offsets[src[i].rank&(BINS-1)]++;
        for(unsigned b=BINS;b-->0;){
            unsigned n=offsets[b];offsets[b]=next;next+=n;
        }
        for(unsigned i=0;i<count;i++){
            unsigned b=src[i].rank&(BINS-1);
            dst[offsets[b]++]=(struct item){src[i].packet,src[i].rank>>BITS};
        }
        struct item *tmp=src;src=dst;dst=tmp;top>>=BITS;
    }
    uint32_t next=0;
    for(unsigned i=count;i-->0;){fc_set_u32(src[i].packet,next);next=src[i].packet;}
    *out=next;return 1;
}
/* Tag producer spans before bucketing scrambles traversal order. The
   opposing badge is produced between left-side ammo and health. All radio
   strips precede terrain. Reticles and screen effects are outside the spans. */
void fc_wide_hud_next(int side) {
    if(wide.running || fc_get_u32(PC_PHASE)!=FC_PHASE_PLAY || !fc_get_u8(PC_DISPLAY_RGB565) ||
       fc_get_u32(PC_PLAYER_COUNT)!=(fc_get_u8(PC_SPLIT)?2u:1u))return;
    unsigned n=wide.pending_count;
    uint32_t cursor=fc_get_u32(FC_DRAW_CURSOR);
    if(n>MAX_HUD_GROUPS)return;
    if(n && !wide.pending[n-1].end)wide.pending[n-1].end=cursor;
    if(side && wide.pending_count++<MAX_HUD_GROUPS)
        wide.pending[n]=(struct hud_group){cursor,0,side};
}
static void map_hud(unsigned n) {
    if(n>MAX_HUD_GROUPS)return;
    uint32_t previous=wide.old_base;
    for(unsigned i=0;i<n;i++){
        struct hud_group g=wide.pending[i];
        if(g.first<previous || g.end<g.first || g.end>wide.source_end ||
           (g.first-wide.old_base)%PACKET || (g.end-g.first)%PACKET)return;
        previous=g.end;
        /* Never re-label a replacement world packet, even when a model
           splice was an insertion and consumed no original packets. */
        for(unsigned j=0;j<wide.slice_count;j++)
            if(g.first<wide.slices[j].end && g.end>wide.slices[j].begin)return;
        uint32_t first=fc_wide_address(g.first),end=fc_wide_address(g.end);
        if(!first || !end || end-first!=g.end-g.first)return;
        wide.hud[i]=(struct hud_group){first,end,g.side};
    }
    wide.hud_count=n;
}
int fc_wide_hud_side(uint32_t va) {
    for(unsigned i=0;i<wide.hud_count;i++){
        const struct hud_group *g=&wide.hud[i];
        if(va<g->first)break;
        if(va<g->end)return g->side;
    }
    return 0;
}
/* Copy only the depth tags on the span that actually won the splice.
   A wide-only model may have emitted no original packets at all. */
static void merge_span(uint32_t dest,uint32_t source,unsigned count,int extra){
    if(!count)return;
    memcpy(fc_game_pointer(dest),fc_game_pointer(source),count*PACKET);
    if(impact.stock.base && (impact.stock.count || impact.extra.count || impact.has_units)){
        const struct fc_impact_pass *pass=extra?&impact.extra:&impact.stock;
        memcpy(impact.merged.face+(dest-impact.merged.base)/PACKET,
               pass->face+(source-pass->base)/PACKET,count*sizeof *pass->face);
        for(unsigned i=0;i<pass->count && impact.merged.count<FC_IMPACT_FLASHES;i++){
            struct fc_impact_flash flash=pass->flash[i];
            uint32_t off=flash.first-source;
            if(off>=count*PACKET || off/PACKET+flash.wedges>count)continue;
            flash.first=dest+off;
            impact.merged.flash[impact.merged.count++]=flash;
        }
    }
    const struct fc_occlusion_list *tags=extra?&wide.extra_occluders:&wide.stock_occluders;
    struct fc_occlusion_list *merged=&wide.merged_occluders;
    for(unsigned i=0;i<tags->count && merged->count<FC_OCCLUSION_FACES;i++){
        struct fc_occlusion_face face=tags->face[i];
        uint32_t off=face.packet-source;
        if(off>=count*PACKET || off%PACKET)continue;
        face.packet=dest+off;
        merged->face[merged->count++]=face;
    }
}
const struct fc_occlusion_list *fc_wide_occluders(int expanded){
    return expanded?&wide.merged_occluders:&wide.stock_occluders;
}
void fc_wide_capture(int full_width) {
    if(wide.running)return;
    unsigned groups=wide.pending_count;
    wide.pending_count=wide.hud_count=0;
    wide.sorted_ready=0;
    impact.merged.count=0;
    /* A fitted frame uses the original packet keys. This includes a tactical map
       with no terrain pass, where radio strips still join at the seam. */
    if((!wide.terrain_ready || !policy()) && groups && groups<=MAX_HUD_GROUPS){
        uint32_t first=fc_get_u32(FC_DRAW_RECORDS),prev=first,end=fc_get_u32(FC_DRAW_CURSOR);
        if(first<=end && end-first<=FC_DRAW_CAPACITY*PACKET){
            for(unsigned i=0;i<groups;i++){
                struct hud_group g=wide.pending[i];
                if(g.first<prev || g.end<g.first || g.end>end ||
                   (g.first-first)%PACKET || (g.end-g.first)%PACKET)break;
                wide.hud[i]=g;
                prev=g.end;
                if(i+1==groups)wide.hud_count=groups;
            }
        }
    }
    if(!wide.terrain_ready)return;
    wide.terrain_ready=0;
    uint32_t base=fc_get_u32(FC_DRAW_RECORDS),end=fc_get_u32(FC_DRAW_CURSOR);
    if(!policy() || full_width || base!=wide.old_base || wide.old_begin<base ||
       wide.old_end<wide.old_begin || end<wide.old_end || end-base>FC_DRAW_CAPACITY*PACKET ||
       (end-base)%PACKET || !readable(base,end-base))return;
    fit_margin_effects(end);
    unsigned count=0;uint32_t dest=wide.base+MERGE_OFF,source=base;
    for(unsigned i=0;i<wide.slice_count;i++){
        uint32_t begin=wide.slices[i].begin,finish=wide.slices[i].end;
        if(begin<source || finish<begin || finish>end){fail("overlapping GPU splice");return;}
        unsigned before=(begin-source)/PACKET,added=wide.slices[i].count;
        if(before+added>MAX_PACKETS-count){fail("merged GPU packet capacity");report_refusal();return;}
        merge_span(dest+count*PACKET,source,before,0);count+=before;
        merge_span(dest+count*PACKET,wide.base+wide.slices[i].first*PACKET,added,1);
        count+=added;source=finish;
    }
    unsigned after=(end-source)/PACKET;
    if(after>MAX_PACKETS-count){fail("merged GPU packet capacity");report_refusal();return;}
    merge_span(dest+count*PACKET,source,after,0);count+=after;
    if(!bucket(dest,count,base,(end-base)/PACKET,&wide.head)){fail("unsupported bucket key domain");report_refusal();return;}
    wide.merged_count=count;wide.source_end=end;wide.sorted_ready=1;wide.submitted++;
    map_hud(groups);
}
uint32_t fc_wide_head(uint32_t stock_head) {
    return wide.sorted_ready && policy()?wide.head:stock_head;
}
uint32_t fc_wide_address(uint32_t original) {
    if(!original || !wide.sorted_ready || !policy())return original;
    if(original<wide.old_base || original>wide.source_end)return original;
    int64_t offset=original-wide.old_base;
    for(unsigned i=0;i<wide.slice_count;i++){
        uint32_t begin=wide.slices[i].begin,end=wide.slices[i].end;
        if(original<begin || (original==begin && begin!=end))break;
        if(original<end)return 0;
        offset+=(int64_t)wide.slices[i].count*PACKET-(end-begin);
    }
    return wide.base+MERGE_OFF+(uint32_t)offset;
}
void fc_wide_close(void) {
#ifdef FC_DESKTOP_PLAYER
    fprintf(stderr,"wide validation checks=%u queries=%u\n",wide.validation_checks,0u);
#endif
#ifdef FC_CHECK_MODEL_RESTORE
    fprintf(stderr,"wide restore terrain=%u packets=%u rigid=%u parts=%u glow=%u region=%u"
                   " empty=%u rejected=%u\n",
            wide.restored[TERRAIN],wide.restored[PACKETS],wide.restored[RIGID_POSE],
            wide.restored[PARTS_POSE],wide.restored[GLOW],wide.restored[REGION],wide.empty,wide.rejected);
#endif
    fprintf(stderr,"wide totals frames=%u submitted=%u refused=%u models=%u model_packets=%u model_skips=%u"
        " articulated=%u models_with_effects=%u extra_packets=%u glows=%u glow_packets=%u\n",
        wide.frames,wide.submitted,wide.refused,wide.models,wide.model_packets,wide.model_skips,
        wide.articulated,wide.with_effects,wide.extra_packets,wide.glows,wide.glow_packets);
    if(wide.base)fc_game_clear_scratch();
    memset(&impact,0,sizeof impact);
    free(wide.saved_data);memset(&wide,0,sizeof wide);
}
