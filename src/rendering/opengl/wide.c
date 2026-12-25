/* Terrain, model and effect views. The stock producers, shared visibility,
   contacts, software arena and resource owners still execute unchanged.
   Auxiliary terrain has a private stack, table, basis, point scratch and arena.
   Terrain and eligible model packets replace their original ranges only
   in a separate, stably bucketed GPU list. */
#include "rendering/view/native_projection.h"
#include "rendering/effects/native_cloud.h"
#include "rendering/models/native_modelsvc.h"
#include "gameplay/actors/native_moving_platform.h"
#include "gameplay/missions/native_progression.h"
#include "gameplay/actors/actor_callbacks.h"
#include "rendering/effects/rewrite_cloud_layout.h"
#include "rendering/effects/rewrite_effect_layout.h"
#include "gameplay/actors/rewrite_component_layout.h"
#include "platform/rewrite_display_layout.h"
#include "rendering/models/rewrite_model_layout.h"
#include "gameplay/actors/rewrite_moving_platform_layout.h"
#include "gameplay/physics/rewrite_terrain_layout.h"
#include "rendering/view/rewrite_view_layout.h"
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
#include "win32hle.h"
#include "wide.h"
#include "rendering/scene.h"
#include "occlusion.h"
#include "rendering/impact_depth.h"

enum { DATA=0x486000, DATA_N=0x8e000, POINT_N=PC_TERRAIN_POINT_BYTES,
       PACKET=FC_DRAW_PACKET_BYTES, MAX_PACKETS=8192, ARENA_N=MAX_PACKETS*PACKET,
       BASIS_N=36, STACK_N=65536,
       TERRAIN_OFF=0, MERGE_OFF=ARENA_N, TABLE_OFF=2*ARENA_N,
       BASIS_OFF=TABLE_OFF+PC_VIEW_STRIDE, POINT_OFF=BASIS_OFF+BASIS_N,
       MODEL_OFF=POINT_OFF+POINT_N, MODEL_VERTEX_OFF=MODEL_OFF+128,
       MODEL_FLAG_OFF=MODEL_VERTEX_OFF+2048,
       STACK_OFF=(MODEL_FLAG_OFF+256+4095)&~4095,
       PRIVATE_N=(STACK_OFF+STACK_N+65535)&~65535 };

struct hud_group {uint32_t first,end;int side;};
struct view_splice {uint32_t begin,end,first,count;};
struct cloud_point {
    uint32_t cursor;
    int16_t x,y,depth;
    uint8_t size,command,blend,red,green,blue;
};
enum { MAX_SLICES=129 };
enum { MAX_HUD_GROUPS=7 }; /* radio, ammo, badge, health, radar, divider, PA */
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
    unsigned compact_draws,full_draws,compact_empty,compact_rejected;
#endif
    unsigned sections,extra_sections,frames,refused,submitted;
    struct fc_occlusion_list stock_occluders,extra_occluders,merged_occluders;
    int running,margin,failed,terrain_ready,sorted_ready;
    uint8_t *saved_data;
    const char *failure;
#ifdef FC_DESKTOP_PLAYER
    winport_read_cache reads;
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
void fc_wide_fragment_depth(uint32_t packet,uint32_t attachment,uint32_t points,unsigned corners){
    if(!impact.stock.base || !attachment || !points || wide.running ||
       (corners!=3 && corners!=4))return;
    uint32_t off=packet-impact.stock.base;
    if(off%PACKET || off/PACKET>=FC_IMPACT_PACKETS)return;
    struct fc_impact_face piece={.attachment=attachment};
    for(unsigned i=0;i<corners;i++){
        piece.depth[i]=(int16_t)MEM16(points+i*PC_POINT_BYTES+PC_POINT_Z);
        if(piece.depth[i]<=0)return;
    }
    impact.stock.face[off/PACKET]=piece;
}
static void record_flash(struct fc_impact_pass *pass,uint32_t first,uint32_t end,
                         uint32_t instance,int depth){
    if(!impact.stock.base || pass->count>=FC_IMPACT_FLASHES || first<pass->base ||
       end<=first || end-pass->base>FC_IMPACT_PACKETS*PACKET ||
       (first-pass->base)%PACKET || (end-first)%PACKET)return;
    struct fc_impact_flash flash={.first=first,.key=(int32_t)MEM32(first),
                                  .wedges=(end-first)/PACKET};
    if(instance && depth>0){
        int radius=(int16_t)MEM16(instance+PC_FX_WIDTH);
        uint32_t link=MEM32(instance+PC_FX_ATTACHMENT);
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

/* hle_call_guest currently saves only part of the flags/FPU model. Preserve
   the complete caller here, and keep auxiliary writes off its guest stack. */
struct machine {
    uint32_t r[17]; uint16_t segments[6],cw; int top;
    double st[8]; int64_t sti[8]; uint64_t mm[8]; xmm_t xm[8];
    void (*yield)(void);
#ifdef RECOMP_X87_RING
    double *stp; int64_t *stip;
#endif
};
static void save_machine(struct machine *s) {
    const uint32_t r[]={g_eax,g_ecx,g_edx,g_ebx,g_esp,g_esi,g_edi,g_ebp,
        g_flag_k,g_flag_a,g_flag_b,g_flag_cf,g_cur_func,g_alias_entry,
        g_mxcsr,g_fs_base,g_backedges};
    const uint16_t seg[]={g_seg_cs,g_seg_ds,g_seg_es,g_seg_fs,g_seg_gs,g_seg_ss};
    memcpy(s->r,r,sizeof r);memcpy(s->segments,seg,sizeof seg);
    s->top=g_fp_top;s->cw=g_fpu_cw;s->yield=recomp_yield_hook;
#ifdef RECOMP_X87_RING
    s->stp=g_stp;s->stip=g_sti64p;memcpy(s->st,g_stp,sizeof s->st);
#else
    memcpy(s->st,g_st,sizeof s->st);
#endif
    memcpy(s->sti,g_st_i64,sizeof s->sti);memcpy(s->mm,g_mm,sizeof s->mm);memcpy(s->xm,g_xmm,sizeof s->xm);
}
static void restore_machine(const struct machine *s) {
    g_eax=s->r[0];g_ecx=s->r[1];g_edx=s->r[2];g_ebx=s->r[3];g_esp=s->r[4];
    g_esi=s->r[5];g_edi=s->r[6];g_ebp=s->r[7];g_flag_k=s->r[8];
    g_flag_a=s->r[9];g_flag_b=s->r[10];g_flag_cf=s->r[11];g_cur_func=s->r[12];
    g_alias_entry=s->r[13];g_mxcsr=s->r[14];g_fs_base=s->r[15];g_backedges=s->r[16];
    g_seg_cs=s->segments[0];g_seg_ds=s->segments[1];g_seg_es=s->segments[2];
    g_seg_fs=s->segments[3];g_seg_gs=s->segments[4];g_seg_ss=s->segments[5];
    g_fp_top=s->top;g_fpu_cw=s->cw;recomp_yield_hook=s->yield;
#ifdef RECOMP_X87_RING
    g_stp=s->stp;g_sti64p=s->stip;memcpy(g_stp,s->st,sizeof s->st);
#else
    memcpy(g_st,s->st,sizeof s->st);
#endif
    memcpy(g_st_i64,s->sti,sizeof s->sti);memcpy(g_mm,s->mm,sizeof s->mm);memcpy(g_xmm,s->xm,sizeof s->xm);
}
static int readable(uint32_t va,uint32_t n) {
    if(!va || !n || n>4*1024*1024 || va>0x7f000000u-n)return 0;
#ifdef FC_DESKTOP_PLAYER
    return winport_readable(&wide.reads,hle_ptr(va),n);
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
    /* A high fixed reservation leaves normal low-address first-fit guest heap
       growth unchanged. Refuse rather than borrow source allocations. */
    for(uint32_t va=0x70000000u;va<0x7e000000u;va+=0x01000000u)
        if((wide.base=hle_vm_reserve(va,PRIVATE_N)))break;
    if(!wide.base){fail("private guest reservation unavailable");return 0;}
    wide.saved_data=malloc(DATA_N);
    if(!wide.saved_data){hle_vm_release(wide.base,PRIVATE_N);wide.base=0;fail("host snapshot allocation");return 0;}
    return 1;
}
int fc_wide_running(void){return wide.running;}
int fc_wide_margin(void){return wide.running?wide.margin:0;}
uint32_t fc_wide_horizontal(uint32_t value) {
    if(!wide.running)return value;
    /* Widen only the conservative horizontal bound; near and vertical source
       predicates still execute. Positive source magnitudes are expected. */
    if(value>INT32_MAX){fail("horizontal fixed-point overflow");return value;}
    unsigned center=fc_projection_center(MEM8(PC_SPLIT));
    return (uint32_t)((uint64_t)value*center/(center+(unsigned)wide.margin));
}
static int packet_room(unsigned count) {
    if(!wide.running)return 1;
    uint32_t p=MEM32(FC_DRAW_CURSOR),lo=wide.base+TERRAIN_OFF;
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
    int valid=MEM8(PC_SPLIT)?(margin==214 || margin==128):(margin==427 || margin==256);
    return valid && MEM32(PC_PHASE)==FC_PHASE_PLAY && MEM8(PC_DISPLAY_RGB565)?margin:0;
}
static int clamp(int x,int lo,int hi){return x<lo?lo:x>hi?hi:x;}

static int validate_grid(int z,int x,int *z_count,int *x_count) {
    uint32_t grid=MEM32(PC_TERRAIN_GRID),sections=MEM32(PC_TERRAIN_SECTIONS);
    if(!readable(grid,PC_TERRAIN_FIRST_CELL)){fail("grid header unreadable");return 0;}
    uint32_t w=MEM32(grid+PC_TERRAIN_WIDTH),h=MEM32(grid+PC_TERRAIN_HEIGHT);
    uint32_t declared=MEM32(grid);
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
        uint32_t cell=MEM32(grid+pc_terrain_cell_offset(row,col,w));
        uint32_t id=pc_terrain_section_offset(cell)/4;
        if(!id || id>declared){
            fail("runtime section ID outside declared count");
            if(wide.refused<8)fprintf(stderr,"wide grid cell z=%d x=%d id=%u declared=%u\n",col,row,id,declared);
            return 0;
        }
        if(sections>UINT32_MAX-4*id || !readable(sections+4*id,4) ||
           !readable(MEM32(sections+4*id),0x5d0)){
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
    _Static_assert(FC_VIEW_TILES+2<=8,"One bit per column, including both margins");
    uint8_t visited[FC_VIEW_TILES+2]={0};
    wide.sections=wide.extra_sections=0;
    for(unsigned window=0;window<5 && !wide.failed;window++){
        int window_z=clamp(z+offsets[window][0],0,z_count-FC_VIEW_TILES);
        int window_x=clamp(x+offsets[window][1],0,x_count-FC_VIEW_TILES);
        uint32_t args[]={(uint32_t)window_z,(uint32_t)window_x,table,basis};
        /* The preparer writes only the mask for an invisible tile.
           Start every window with an empty private table. */
        memset(hle_ptr(table),0,PC_VIEW_STRIDE);
        hle_call_guest(0x452a20,4,args);
        /* Keep the central pass first for its integer coordinates. Even an
           empty entry owns its cell when a later window overlaps it. */
        unsigned first_row=window_x-(x-1),first_column=window_z-(z-1);
        for(unsigned ix=0;ix<FC_VIEW_TILES;ix++){
            uint8_t *row=&visited[first_row+ix];
            for(unsigned iz=0;iz<FC_VIEW_TILES;iz++){
                uint32_t entry=table+pc_view_tile_offset(ix,iz);
                uint8_t bit=(uint8_t)(1u<<(first_column+iz));
                if(*row&bit){MEM32(entry)=0;continue;}
                *row|=bit;
                if(MEM32(entry)){
                    if(!readable(MEM32(entry+4),0x5d0)){fail("prepared section unreadable");return;}
                    wide.sections++;if(window)wide.extra_sections++;
                }
            }
        }
        hle_call_guest(0x453360,4,args);
    }
}
void fc_wide_terrain(void (*stock)(void)) {
    if(wide.running){stock();return;}
    uint32_t args[]={A32(0),A32(1),A32(2),A32(3)};
    uint32_t begin=MEM32(FC_DRAW_CURSOR),old_base=MEM32(FC_DRAW_RECORDS);
    stock(); /* Exactly the stock source call, including its returned machine. */
    uint32_t end=MEM32(FC_DRAW_CURSOR);
    wide.terrain_ready=wide.sorted_ready=0;wide.failure=NULL;wide.failed=0;
    wide.slice_count=wide.aux_count=wide.model_attempts=0;
    wide.point_count=0;
    wide.stock_occluders.count=wide.extra_occluders.count=wide.merged_occluders.count=0;
    begin_impacts(old_base);
    int margin=policy(),z_count=0,x_count=0;
#ifdef FC_DESKTOP_PLAYER
    wide.reads.count=0;
#endif
    if(!margin)return;
    if(begin<old_base || end<=begin || (begin-old_base)%PACKET || (end-begin)%PACKET ||
       end-old_base>5024*PACKET){fail("stock terrain arena range");report_refusal();return;}
    if(!readable(args[2],PC_VIEW_STRIDE)){fail("stock prepared table unreadable");report_refusal();return;}
    if(!readable(args[3],BASIS_N)){fail("stock terrain basis unreadable");report_refusal();return;}
    if(!readable(MEM32(PC_TERRAIN_POINTS),POINT_N)){fail("stock point scratch unreadable");report_refusal();return;}
    if(!validate_grid((int32_t)args[0],(int32_t)args[1],&z_count,&x_count)){report_refusal();return;}
    if(!allocate()){report_refusal();return;}
    impact.extra.base=wide.base;
    impact.merged.base=wide.base+MERGE_OFF;
    memset(impact.extra.face,0,sizeof impact.extra.face);
    struct machine saved;save_machine(&saved);
    memcpy(wide.saved_data,hle_ptr(DATA),DATA_N);
    memcpy(hle_ptr(wide.base+POINT_OFF),hle_ptr(MEM32(PC_TERRAIN_POINTS)),POINT_N);
    memcpy(hle_ptr(wide.base+BASIS_OFF),hle_ptr(args[3]),BASIS_N);
    memset(hle_ptr(wide.base+TERRAIN_OFF),0,ARENA_N);
    wide.running=1;wide.margin=margin;
    /* No auxiliary loop may hand the global guest machine to another thread
       while the temporary source .data snapshot is installed. */
    recomp_yield_hook=NULL;g_esp=wide.base+STACK_OFF+STACK_N-64;
    MEM32(FC_DRAW_CURSOR)=wide.base+TERRAIN_OFF;
    MEM32(PC_TERRAIN_POINTS)=wide.base+POINT_OFF;
    auxiliary((int32_t)args[0],(int32_t)args[1],z_count,x_count);
    uint32_t cursor=MEM32(FC_DRAW_CURSOR),lo=wide.base+TERRAIN_OFF;
    if(cursor<lo || cursor-lo>ARENA_N || (cursor-lo)%PACKET)fail("terrain output cursor");
    wide.terrain_count=wide.failed?0:(cursor-lo)/PACKET;
    memcpy(hle_ptr(DATA),wide.saved_data,DATA_N);
    restore_machine(&saved);wide.running=0;
    if(wide.failed || !wide.terrain_count){if(!wide.failed)fail("empty wider terrain");report_refusal();return;}
    wide.old_base=old_base;wide.old_begin=begin;wide.old_end=end;wide.terrain_ready=1;
    wide.aux_count=wide.terrain_count;
    wide.slices[0].begin=begin;wide.slices[0].end=end;
    wide.slices[0].first=0;wide.slices[0].count=wide.terrain_count;wide.slice_count=1;
    if(!(wide.frames++%500))fprintf(stderr,"wide terrain sections=%u extra=%u packets=%u stock=%u margin=%d restored=1\n",
        wide.sections,wide.extra_sections,wide.terrain_count,(end-begin)/PACKET,margin);
}

/* 00419d50 leaves the 3DHY and 3DMI payloads twelve bytes beyond their
   chunk headers. Check their actual byte lengths before walking the rig. */
static uint32_t payload(uint32_t address,uint32_t tag,unsigned limit) {
    if(address<12 || !readable(address-12,12) || MEM32(address-12)!=tag)return 0;
    uint32_t bytes=MEM32(address-8);
    if(bytes<=12 || bytes-12>limit || !readable(address,bytes-12))return 0;
    return bytes-12;
}
static int covered(uint8_t *used,unsigned first,unsigned count,unsigned limit) {
    if(first+count>limit)return 0;
    for(unsigned i=first;i<first+count;i++)if(used[i]++)return 0;
    return 1;
}
static int hierarchy(uint32_t resource,unsigned frame,unsigned nv,unsigned nn) {
    uint32_t parts=MEM32(resource+PC_MODEL_HIERARCHY),channels=MEM32(resource+PC_MODEL_POSE_CHANNELS);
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
        unsigned d=MEM8(row+PC_MODEL_SLOT),flags=MEM8(row+PC_MODEL_SELECTORS);
        if(!d || d>7 || d>depth+1 || fc_model_last_part(flags)!=(i+PC_MODEL_DESCRIPTOR_BYTES==bytes))return 0;
        depth=d;
        unsigned normal_count=MEM8(row+PC_MODEL_NORMAL_COUNT);
        unsigned point_count=MEM8(row+PC_MODEL_POINT_COUNT);
        if(!covered(normals,MEM8(row+PC_MODEL_NORMAL_START),normal_count,nn) ||
           !covered(vertices,MEM8(row+PC_MODEL_POINT_START),point_count,nv))return 0;
        written_n+=normal_count;written_v+=point_count;
        for(unsigned j=FC_MODEL_MOVE_X;j<=FC_MODEL_TURN_Z;j++){
            uint16_t field=MEM16(row+pc_model_component_offset(j));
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
           payload(normals,0x34444e4c,4)==4 && MEM32(normals-4)==1 &&
           payload(radii,0x3344524c,4)==4 && MEM32(radii-4)==1 && !MEM32(radii);
}
static int model_kind(uint32_t instance,uint32_t flags,unsigned *vertex_count,unsigned *capacity) {
    if(!readable(instance,INSTANCE_BYTES) || !readable(flags,4) || (MEM32(flags)&0x20))return 0;
    uint32_t resource=MEM32(instance+PC_SHAPE_MODEL);
    if(!readable(resource,RESOURCE_BYTES))return 0;
    unsigned current=MEM16(instance+PC_SHAPE_FRAME);
    if(current>4095 || current>=MEM16(resource+PC_MODEL_FEATURES))return 0;
    /* A rigid draw may use a smaller restore set. Use the same geometry
       decision as the producer before allowing that path. */
    FcModelGeometry geometry=fc_model_geometry_path(MEM32(resource+PC_MODEL_FEATURES));
    int model=geometry==FC_MODEL_RIGID?RIGID:ARTICULATED;
    /* Articulated meshes share frame zero geometry, bounds center and
       parameters. Only channels use the instance frame. Keep its radius. */
    unsigned frame=model==ARTICULATED?0:current;
    uint32_t vertices=MEM32(resource+PC_MODEL_VERTICES),normals=MEM32(resource+PC_MODEL_NORMALS);
    uint32_t slot=pc_model_frame_offset(frame);
    if(!readable(vertices,slot+4) || !readable(normals,slot+4) ||
       frame>=MEM32(vertices) || frame>=MEM32(normals))return 0;
    uint32_t vb=MEM32(vertices+slot),nb=MEM32(normals+slot);
    if(!readable(vb,4) || !readable(nb,4))return 0;
    uint32_t nv=MEM32(vb),nn=MEM32(nb);
    if(!nv || nv>256 || nn>256 || !readable(vb,4+8*nv) || !readable(nb,4+8*nn))return 0;
    if(model==ARTICULATED && !hierarchy(resource,current,nv,nn))return 0;
    *vertex_count=nv;
    uint32_t commands=MEM32(resource+PC_MODEL_LINKS),materials=MEM32(resource+PC_MODEL_MATERIALS);
    uint32_t params=MEM32(resource+PC_MODEL_RADII);
    if(!readable(commands,4) || !readable(params,slot+4) || frame>=MEM32(params) ||
       !readable(MEM32(resource+PC_MODEL_BOXES),16+16*frame))return 0;
    uint32_t n=MEM32(commands);
    if(!n || n>2048 || !readable(commands,4+MODEL_COMMAND_BYTES*n) || n>MAX_PACKETS-wide.aux_count)return 0;
    /* A mesh can interleave ordinary faces, reflections and effects. Each
       reflected polygon needs a second slot, even if the old camera culled
       it. Reserve the full output before touching the auxiliary arena. */
    uint32_t extents=MEM32(params+slot),limit=n;
    int empty_basis=!nn && model==RIGID && empty_reflection_basis(nb,extents);
    for(unsigned i=0;i<n;i++){
        uint32_t p=commands+4+MODEL_COMMAND_BYTES*i,word=MEM32(p);
        FcModelCommand command=fc_model_command(word);
        unsigned kind=command.shape;
        FcModelShade style=fc_model_shade(word);
        if(kind==FC_MODEL_SQUARE || kind==FC_MODEL_STRIP || kind==FC_MODEL_FAN){
            model|=EFFECTS;
            if(!readable(extents,4) || MEM32(extents)>256 ||
               !readable(extents,4+2*MEM32(extents)) || MEM8(p+4)>=nv)return 0;
            if(kind==FC_MODEL_FAN){
                /* Fans emit their own wedges and return no surface for
                   reflection. Even a flagged fan uses inline colours and
                   a wedge count, never a material offset or a second layer. */
                unsigned cap=word>>16;
                if(!fan_cap(cap) || MEM8(p+8)>=MEM32(extents))return 0;
                limit+=cap-1;
                if(limit>MAX_PACKETS-wide.aux_count)return 0;
                continue;
            }
            if(command.reflected || (style!=FC_MODEL_FLAT_MONO && style!=FC_MODEL_SPECIAL_RGB) ||
               MEM8(p+6)>=MEM32(extents) ||
               (kind==FC_MODEL_STRIP && (MEM8(p+5)>=nv || MEM8(p+7)>=MEM32(extents))))return 0;
        }else{
            if(kind!=FC_MODEL_TRIANGLE && kind!=FC_MODEL_QUAD)return 0;
            for(unsigned j=0;j<kind;j++)if(MEM8(p+4+j)>=nv)return 0;
        }
        uint32_t offset=word>>16;
        int textured=word&FC_MODEL_TEXTURED;
        if((word&7)!=(kind==FC_MODEL_TRIANGLE?3u:4u) || style>FC_MODEL_SPECIAL_RGB ||
           !readable(materials,offset+(textured?16:4)) ||
           (textured && !readable(MEM32(materials+offset+12),0x34)))return 0;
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
        for(unsigned j=0;j<normal_count;j++)if(MEM8(p+8+j)>=available)return 0;
    }
    if((model&REFLECTED) &&
       (!(model&RIGID) || !(MEM8(instance+PC_SHAPE_DRAW_FLAGS)&FC_MODEL_CAMERA) ||
        !readable(MEM32(PC_VIEW),12) ||
        !readable(MEM32(fc_draw_sheet_slot(REFLECTION_SHEET)),52)))return 0;
    if(capacity)*capacity=limit;
    return model;
}
/* The model draw is shared. Only tag a registered class 10 support or
   the standalone class 11 purchase sign. Its six quads and one triangle
   are shared across levels, with different resources and artwork. */
static int occlusion_model(uint32_t instance,uint32_t flags,unsigned *nv){
    if(!fc_scene_capturing() || instance<PC_ACTOR_MODEL)return OCC_OTHER;
    uint32_t actor=instance-PC_ACTOR_MODEL;
    if(flags!=actor+PC_ACTOR_FLAGS || !readable(actor,PC_ACTOR_MODEL+INSTANCE_BYTES))return OCC_OTHER;
    if(MEM8(actor+PC_ACTOR_CLASS)==FC_CLASS_MOVING_SUPPORT &&
       MEM32(actor+PC_ACTOR_METHOD)==pc_actor_callback(FC_ACTOR_MOVING_SUPPORT)){
        uint32_t count=MEM32(PC_PLATFORM_SUPPORT_COUNT);
        if(count>FC_PLATFORM_SUPPORTS)return OCC_OTHER;
        for(unsigned i=0;i<count;i++)
            if(MEM32(PC_PLATFORM_SUPPORT_LIST+PC_PLATFORM_SUPPORT_BYTES*i)==actor &&
               model_kind(instance,flags,nv,NULL)==RIGID)return OCC_DECK;
    }else if(MEM8(actor+PC_ACTOR_CLASS)==FC_CLASS_LINKED_MODEL &&
             MEM32(actor+PC_ACTOR_METHOD)==pc_actor_callback(FC_ACTOR_LINKED_MODEL) &&
             readable(actor,PC_LINKED_PARENT+4) && !MEM32(actor+PC_LINKED_PARENT) &&
             model_kind(instance,flags,nv,NULL)==RIGID && *nv==10){
        /* model_kind validated the complete command span and indices. */
        uint32_t commands=MEM32(MEM32(instance+PC_SHAPE_MODEL)+PC_MODEL_LINKS);
        if(MEM32(commands)!=7)return OCC_OTHER;
        for(unsigned i=0;i<7;i++)
            if(MEM16(commands+4+MODEL_COMMAND_BYTES*i)!=(i==6?0x03c3:0x04c4))return OCC_OTHER;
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
        unsigned code=MEM8(p+4),corners=code&7;
        if(MEM8(p+5)!=7 || (role==OCC_DECK?code!=0xa4:(code!=0xc4 && code!=0xc3)))continue;
        struct fc_occlusion_face face={.packet=p,.tag={.role=role,.height=height}};
        unsigned j=0;
        for(;j<corners;j++){
            uint32_t xy=MEM32(p+40+4*j);
            int depth=0;
            for(unsigned k=0;k<nv;k++){
                uint32_t v=points+8*k;
                if(MEM32(v)!=xy)continue;
                int z=(int16_t)MEM16(v+4);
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
    return (MEM8(packet+FC_DRAW_COMMAND)&0xf0)==FC_MODEL_TEXTURED;
}

static int same_face(uint32_t a,uint32_t b,unsigned corners){
    return MEM32(a)==MEM32(b) &&
           !memcmp(hle_ptr(a+FC_DRAW_XY),hle_ptr(b+FC_DRAW_XY),4*corners);
}

/* Preserve the entire stock stream as an ordered subsequence. A strip can
   already be present outside the old width, so match before testing X.
   Never split a reflection from its surface or reuse a stale blend byte. */
static int merge_reflections(uint32_t begin,uint32_t end,uint32_t lo,uint32_t cursor){
    if(end!=begin && !readable(begin,end-begin))return 0;
    int width=2*(int)fc_projection_center(MEM8(PC_SPLIT));
    for(uint32_t p=lo;p<cursor;){
        unsigned corners=MEM8(p+FC_DRAW_COMMAND)&7;
        if(corners!=3 && corners!=4)return 0;
        unsigned span=reflection_layer(p)?FACE_PAIR:PACKET;
        if(span==FACE_PAIR &&
           (cursor-p<span || reflection_layer(p+PACKET) ||
            (MEM8(p+PACKET+FC_DRAW_COMMAND)&7)!=corners ||
            !same_face(p,p+PACKET,corners)))return 0;
        unsigned matched=0;
        while(matched<span && matched<end-begin &&
              MEM8(begin+matched+FC_DRAW_COMMAND)==MEM8(p+matched+FC_DRAW_COMMAND) &&
              same_face(begin+matched,p+matched,corners))matched+=PACKET;
        if(matched==span){
            memcpy(hle_ptr(p),hle_ptr(begin),span);
            begin+=span;
            p+=span;
            continue;
        }
        if(matched)return 0;
        int left=1,right=1;
        for(unsigned j=0;j<corners;j++){
            int x=(int16_t)MEM16(fc_draw_x(p,j));
            if(x>=0)left=0;
            if(x<width)right=0;
        }
        if(!left && !right)return 0;
        if(span==FACE_PAIR)MEM8(p+FC_DRAW_BLEND)=1;
        p+=span;
    }
    return begin==end;
}

/* model_kind has already validated the frame, counts, command list and
   indices. A plain mesh may still reference mutable scratch. In that case
   a table reread during projection could select an entirely different
   producer. Keep the general snapshot for those draws. */
#ifdef FC_NATIVE_MODEL_PASS
static int stable_region(uint32_t p,uint32_t bytes) {
    return p>=DATA+DATA_N && p<wide.base && bytes<=wide.base-p;
}
static int isolated_rigid(uint32_t instance,uint32_t flags,unsigned vertices) {
    if(!stable_region(instance,INSTANCE_BYTES) || !stable_region(flags,4))return 0;
    uint32_t resource=MEM32(instance+PC_SHAPE_MODEL);
    if(!stable_region(resource,RESOURCE_BYTES))return 0;
    uint32_t slot=pc_model_frame_offset(MEM16(instance+PC_SHAPE_FRAME));
    uint32_t points=MEM32(resource+PC_MODEL_VERTICES);
    uint32_t normals=MEM32(resource+PC_MODEL_NORMALS);
    uint32_t commands=MEM32(resource+PC_MODEL_LINKS);
    if(!stable_region(points,slot+4) || !stable_region(normals,slot+4) ||
       !stable_region(commands,4))return 0;
    return stable_region(MEM32(points+slot),4+8*vertices) &&
           stable_region(commands,4+MODEL_COMMAND_BYTES*MEM32(commands));
}
#else
/* A host with arbitrary producers has no fixed set of model writes. */
static int isolated_rigid(uint32_t instance,uint32_t flags,unsigned vertices) {
    (void)instance;(void)flags;(void)vertices;
    return 0;
}
#endif

/* The native rigid path writes its pointers, reflection byte, one
   transform, one light and the packet cursor. The instance, projected
   points, clip bytes, packets and call stack already have private storage.
   Keep the same spans on save and restore, even for an empty or failed draw. */
struct rigid_state {
    uint8_t matrix[MODEL_TRANSFORMS-MODEL_VERTEX_BASE+PC_MATRIX_BYTES];
    uint8_t points[MODEL_LIGHT-MODEL_POINTS+12];
    uint8_t clip[4],cursor[4];
};
enum model_copy { SAVE_MODEL, RESTORE_MODEL };
static inline void model_bytes(enum model_copy action,void *saved,uint32_t address,size_t n) {
    if(action==SAVE_MODEL)memcpy(saved,hle_ptr(address),n);
    else memcpy(hle_ptr(address),saved,n);
}
static void model_globals(enum model_copy action,struct rigid_state *saved,int compact) {
    if(!compact){
        model_bytes(action,wide.saved_data,DATA,DATA_N);
        return;
    }
    model_bytes(action,saved->matrix,MODEL_VERTEX_BASE,sizeof saved->matrix);
    model_bytes(action,saved->points,MODEL_POINTS,sizeof saved->points);
    model_bytes(action,saved->clip,MODEL_CLIP,sizeof saved->clip);
    model_bytes(action,saved->cursor,FC_DRAW_CURSOR,sizeof saved->cursor);
#ifdef FC_CHECK_MODEL_RESTORE
    /* The test build retains an independent image. Detect a new global
       write even if the corresponding picture is unchanged. */
    if(action==SAVE_MODEL)memcpy(wide.saved_data,hle_ptr(DATA),DATA_N);
    else {
        const uint8_t *current=hle_ptr(DATA);
        if(memcmp(wide.saved_data,current,DATA_N)){
            size_t i=0;
            while(wide.saved_data[i]==current[i])i++;
            fprintf(stderr,"wide model changed global %08x\n",DATA+(unsigned)i);
            abort();
        }
    }
#endif
}

/* One projection, two clip masks. Articulated models may project the
   parts in any order. Never use points left by a previous model. */
static struct {
    uint8_t clip[256];
    unsigned captured;
} display_projection;

uint8_t *fc_wide_model_columns(uint32_t clips,unsigned count,unsigned *margin){
    if(!impact.model || wide.running || !wide.terrain_ready || !count)return NULL;
    uint32_t offset=clips-MEM32(MODEL_CLIP);
    if(offset>=sizeof display_projection.clip || count>sizeof display_projection.clip-offset)return NULL;
    *margin=wide.margin;
    display_projection.captured+=count;
    return display_projection.clip+offset;
}

/* The model path also draws scenery, particles and menu previews. Only
   a game unit's own model and flag block establish an eligible surface. */
static int unit_model(uint32_t instance,uint32_t flags){
    if(!impact.stock.base || instance<PC_ACTOR_MODEL)return 0;
    uint32_t actor=instance-PC_ACTOR_MODEL;
    if(flags!=actor+PC_ACTOR_FLAGS || !readable(actor,PC_ACTOR_MODEL+INSTANCE_BYTES))return 0;
    switch(MEM8(actor+PC_ACTOR_CLASS)){
    case FC_CLASS_PLAYER:case FC_CLASS_ANIMATED:case FC_CLASS_TURRET:
    case FC_CLASS_AIRCRAFT:case FC_CLASS_PLAYER_PROXY:case FC_CLASS_CARRIER:
    case FC_CLASS_SQUAD:case FC_CLASS_CAPTAIN:return 1;
    default:return 0;
    }
}
void fc_wide_model(void (*stock)(void)) {
    if(wide.running){stock();return;}
    uint32_t args[]={A32(0),A32(1),A32(2)},begin=MEM32(FC_DRAW_CURSOR);
    unsigned model=impact.model=++impact.next;
    impact.unit=unit_model(args[0],args[1]);
    display_projection.captured=0;
    stock(); /* Preserve the original result, flags and any source scheduling. */
    impact.model=0;
    uint32_t end=MEM32(FC_DRAW_CURSOR);
    unsigned nv=0;
    int role=occlusion_model(args[0],args[1],&nv);
    int32_t height=role?(int32_t)MEM32(args[0]+PC_SHAPE_ORIGIN+4):0;
    if(role)tag_faces(&wide.stock_occluders,begin,end,MEM32(MODEL_POINTS),nv,role,height);
    if(!wide.terrain_ready || !policy() || wide.model_attempts++>=128)return;
    if(begin<wide.old_end || end<begin || (begin-wide.old_base)%PACKET ||
       (end-begin)%PACKET || end-wide.old_base>5024*PACKET ||
       wide.slice_count>=MAX_SLICES){wide.model_skips++;return;}
    unsigned capacity=0;
    int kind=role?RIGID:model_kind(args[0],args[1],&nv,&capacity);
    if(!kind){wide.model_skips++;return;}
    /* A rejected bounding sphere has no pose. Only then do we need
       the full camera path. A projected model keeps its exact vertices,
       lighting, animation and normals. */
    int projected=(g_eax&255) && display_projection.captured==nv;
    if(projected){
        uint32_t codes=MEM32(MODEL_CLIP);
        if(!readable(codes,nv) || !readable(MEM32(MODEL_POINTS),8*nv)){wide.model_skips++;return;}
        if(!memcmp(hle_ptr(codes),display_projection.clip,nv))return;
    }else if(kind!=RIGID && (g_eax&255)){
        uint32_t codes=MEM32(MODEL_CLIP);
        if(!readable(codes,nv)){wide.model_skips++;return;}
        unsigned i=0;while(i<nv && (MEM8(codes+i)&0x41))i++;
        if(i==nv)return;
    }
    int compact=kind==RIGID && isolated_rigid(args[0],args[1],nv);
    struct rigid_state state;
    struct machine saved;save_machine(&saved);
    model_globals(SAVE_MODEL,&state,compact);
    uint32_t instance=wide.base+MODEL_OFF,flags=instance+INSTANCE_BYTES;
    memcpy(hle_ptr(instance),hle_ptr(args[0]),INSTANCE_BYTES);MEM32(flags)=MEM32(args[1]);
    uint32_t call[]={instance,flags,args[2]};
    wide.running=1;wide.failed=0;wide.failure=NULL;
    recomp_yield_hook=NULL;g_esp=wide.base+STACK_OFF+STACK_N-64;
    uint32_t first=wide.aux_count,lo=wide.base+first*PACKET;
    if(kind&REFLECTED)memset(hle_ptr(lo),0,capacity*PACKET);
    MEM32(FC_DRAW_CURSOR)=lo;
    MEM32(MODEL_CLIP)=wide.base+MODEL_FLAG_OFF;
    impact.model=model;
    if(projected){
        memcpy(hle_ptr(MEM32(MODEL_CLIP)),display_projection.clip,nv);
        call[1]=(MEM32(flags)>>25)&1;
        hle_call_guest(0x4284b0,3,call);
    }else{
        MEM32(MODEL_POINTS)=wide.base+MODEL_VERTEX_OFF;
        hle_call_guest(0x4280a0,3,call);
    }
    impact.model=0;
    uint32_t cursor=MEM32(FC_DRAW_CURSOR);
    if(cursor<lo || cursor>wide.base+ARENA_N || (cursor-lo)%PACKET)fail("model packet cursor");
    unsigned count=wide.failed?0:(cursor-lo)/PACKET;
    model_globals(RESTORE_MODEL,&state,compact);
    restore_machine(&saved);wide.running=0;
#ifdef FC_CHECK_MODEL_RESTORE
    if(compact){
        wide.compact_draws++;
        if(wide.failed)wide.compact_rejected++;
        else if(!count)wide.compact_empty++;
    }else wide.full_draws++;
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
    if(!count)return;
    if(role)tag_faces(&wide.extra_occluders,lo,cursor,
                      projected?MEM32(MODEL_POINTS):wide.base+MODEL_VERTEX_OFF,nv,role,height);
    if(kind&ARTICULATED)wide.articulated++;
    if(kind&EFFECTS)wide.with_effects++;
    if(kind!=RIGID)wide.extra_packets+=count-original;
    unsigned s=wide.slice_count++;
    wide.slices[s].begin=begin;wide.slices[s].end=end;
    wide.slices[s].first=first;wide.slices[s].count=count;
    wide.aux_count+=count;wide.models++;wide.model_packets+=count;
}

/* 0042aa70 has already transformed this cell. Keep its stock rejection:
   only the private camera needs the square, and simulation may recycle
   the cell before the draw list is consumed. In split play the PC still
   accepts 1280..2559, including all of the extra right margin. */
void fc_wide_cloud(uint32_t cloud,uint32_t cell,uint32_t projected,uint8_t flag) {
    if(wide.running || !wide.terrain_ready || !wide.slice_count || wide.point_count>=FC_CLOUD_LIMIT ||
       policy()!=wide.margin || !readable(projected,6))return;
    int split=!!MEM8(PC_SPLIT);
    int x=(int16_t)MEM16(projected),y=MEM16(projected+2),z=(int16_t)MEM16(projected+4);
    /* projectpoints leaves X/Y in camera space at or behind its near plane. */
    if(MEM32(PC_PLAYER_COUNT)!=1u+split || (uint16_t)x<FC_PROJECT_WIDTH ||
       y>=FC_PROJECT_HEIGHT || z<=FC_PROJECT_LIST_NEAR)return;
    /* Kind 5 packs whole source pixels. Round negative quarters down,
       then test the rectangle, including a partially visible left edge. */
    int px=(int32_t)fc_asr32((uint32_t)x,2);
    int right=2*(int)fc_projection_center(split)+wide.margin;
    if(px*4>=right || (px+FC_CLOUD_SIZE_MAX)*4<=-wide.margin ||
       !readable(cell,PC_CELL_BYTES) || !readable(cloud,PC_CLOUD_DRAW+1))return;
    int size=fc_cloud_size(MEM16(cell+PC_CELL_AGE_SIZE));
    if((px+size)*4<=-wide.margin)return;

    uint32_t cursor=MEM32(FC_DRAW_CURSOR);
    unsigned n=wide.point_count;
    if(!n)wide.point_slot=wide.slice_count;
    if(wide.point_slot!=wide.slice_count ||
       cursor<(n?wide.points[n-1].cursor:wide.slices[wide.point_slot-1].end) ||
       cursor-wide.old_base>5024*PACKET || (cursor-wide.old_base)%PACKET)return;
    wide.points[n]=(struct cloud_point){cursor,px,y/4,z-256,size,0x35|(flag&8),
        fc_cloud_blend(MEM8(cloud+PC_CLOUD_DRAW)),MEM8(cell+PC_CELL_RED),
        MEM8(cell+PC_CELL_GREEN),MEM8(cell+PC_CELL_BLUE)};
    wide.point_count=n+1;
}

/* Cloud draws precede glow draws. Reserve no packets or splices until the
   other producers finish, so a busy frame keeps all its existing geometry.
   Consecutive misses at a single stock cursor share one insertion. */
static void insert_clouds(uint32_t end) {
    unsigned n=wide.point_count,at=wide.point_slot;
    if(!n)return;
    uint32_t limit=at<wide.slice_count?wide.slices[at].begin:end;
    if(wide.points[n-1].cursor>limit)return;
    unsigned groups=1;
    for(unsigned i=1;i<n;i++)groups+=wide.points[i].cursor!=wide.points[i-1].cursor;
    unsigned retained=(end-wide.old_base)/PACKET;
    for(unsigned i=0;i<wide.slice_count;i++)
        retained-=(wide.slices[i].end-wide.slices[i].begin)/PACKET;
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
        memset(hle_ptr(dest),0,PACKET);
        MEM32(dest)=p.depth;
        MEM8(dest+FC_DRAW_COMMAND)=p.command;MEM8(dest+FC_DRAW_BLEND)=p.blend;
        MEM8(dest+FC_DRAW_COLOUR+1)=p.red;MEM8(dest+FC_DRAW_COLOUR+2)=p.green;
        MEM8(dest+FC_DRAW_COLOUR+3)=p.blue;
        MEM16(fc_draw_x(dest,0))=p.x;MEM16(fc_draw_y(dest,0))=p.y;
        MEM16(fc_draw_x(dest,1))=p.size;MEM16(fc_draw_y(dest,1))=p.size;
    }
}

/* Only the late glow pass (0042de42), after the original owner, lifetime,
   distance and view transforms. The 00457200 result was 0. Keep its Y
   bound and add just the new horizontal margin to its X bound. Never run
   the effect traversal or change stock visibility / the source arena. */
static unsigned depth_bounds(unsigned bounds,int32_t key,uint32_t begin,uint32_t end) {
    for(uint32_t p=begin;p<end;p+=PACKET){
        int32_t k=(int32_t)MEM32(p);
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
uint32_t fc_wide_glow(uint32_t instance,uint32_t view) {
    int split=!!MEM8(PC_SPLIT);
    if(wide.running || !wide.terrain_ready || !policy() || MEM32(PC_PLAYER_COUNT)!=(unsigned)(1+split) ||
       wide.slice_count>=MAX_SLICES || !readable(instance,0x92) || !readable(view,6))return 0;
    int x=(int16_t)MEM16(view),y=(int16_t)MEM16(view+2),z=(int16_t)MEM16(view+4);
    int radius=(int16_t)MEM16(instance+0x12),r=radius*16;
    if(z<1030 || radius<=0 || radius>z ||
       abs(y)*1024>64*r+((111*r)>>6)+240*z)return 0;
    /* 4572E5 doubles horizontal precision for local split projection. */
    int dx=split?abs(x)*512-(32*r+((3*r)>>3)+80*z):abs(x)*256-(16*r+((3*r)>>2)+80*z);
    if(dx<=0 || dx>(wide.margin*z)/(split?8:16))return 0;
    uint32_t flags=MEM8(instance+0x8c),cap=MEM8(instance+0x8e);
    if((flags&6)==4 || !glow_cap(cap))return 0; /* star producer is different */
    uint32_t source=MEM32(FC_DRAW_CURSOR);
    if(source<wide.slices[wide.slice_count-1].end || (source-wide.old_base)%PACKET ||
       source-wide.old_base>5024*PACKET || !inside_depth_range(z-512,source))return 0;
    /* Leave space for every possible later source packet. */
    if(wide.aux_count+cap+5024-(wide.old_end-wide.old_begin)/PACKET>MAX_PACKETS)return 0;
    uint32_t phase=(flags&2)?((uint32_t)(int32_t)(int16_t)MEM16(instance+0x90)<<8) |
        MEM8(instance+0x8f):0;
    uint32_t point=wide.base+MODEL_OFF,lo=wide.base+wide.aux_count*PACKET;
    uint32_t project[]={point,point+8,1};
    uint32_t fan[]={point,MEM32(instance+0x78),MEM32(instance+0x7c),cap,(uint32_t)radius,512,phase};
    memcpy(hle_ptr(point),hle_ptr(view),6);
    struct machine saved;save_machine(&saved);
    /* Both pinned leaves write only the local arguments, projected point,
       flag, private arena and cursor. All other state remains untouched. */
    wide.running=1;wide.failed=0;wide.failure=NULL;
    recomp_yield_hook=NULL;g_esp=wide.base+STACK_OFF+STACK_N-64;
    MEM32(FC_DRAW_CURSOR)=lo;
    hle_call_guest(0x457340,3,project);
    int px=(int16_t)MEM16(point),py=(int16_t)MEM16(point+2),pr=(radius*4096)/z;
    int extent=2*fc_projection_center(split);
    if(pr && (px+pr<=0 || px-pr>=extent) && px+pr>-wide.margin &&
       px-pr<extent+wide.margin && py+pr>0 && py-pr<1920)
        hle_call_guest(0x4271c0,7,fan);
    uint32_t cursor=MEM32(FC_DRAW_CURSOR);
    MEM32(FC_DRAW_CURSOR)=source;restore_machine(&saved);wide.running=0;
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
        int32_t key=(int32_t)MEM32(base+PACKET*i);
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
        uint32_t p=base+PACKET*i,key=MEM32(p);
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
    for(unsigned i=count;i-->0;){MEM32(src[i].packet)=next;next=src[i].packet;}
    *out=next;return 1;
}
/* Tag producer spans before bucketing scrambles traversal order. The
   opposing badge is produced between left-side ammo and health. All radio
   strips precede terrain. Reticles and screen effects are outside the spans. */
void fc_wide_hud_next(int side) {
    if(wide.running || MEM32(PC_PHASE)!=FC_PHASE_PLAY || !MEM8(PC_DISPLAY_RGB565) ||
       MEM32(PC_PLAYER_COUNT)!=(MEM8(PC_SPLIT)?2u:1u))return;
    unsigned n=wide.pending_count;
    uint32_t cursor=MEM32(FC_DRAW_CURSOR);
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
    memcpy(hle_ptr(dest),hle_ptr(source),count*PACKET);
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
void fc_wide_capture(void) {
    if(wide.running)return;
    unsigned groups=wide.pending_count;
    wide.pending_count=wide.hud_count=0;
    wide.sorted_ready=0;
    impact.merged.count=0;
    /* A fitted frame uses guest addresses. This includes a tactical map
       with no terrain pass, where radio strips still join at the seam. */
    if((!wide.terrain_ready || !policy()) && groups && groups<=MAX_HUD_GROUPS){
        uint32_t first=MEM32(FC_DRAW_RECORDS),prev=first,end=MEM32(FC_DRAW_CURSOR);
        if(first<=end && end-first<=5024*PACKET){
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
    uint32_t base=MEM32(FC_DRAW_RECORDS),end=MEM32(FC_DRAW_CURSOR);
    if(!policy() || A32(0) || base!=wide.old_base || wide.old_begin<base ||
       wide.old_end<wide.old_begin || end<wide.old_end || end-base>5024*PACKET ||
       (end-base)%PACKET || !readable(base,end-base))return;
    insert_clouds(end);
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
    fprintf(stderr,"wide validation checks=%u queries=%u\n",wide.reads.checks,wide.reads.queries);
#endif
#ifdef FC_CHECK_MODEL_RESTORE
    fprintf(stderr,"wide model verification compact=%u full=%u empty=%u rejected=%u bytes=%zu\n",
        wide.compact_draws,wide.full_draws,wide.compact_empty,wide.compact_rejected,sizeof(struct rigid_state));
#endif
    fprintf(stderr,"wide totals frames=%u submitted=%u refused=%u models=%u model_packets=%u model_skips=%u"
        " articulated=%u models_with_effects=%u extra_packets=%u glows=%u glow_packets=%u\n",
        wide.frames,wide.submitted,wide.refused,wide.models,wide.model_packets,wide.model_skips,
        wide.articulated,wide.with_effects,wide.extra_packets,wide.glows,wide.glow_packets);
    if(wide.base)hle_vm_release(wide.base,PRIVATE_N);
    memset(&impact,0,sizeof impact);
    free(wide.saved_data);memset(&wide,0,sizeof wide);
}
