/* Windows PC actor shadows. Observe the source terrain stencils and the
   already-admitted model fan, then bind its footprint to the HD terrain
   triangles. The stock emitter, sorting, lighting and software draw stay
   intact. No per-pixel search of the full scene. */
#include "platform/rewrite_display_layout.h"
#include "gameplay/missions/native_progression.h"
#include "gameplay/rewrite_session_layout.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "platform/records.h"
#include "wide.h"
#include "rendering/scene.h"
#include "rendering/rewrite_draw_layout.h"
#include "rendering/view/rewrite_view_layout.h"
#include "rendering/effects/rewrite_sprite_layout.h"
#include "rendering/effects/rewrite_ribbon_layout.h"
#include "rendering/effects/native_ribbon.h"
#include "rendering/effects/native_sprites.h"
#include "rendering/effects/native_effectsvc.h"
#include "shadow.h"
#include "local_lights.h"
#include "occlusion.h"

enum { PACKET=FC_DRAW_PACKET_BYTES, TILE=8192, SAMPLES=17*17*3, MAX_FACES=4096 };
typedef struct fc_terrain_corner point;
typedef struct fc_terrain_polygon face;
typedef struct {uint32_t start;unsigned count;int failed;face faces[MAX_FACES];} terrain;
typedef struct {
    uint32_t node,color,packet;
    struct fc_light_position center;
    int radius;
} flame_sprite;
typedef struct {
    uint32_t first;
    float x,y,z,rx,rz,inverse[4],strength;
#ifdef FC_SHADOW_TRACE
    int floor;
#endif
} caster;
static struct {
    int active;
    unsigned n;
    caster casters[FC_SHADOW_MAX];
    struct fc_light_pass lights;
    struct fc_fire_pass fire;
    struct fc_light_queue weapons;
    unsigned sprites,tips;
    struct {uint32_t node,packet;} tip[FC_FIRE_LIMIT];
    flame_sprite visible[PC_SPRITE_CAPACITY];
    terrain stock,expanded,*current;
    uint32_t z,x,table,points,heights;
    int origin_x,origin_z;
} capture;

/* A stock 5x5 window starts a new frame. All auxiliary windows contribute
   to one separate contiguous list in the same order as the wide merge. */
void fc_shadow_begin(uint32_t z,uint32_t x,uint32_t table){
    int auxiliary=fc_wide_running();
    if(!auxiliary){
        /* Each local camera consumes these tags before the next stock
           terrain call resets them, even though they reuse the same arena. */
        capture.active=fc_scene_capturing() && fc_get_u32(PC_PHASE)==FC_PHASE_PLAY;
        capture.n=0;
        capture.lights.count=capture.fire.count=capture.tips=0;
        capture.weapons.shots.count=capture.weapons.count=0;
        capture.sprites=0;
        capture.stock.count=capture.expanded.count=0;
        capture.stock.failed=capture.expanded.failed=0;
    }
    if(!capture.active)return;
    capture.current=auxiliary?&capture.expanded:&capture.stock;
    capture.z=z;capture.x=x;
    capture.table=table;
    capture.points=0;
    if(capture.z>511 || capture.x>511)capture.current->failed=1;
}
/* Effect draws follow terrain for each camera. Never advance an effect
   or carry its lifetime or position into another frame. */
void fc_light_emit(enum fc_light_kind kind,struct fc_light_position position,
                   int radius,uint32_t color){
    if(!capture.active)return;
    if(kind==FC_LIGHT_LASER || kind==FC_LIGHT_ELECTRIC)
        fc_light_collect(&capture.weapons,kind,position,color);
    else fc_light_record(&capture.lights,kind,position,radius,color);
}
/* trail_packets has already admitted a live tip to the original PC
   draw list. Measure the wreck's plume only in world coordinates. */
void fc_light_trail(uint32_t owner,struct fc_light_position tip,uint32_t color,uint32_t first){
    if(!capture.active || (fc_get_u16(owner+PC_FX_POLICY)&RIBBON_LOCAL_POLICY))return;
    int rise=0;
    uint32_t def=fc_get_u32(owner+PC_FX_DEFINITION);
    if(def && !(fc_get_u8(owner+PC_FX_MODE)&FC_FX_MODE_BANK) &&
       fc_get_u8(def+PC_FX_DEF_ID)==FC_LIGHT_BURNING_DEBRIS){
        /* Only the two accepted halves of a live debris tip can share
           the first leaf's fade. A rejected second half rewinds the cursor. */
        uint32_t leaf=fc_get_u32(owner+PC_RIBBON_FIRST_LEAF);
        unsigned flags=fc_get_u16(owner+PC_RIBBON_FLAGS);
        if(first && leaf && (flags&FC_RIBBON_SPRITES) && (flags&FC_RIBBON_SPLIT) &&
           fc_get_u32(FC_DRAW_CURSOR)-first==2*PACKET && capture.tips<FC_FIRE_LIMIT){
            capture.tip[capture.tips].node=fc_get_u32(leaf+PC_LEAF_SPRITE);
            capture.tip[capture.tips++].packet=first;
        }
        /* Stop at the same marker as trail_points. */
        for(uint32_t leaf=fc_get_u32(owner+PC_RIBBON_FIRST_LEAF);leaf;leaf=fc_get_u32(leaf+PC_LEAF_NEXT)){
            if(fc_get_u8(leaf+PC_LEAF_FLAGS)&FC_LEAF_MARKED)break;
            rise=fc_light_plume_rise(rise,tip.y,(int32_t)fc_get_u32(leaf+PC_LEAF_Y));
            if(rise==FC_LIGHT_PLUME_LIMIT)break;
        }
    }
    fc_light_record(&capture.lights,FC_LIGHT_TRAIL,tip,rise,color);
}
/* The same artwork also draws smoke, sparks and other effects. Remember
   only admitted additive billboards and join them to their live owners
   after all trail tips have been collected for this camera. */
void fc_light_sprite(uint32_t node,uint32_t row,uint32_t column){
    if(!capture.active || capture.sprites==PC_SPRITE_CAPACITY ||
       !fc_sprite_animated((int16_t)fc_get_u16(node+PC_SPRITE_KEY)))return;
    uint32_t color=fc_get_u32(node+PC_SPRITE_FLAGS)&0xffffff00u;
    if(!(color&0xf8f8f800u))return;
    flame_sprite *s=&capture.visible[capture.sprites++];
    s->node=node;
    /* sprite_billboard reserved the draw immediately before this callback. */
    uint32_t end=fc_get_u32(FC_DRAW_CURSOR);
    s->packet=end>PACKET?end-PACKET:0;
    s->color=color;
    s->center.x=(int32_t)((row<<FC_SPRITE_CELL_SHIFT)+(int16_t)fc_get_u16(node+PC_SPRITE_X)*16);
    s->center.y=(int16_t)fc_get_u16(node+PC_SPRITE_Y)*16;
    s->center.z=(int32_t)((column<<FC_SPRITE_CELL_SHIFT)+(int16_t)fc_get_u16(node+PC_SPRITE_Z)*16);
    s->radius=(int16_t)fc_get_u16(node+PC_SPRITE_WIDTH)*8;
}
static void visible_flame(uint32_t node,enum fc_light_kind kind,int emit){
    if(!node)return;
    for(unsigned i=0;i<capture.sprites;i++){
        const flame_sprite *s=capture.visible+i;
        if(s->node==node){
            if(emit)fc_light_record(&capture.lights,kind,s->center,s->radius,s->color);
            if(s->packet && s->radius>0 && capture.fire.count<FC_FIRE_LIMIT){
                uint32_t tip=0;
                for(unsigned j=0;j<capture.tips;j++)if(capture.tip[j].node==node)tip=capture.tip[j].packet;
                capture.fire.sprites[capture.fire.count++]=(struct fc_fire_sprite){
                    s->packet,tip,s->center.x,s->center.y,s->center.z,s->radius};
            }
            return;
        }
    }
}
static void fire_lights(void){
    /* PC effect definitions, independent of the mission's texture order.
       The injury chain interleaves two burning layers with dark smoke. */
    enum { BURN_FIRST=191, BURN_SECOND=192 };
    for(uint32_t owner=fc_get_u32(pc_fx_bucket(FC_BUCKET_SPRITE));owner;owner=fc_get_u32(owner+PC_FX_NEXT)){
        if(fc_get_u8(owner+PC_FX_FLAGS)&FC_FX_DEFER)continue;
        uint32_t def=fc_get_u32(owner+PC_FX_DEFINITION);
        if(!def || (fc_get_u8(owner+PC_FX_MODE)&FC_FX_MODE_BANK))continue;
        unsigned id=fc_get_u8(def+PC_FX_DEF_ID);
        if(id==BURN_FIRST || id==BURN_SECOND)
            visible_flame(fc_get_u32(owner+PC_FX_AUXILIARY),FC_LIGHT_BURN,1);
    }
    for(uint32_t owner=fc_get_u32(pc_fx_bucket(FC_BUCKET_RIBBON));owner;owner=fc_get_u32(owner+PC_FX_NEXT)){
        if(fc_get_u8(owner+PC_FX_FLAGS)&FC_FX_DEFER)continue;
        uint32_t def=fc_get_u32(owner+PC_FX_DEFINITION);
        unsigned flags=fc_get_u16(owner+PC_RIBBON_FLAGS);
        if(!def || !(flags&FC_RIBBON_SPRITES) || (fc_get_u16(owner+PC_FX_POLICY)&RIBBON_LOCAL_POLICY))continue;
        unsigned id=fc_get_u8(def+PC_FX_DEF_ID);
        int second_bank=fc_get_u8(owner+PC_FX_MODE)&FC_FX_MODE_BANK;
        int emit=fc_light_flame_leaves(id,second_bank,flags&FC_RIBBON_NO_EMISSION);
        /* A wreck's visible leaves can cross a ramp while the tip still
           owns the light. Keep that existing choice of source. */
        if(!emit && (second_bank || id!=FC_LIGHT_BURNING_DEBRIS))continue;
        for(uint32_t leaf=fc_get_u32(owner+PC_RIBBON_FIRST_LEAF);leaf;leaf=fc_get_u32(leaf+PC_LEAF_NEXT))
            visible_flame(fc_get_u32(leaf+PC_LEAF_SPRITE),FC_LIGHT_FLAME,emit);
    }
}
const struct fc_light_pass *fc_lights_prepare(void){
    if(!capture.active)return NULL;
    fc_light_pulses(&capture.lights,&capture.weapons);
    if(capture.sprites){
        fire_lights();
        capture.sprites=0;
    }
    fc_light_arcs(&capture.lights,&capture.weapons);
    if(!capture.lights.count)return NULL;
    uint32_t camera=fc_get_u32(PC_VIEW);
    if(!camera)return NULL;
    uint32_t eye=camera+PC_VIEW_EYE;
    capture.lights.eye=(struct fc_light_position){
        (int32_t)fc_get_u32(eye),(int32_t)fc_get_u32(eye+4),(int32_t)fc_get_u32(eye+8)
    };
    /* A rotation's inverse is its transpose. Keep the original display
       basis, never the temporary transform of the last model drawn. */
    for(unsigned i=0;i<3;i++)for(unsigned j=0;j<3;j++)
        capture.lights.basis[i][j]=(int32_t)fc_get_u32(camera+PC_VIEW_MATRIX+i*12+j*4)/65536.f;
    return &capture.lights;
}
const struct fc_fire_pass *fc_fire_prepare(int expanded){
    if(!capture.active || !capture.fire.count)return NULL;
    if(!expanded)return &capture.fire;
    static struct fc_fire_pass wide;
    wide.count=capture.fire.count;
    for(unsigned i=0;i<wide.count;i++){
        struct fc_fire_sprite *s=wide.sprites+i;
        *s=capture.fire.sprites[i];
        s->packet=fc_wide_address(s->packet);
        if(s->tip)s->tip=fc_wide_address(s->tip);
    }
    return &wide;
}
void fc_shadow_section(uint32_t samples,uint32_t points,uint32_t origin){
    if(!capture.active)return;
    uint32_t offset=origin-capture.table-8;
    if(offset%20 || offset>=500){capture.current->failed=1;return;}
    unsigned section=offset/20;
    capture.origin_x=(int)(capture.x+section/5)*16;
    capture.origin_z=(int)(capture.z+section%5)*16;
    capture.points=points;
    capture.heights=samples+12;
}
void fc_shadow_face(uint32_t packet,uint32_t a,uint32_t b,uint32_t c,uint32_t d){
    if(!capture.active)return;
    terrain *t=capture.current;
    if(t->failed)return;
    if(!t->count)t->start=packet;
    if(!capture.points || t->count>=MAX_FACES || packet!=t->start+t->count*PACKET){t->failed=1;return;}
    face *f=t->faces+t->count++;
    f->count=a==d?3:4;
    uint32_t points[]={a,b,c,d};
    for(unsigned j=0;j<f->count;j++){
        uint32_t offset=points[j]-capture.points;
        if(offset%8 || offset>=8*SAMPLES){t->failed=1;return;}
        unsigned index=offset/8;
        int height=(int8_t)fc_get_u8(capture.heights+index);
        int depth=(int16_t)fc_get_u16(points[j]+4);
        if(height==-128 || depth<=0){f->count=0;return;}
        f->p[j]=(point){(capture.origin_x+(int)(index/51))*TILE,height*256,
                        (capture.origin_z+(int)(index/3%17))*TILE,depth};
    }
}

/* The fan has passed projection. Reuse its original world points and
   support height without issuing another terrain query or actor callback. */
void fc_shadow_cast(uint32_t model,const uint32_t world[5][3],
                    uint32_t floor,uint32_t support,uint32_t intensity){
    (void)floor;
    if(!capture.active || !intensity || intensity>97 || capture.n==FC_SHADOW_MAX || fc_wide_running())return;
    /* The support query can identify a moving object. The object mesh
       is not in this section stencil, so retain its original fan. */
    if(support)return;
    float x=(int32_t)world[4][0],z=(int32_t)world[4][2];
    float ax=(int32_t)world[0][0]-x,az=(int32_t)world[0][2]-z;
    float bx=(int32_t)world[1][0]-x,bz=(int32_t)world[1][2]-z;
    float det=ax*bz-az*bx;
    if(fabsf(det)<1024 || fabsf(ax)+fabsf(bx)>4*TILE || fabsf(az)+fabsf(bz)>4*TILE)return;
    caster *s=capture.casters+capture.n++;
    s->first=fc_get_u32(FC_DRAW_CURSOR);
    s->x=x;s->z=z;s->y=(int32_t)fc_get_u32(model+0x2c);
#ifdef FC_SHADOW_TRACE
    s->floor=(int32_t)floor;
#endif
    s->rx=fabsf(ax)+fabsf(bx);s->rz=fabsf(az)+fabsf(bz);
    s->inverse[0]=bz/det;s->inverse[1]=-bx/det;
    s->inverse[2]=-az/det;s->inverse[3]=ax/det;
    /* Retain the selected backend's base. Fade each fragment by the
       height to its own surface, not by the caster center's sample. */
    s->strength=(int32_t)fc_get_u32(PC_DISPLAY_RENDERER)>0?96.f/128.f:64.f/128.f;
}

typedef struct {
    int minx,minz,maxx,maxz,miny,maxy;
    unsigned count,link,mask;
    struct fc_shadow_vertex *vertices;
} receiver;
static struct {
    struct fc_shadow_pass pass;
    struct fc_shadow_vertex vertices[MAX_FACES][6];
    receiver surfaces[MAX_FACES*2];
    unsigned count,heads[1024];
} work;
static const struct fc_shadow_vertex hidden[6]={{{0},{FC_SHADOW_FAN}}};
static int low(int a,int b,int c){int m=a<b?a:b;return m<c?m:c;}
static int high(int a,int b,int c){int m=a>b?a:b;return m>c?m:c;}
/* A tile triangle contains two edges of the square. A mask bit marks
   each of those two halves of the diagonal intersection. A quad or a
   pair of triangles with the opposite diagonal can cover both. */
static unsigned side(const point *a,const point *b,int x,int z){
    if(a->x==b->x)return a->x==x?1:2;
    if(a->z==b->z)return a->z==z?4:8;
    return 0;
}
static unsigned cell(int x,int z){return ((x/TILE)*73u+z/TILE)&1023;}
static void collect(const face *f,unsigned i){
    static const unsigned index[]={0,1,2,0,2,3};
    for(unsigned tri=0;tri+2<f->count;tri++){
        const point *a=f->p,*b=f->p+tri+1,*c=f->p+tri+2;
        if((int64_t)(b->x-a->x)*(c->z-a->z)==(int64_t)(b->z-a->z)*(c->x-a->x))continue;
        int miny=low(a->y,b->y,c->y),maxy=high(a->y,b->y,c->y);
        if(maxy-miny>2*TILE)continue;
        int x=low(a->x,b->x,c->x),z=low(a->z,b->z,c->z);
        if(high(a->x,b->x,c->x)-x!=TILE || high(a->z,b->z,c->z)-z!=TILE)continue;
        unsigned hash=cell(x,z),mask=side(a,b,x,z)|side(b,c,x,z)|side(c,a,x,z);
        receiver *r=work.surfaces+work.count++;
        *r=(receiver){x,z,x+TILE,z+TILE,miny,maxy,0,work.heads[hash],mask,work.vertices[i]+tri*3};
        work.heads[hash]=work.count;
        for(unsigned j=0;j<3;j++){
            const point *p=f->p+index[tri*3+j];
            float w=1.f/p->depth;
            r->vertices[j]=(struct fc_shadow_vertex){{p->x*w,p->y*w,p->z*w,w},{0}};
        }
    }
}

static int overlaps(const caster *s,const receiver *r){
    if(r->minx>=s->x+s->rx || r->maxx<=s->x-s->rx ||
       r->minz>=s->z+s->rz || r->maxz<=s->z-s->rz ||
       r->miny>s->y+512.f || r->maxy<=s->y-65536.f)return 0;
    /* Do not paint the street through a solid bridge above it. A caster
       beneath the bridge can still reach the street. Check each square
       independently, preserving the portion on either side of a step. */
    unsigned visible=r->mask;
    for(unsigned n=work.heads[cell(r->minx,r->minz)];n;){
        const receiver *upper=&work.surfaces[n-1];
        if(upper->minx==r->minx && upper->minz==r->minz &&
           upper->miny>r->maxy && upper->maxy<=s->y+512.f)
            visible&=~upper->mask;
        n=upper->link;
    }
    return visible!=0;
}

/* Lifts use only axis-aligned wall quads. A purchase sign can sit
   below a level walkway or against a diagonal wall. The terrain grid
   permits two diagonals. Exclude ramps and incomplete projections. */
static void terrain_tag(const face *f,int signs,struct fc_occlusion_tag *tag){
    if(f->count!=4 && !(signs && f->count==3))return;
    int fixed_x=1,fixed_z=1,flat=1,plus=1,minus=1,high_y=f->p[0].y;
    for(unsigned j=1;j<f->count;j++){
        int dx=f->p[j].x-f->p[0].x,dz=f->p[j].z-f->p[0].z;
        fixed_x&=dx==0;fixed_z&=dz==0;
        plus&=dx==dz;minus&=dx==-dz;
        flat&=f->p[j].y==f->p[0].y;
        if(f->p[j].y>high_y)high_y=f->p[j].y;
    }
    if(fixed_x && fixed_z)return;
    if(f->count==4 && (fixed_x || fixed_z))tag->role=OCC_WALL;
    else if(signs && (flat || fixed_x || fixed_z || plus || minus))tag->role=OCC_LEDGE;
    else return;
    tag->height=high_y;
    for(unsigned j=0;j<f->count;j++)tag->depth[j]=(int16_t)f->p[j].depth;
}

/* Read before fc_shadow_prepare closes this frame. Visibility applies
   even in Classic or on frames with no shadow casters. */
const struct fc_occlusion_pass *fc_occlusion_prepare(int expanded){
    static struct fc_occlusion_pass pass;
    const struct fc_occlusion_list *models=fc_wide_occluders(expanded);
    const terrain *t=expanded?&capture.expanded:&capture.stock;
    if(!capture.active || !models->count || t->failed || !t->count || !capture.stock.count)return NULL;
    pass.base=expanded?fc_wide_address(capture.stock.start):capture.stock.start;
    if(!pass.base)return NULL;
    int signs=0;
    memset(pass.tags,0,sizeof pass.tags);
    for(unsigned i=0;i<models->count;i++){
        const struct fc_occlusion_face *f=&models->face[i];
        uint32_t off=f->packet-pass.base;
        if(off%PACKET || off/PACKET<t->count || off/PACKET>=FC_OCCLUSION_PACKETS)return NULL;
        pass.tags[off/PACKET]=f->tag;
        signs|=f->tag.role==OCC_SIGN;
    }
    for(unsigned i=0;i<t->count;i++)terrain_tag(&t->faces[i],signs,&pass.tags[i]);
    return &pass;
}

/* Local lights and glow seams can both use terrain without any casters. */
const struct fc_terrain_pass *fc_terrain_prepare(int expanded){
    static struct fc_terrain_pass pass;
    const terrain *t=expanded?&capture.expanded:&capture.stock;
    if(!capture.active || t->failed || !t->count || !capture.stock.count)return NULL;
    uint32_t base=expanded?fc_wide_address(capture.stock.start):capture.stock.start;
    if(!base)return NULL;
    pass=(struct fc_terrain_pass){base,t->count,t->faces};
    return &pass;
}

const struct fc_shadow_pass *fc_shadow_prepare(int expanded,unsigned tick){
    if(!capture.active)return NULL;
    capture.active=0;
    terrain *t=expanded?&capture.expanded:&capture.stock;
    struct fc_shadow_pass *pass=&work.pass;
    if(t->failed || !capture.n || !t->count || !capture.stock.count)return NULL;
    pass->base=expanded?fc_wide_address(capture.stock.start):capture.stock.start;
    if(!pass->base)return NULL;
    pass->count=work.count=0;
    memset(pass->packet,0,sizeof pass->packet);
    memset(work.heads,0,sizeof work.heads);
    for(unsigned i=0;i<t->count;i++){
        /* Authenticated original or auxiliary terrain prior to merge. */
        if(fc_get_u8(t->start+PACKET*i+4)&8)continue;
        /* A wall triangle can share a quad with a receiving triangle. */
        memset(work.vertices[i],0,sizeof work.vertices[i]);
        collect(t->faces+i,i);
        pass->packet[i]=work.vertices[i];
    }
    for(unsigned i=0;i<capture.n;i++){
        const caster *s=capture.casters+i;
        uint32_t first=expanded?fc_wide_address(s->first):s->first;
        if(first<pass->base || (first-pass->base)%PACKET)continue;
        unsigned p=(first-pass->base)/PACKET;
        if(p<t->count || p>8192-8)continue;
        /* A caster is all or nothing. Overcrowded or unsupported surfaces
           keep its entire source fan instead of a partial replacement. */
        unsigned hits[256],n=0;
        int complete=1;
        for(unsigned j=0;j<work.count;j++){
            const receiver *r=&work.surfaces[j];
            if(!overlaps(s,r))continue;
            if(r->count==4 || n==256){complete=0;break;}
            hits[n++]=j;
        }
#ifdef FC_SHADOW_TRACE
        if(tick>=1427 && tick<=1437){
            fprintf(stderr,"shadow tick=%u i=%u va=%x x=%.0f y=%.0f z=%.0f floor=%d xy=%d,%d terrain=%u hits=%u complete=%d\n",
                tick,i,first,s->x,s->y,s->z,s->floor,(int16_t)fc_get_u16(first+40),(int16_t)fc_get_u16(first+42),work.count,n,complete);
        }
#endif
        if(!n || !complete)continue;
        float *tr=pass->transforms[pass->count++];
        tr[0]=s->x;tr[1]=s->y;tr[2]=s->z;tr[3]=s->strength;
        memcpy(tr+4,s->inverse,sizeof s->inverse);
        for(unsigned k=0;k<n;k++){
            receiver *r=&work.surfaces[hits[k]];
            for(unsigned j=0;j<3;j++)r->vertices[j].ids[r->count]=(uint8_t)pass->count;
            r->count++;
        }
        for(unsigned j=0;j<8;j++)pass->packet[p+j]=hidden;
    }
    if(tick==1 || tick%1000==0)
        fprintf(stderr,"terrain shadows tick=%u receivers=%u casters=%u conformed=%u\n",tick,work.count,capture.n,pass->count);
    return pass->count?pass:NULL;
}
