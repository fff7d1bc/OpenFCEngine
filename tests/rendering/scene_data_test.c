/* Invented PC packets. Both eyes use the same command arena, palette
   bank, font and effect passes. No display, game data or runtime. */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rendering/scene_data.h"
#include "rendering/opengl/appearance.h"
#include "platform/display_mode.h"
#include "rendering/impact_depth.h"
#include "rendering/rewrite_draw_layout.h"
#include "rendering/opengl/occlusion.h"
#include "rendering/opengl/local_lights.h"
#include "rendering/light_walls.h"

enum {
    WALL=0x10000, DECK=WALL+FC_DRAW_PACKET_BYTES, GLASS=DECK+FC_DRAW_PACKET_BYTES,
    BANNER=GLASS+FC_DRAW_PACKET_BYTES, BANK=0x40000, PIXELS=BANK+64,
    PALETTE=PIXELS+65536, FONT=0x60000, INK=FONT+32768, SHEET=2,
    ROW=512, T=FC_TILE_UNITS
};
struct input {
    uint8_t bytes[FC_DRAW_SHEETS+14*4];
    struct fc_shadow_pass shadows;
    struct fc_shadow_vertex corners[6];
    struct fc_terrain_polygon floor;
    struct fc_terrain_pass terrain;
    struct fc_light_pass lamps;
    struct fc_occlusion_pass visibility;
    struct fc_impact_pass impacts;
};
static unsigned generation,reads,sheets,copies;

static void put16(uint8_t *p,uint16_t n){
    p[0]=(uint8_t)n;
    p[1]=(uint8_t)(n>>8);
}
static void put32(uint8_t *p,uint32_t n){
    put16(p,(uint16_t)n);
    put16(p+2,(uint16_t)(n>>16));
}

/* Deliberately unaligned links. Only the prefixes of the three packets
   are readable. The first draw belongs to the subsequent decoder. */
enum { ROOT=3, EXTENT=75, ORIGIN=139, END=ORIGIN+44 };
struct viewport {
    uint8_t bytes[END];
    unsigned limit,calls;
};
static const uint8_t *read_viewport(void *opaque,uint32_t addr,size_t n){
    struct viewport *v=opaque;
    assert((addr==ROOT && n==5) || ((addr==EXTENT || addr==ORIGIN) && n==44));
    v->calls++;
    return addr+n<=v->limit?v->bytes+addr:NULL;
}
static void split_head(void){
    struct viewport v={.limit=END};
    put32(v.bytes+ROOT,EXTENT);
    put32(v.bytes+EXTENT,ORIGIN);
    put32(v.bytes+ORIGIN,WALL);
    v.bytes[EXTENT+FC_DRAW_COMMAND]=8;
    v.bytes[ORIGIN+FC_DRAW_COMMAND]=16;
    put16(v.bytes+EXTENT+FC_DRAW_XY,320);
    put16(v.bytes+EXTENT+FC_DRAW_XY+2,480);
    hd_frame f={.head=ROOT,.view=HD_VIEW_LEFT,.opaque=&v};
    assert(!hd_split_head(NULL) && !hd_split_head(&f));
    f.read=read_viewport;
    const int invalid[]={-1,HD_VIEW_SINGLE,HD_VIEW_RIGHT+1};
    for(unsigned i=0;i<sizeof invalid/sizeof *invalid;i++){
        f.view=invalid[i];
        assert(!hd_split_head(&f) && !v.calls);
    }
    f.view=HD_VIEW_LEFT;
    assert(hd_split_head(&f)==WALL && v.calls==3);
    f.view=HD_VIEW_RIGHT;
    assert(!hd_split_head(&f));
    put16(v.bytes+ORIGIN+FC_DRAW_XY,320);
    v.calls=0;
    assert(hd_split_head(&f)==WALL && v.calls==3);
    f.view=HD_VIEW_LEFT;
    assert(!hd_split_head(&f));
    f.view=HD_VIEW_RIGHT;
    const unsigned fields[]={ROOT+4,EXTENT+4,EXTENT+40,EXTENT+42,ORIGIN+4,ORIGIN+40,ORIGIN+42};
    for(unsigned i=0;i<sizeof fields/sizeof *fields;i++){
        v.bytes[fields[i]]^=1;
        assert(!hd_split_head(&f));
        v.bytes[fields[i]]^=1;
    }
    for(unsigned i=0;i<END;i++){
        v.limit=i;
        assert(!hd_split_head(&f));
    }
    v.limit=END;
    put32(v.bytes+ORIGIN,0);
    assert(!hd_split_head(&f));
    put32(v.bytes+EXTENT,UINT32_MAX-1);
    assert(!hd_split_head(&f));
    put32(v.bytes+ROOT,0);
    assert(!hd_split_head(&f));
    f.head=0;
    assert(!hd_split_head(&f));
}
static const uint8_t *read_span(void *opaque,uint32_t addr,size_t n){
    const struct input *in=opaque;
    ++reads;
    if(addr>=sizeof in->bytes || n>sizeof in->bytes-addr)return NULL;
    return in->bytes+addr;
}
static uint64_t original(unsigned slot,uint32_t pixels,const uint8_t *indices,
                         const uint8_t *palette,uint64_t known,uint16_t *out){
    assert(slot==SHEET && pixels==PIXELS && indices[0]==generation && palette[0]==generation);
    ++sheets;
    if(known!=generation){
        for(unsigned i=0;i<65536;i++)out[i]=(uint16_t)(generation*100+i);
        ++copies;
    }
    return generation;
}
static int hud_side(uint32_t packet){
    return packet==BANNER?(generation==1?2:-2):0;
}
static void quad(uint8_t *ram,uint32_t at,uint32_t next,int x,unsigned row){
    uint8_t *p=ram+at;
    put32(p,next);
    p[FC_DRAW_COMMAND]=at==GLASS?0x8c:0x84;
    p[FC_DRAW_BLEND]=at==GLASS;
    p[FC_DRAW_FORMAT]=at==BANNER?3:7;
    p[FC_DRAW_SLOT]=SHEET;
    put32(p+FC_DRAW_PIXELS,at==BANNER?FONT:PIXELS);
    put32(p+FC_DRAW_PALETTE,at==BANNER?INK:PALETTE+ROW*row);
    for(unsigned i=0;i<4;i++){
        int right=i==1 || i==2,bottom=i>=2;
        put16(p+fc_draw_x(0,i),x+400*right);
        put16(p+fc_draw_y(0,i),160+400*bottom);
        p[fc_draw_uv(0,i)]=4+32*right;
        p[fc_draw_uv(0,i)+1]=6+64*bottom;
    }
}
static hd_frame frame(struct input *in,int view,unsigned version){
    generation=version;
    uint8_t *ram=in->bytes;
    put32(ram+fc_draw_sheet_slot(SHEET),BANK);
    put32(ram+BANK+40,PIXELS);
    put32(ram+BANK+48,PALETTE);
    ram[PIXELS]=(uint8_t)version;
    ram[PIXELS+65535]=(uint8_t)(version+3);
    put16(ram+PALETTE,(uint16_t)version);
    put16(ram+PALETTE+ROW*32+4,(uint16_t)(0x100+version));
    ram[FONT]=version==1?0xa3:0xbc;
    put16(ram+INK+30,(uint16_t)(0x800+version));
    quad(ram,WALL,DECK,80*version,1);
    quad(ram,DECK,GLASS,80*version,32);
    quad(ram,GLASS,BANNER,680,3);
    quad(ram,BANNER,0,800,0);

    in->visibility.base=WALL;
    in->visibility.tags[0].role=OCC_WALL;
    in->visibility.tags[1].role=OCC_DECK;
    for(unsigned j=0;j<4;j++){
        in->visibility.tags[0].depth[j]=9000;
        in->visibility.tags[1].depth[j]=version==1?12000:6000;
    }
    in->floor=(struct fc_terrain_polygon){
        .count=4,.p={{0,0,T,3072},{T,0,T,3072},{T,0,0,2560},{0,0,0,2560}}
    };
    in->terrain=(struct fc_terrain_pass){WALL,1,&in->floor};
    in->lamps=(struct fc_light_pass){.eye={T/2,-4*T,-4*T},.count=1,
        .sources={{.center={T/2,-T/8,T/2},.reach=T/2,.rgb={version,1,0},.kind=FC_LIGHT_GLOW}}};
    in->shadows.base=WALL;
    in->shadows.count=version;
    in->shadows.transforms[0][0]=42*version;
    in->shadows.packet[0]=in->corners;
    in->corners[0].ids[0]=(uint8_t)version;
    return (hd_frame){
        .read=read_span,.opaque=in,.head=WALL,.width=840,.height=480,.view=view,
        .source_width=640,.source_height=480,.serial=27,.clear_rgba={version,0,0,255},
        .aspect=version==1?HD_ASPECT_FIT:HD_ASPECT_EXPAND,.antialias=version==2,
        .original=original,.hud_side=hud_side,.occlusion=&in->visibility,
        .lights=&in->lamps,.terrain=&in->terrain,.shadows=&in->shadows
    };
}

static void inspect(const hd_camera *v,unsigned version){
    const hd_presentation *p=&v->presentation;
    assert(v->serial==27 && v->source_width==640 && v->source_height==480);
    assert(p->clear_rgba[0]==version && hd_view_width(p)==420 && p->view==(int)version);
    assert(p->aspect==(version==1?HD_ASPECT_FIT:HD_ASPECT_EXPAND) && p->antialias==(version==2));
    assert(v->draw_count==4 && v->vertex_count==24 && v->texture_count==2);
    assert((v->order!=NULL)==(version==1));
    assert(hd_camera_draw(v,0)==&v->draws[version==1?1:0]);
    assert(hd_camera_draw(v,1)==&v->draws[version==1?0:1]);
    const hd_draw *glass=hd_camera_draw(v,2),*banner=hd_camera_draw(v,3);
    assert(glass->shade==HD_MARKED && glass->blend==HD_OVER && glass->world_texture);
    assert(banner->hud==(version==1?2:-2) && !banner->polygon && !banner->world_texture);
    const hd_vertex *wall=v->vertices;
    assert(wall->x==50+20*version && wall->y==40 && wall->row==1);
    assert(wall->bounds[0]==4 && wall->bounds[1]==6 && wall->bounds[2]==36 && wall->bounds[3]==70);
    assert(v->vertices[v->draws[1].first].row==32);
    assert(v->draws[0].tex==v->draws[1].tex && glass->tex==v->draws[0].tex && glass->tex!=banner->tex);
    const hd_texture *bank=&v->textures[glass->tex],*font=&v->textures[banner->tex];
    assert(bank->in_world && bank->sheet==SHEET && bank->format==HD_INDEXED_8BIT && bank->rows==64);
    assert(bank->indices[0]==version && bank->indices[65535]==version+3);
    assert(bank->palette[0]==version && bank->palette[256*32+2]==0x100+version);
    assert(bank->serial==version && bank->original[4]==100*version+4);
    assert(!font->original && !font->serial && !font->in_world && font->rows==1);
    assert(font->format==HD_PACKED_4BIT);
    assert(font->indices[0]==(version==1?10:11) && font->indices[1]==(version==1?3:12));
    assert(font->palette[15]==0x800+version);
    assert(v->caster_count==version && v->casters[0][0]==42*version && wall->shadow.ids[0]==version);
    assert(v->lamp_count==1 && v->lamps[0][4]==version && hd_lit_faces(v,1)==2);
    assert(hd_lit_faces(v,2)==0);
    assert(wall->lights==1 && wall->shadow.surface[3]==1.f/3072);
    printf("Camera %u holds sheet generation %u and %u shadow caster%s. "
           "Both triangles are lit. %s draws first.\n",
           version,(unsigned)bank->serial,v->caster_count,v->caster_count==1?"":"s",
           hd_camera_draw(v,0)==v->draws?"Wall":"Deck");
}

static void pair(hd_scene *scene){
    struct input *in=calloc(1,sizeof *in);
    assert(in);
    hd_stats s;
    hd_frame f=frame(in,HD_VIEW_LEFT,1);
    assert(hd_scene_decode(scene,&f,&s)==HD_BUFFERED && s.packets==4);
    const hd_camera *left=hd_scene_camera(scene,HD_VIEW_LEFT);
    assert(left && !hd_scene_camera(scene,HD_VIEW_RIGHT));
    f=frame(in,HD_VIEW_RIGHT,2);
    assert(hd_scene_decode(scene,&f,&s)==1 && s.triangles==8);
    assert(left==hd_scene_camera(scene,HD_VIEW_LEFT));
    const hd_camera *right=hd_scene_camera(scene,HD_VIEW_RIGHT);
    assert(right && !hd_scene_camera(scene,HD_VIEW_SINGLE));
    assert(copies==2 && sheets==2);
    unsigned n=reads;
    free(in);
    inspect(left,1);
    inspect(right,2);
    assert(reads==n && copies==2);
}

static void cache_and_refusal(hd_scene *scene){
    struct input *in=calloc(1,sizeof *in);
    assert(in);
    hd_stats s;
    hd_frame f=frame(in,HD_VIEW_SINGLE,2);
    assert(hd_scene_decode(scene,&f,&s)==1 && s.cache_hits==4 && copies==2);
    const hd_camera *one=hd_scene_camera(scene,HD_VIEW_SINGLE);
    assert(one && !hd_scene_camera(scene,HD_VIEW_LEFT));
    uint64_t bank=one->textures[0].revision,font=one->textures[1].revision;
    assert(bank && font);

    /* A rejected decode can update the page cache but exposes no view. */
    put16(in->bytes+PALETTE+ROW*32+4,0x77);
    put32(in->bytes+BANNER,WALL);
    assert(!hd_scene_decode(scene,&f,&s) && s.refused_address==WALL);
    assert(!strcmp(s.reason,"linked traversal cycle") && !hd_scene_camera(scene,HD_VIEW_SINGLE));
    put32(in->bytes+BANNER,0);
    assert(hd_scene_decode(scene,&f,&s)==1 && copies==2);
    one=hd_scene_camera(scene,HD_VIEW_SINGLE);
    assert(one->textures[0].revision==bank+1 && one->textures[0].palette[32*256+2]==0x77);
    assert(one->textures[1].revision==font);
    in->bytes[FONT+32767]=0x57;
    assert(hd_scene_decode(scene,&f,&s)==1 && s.cache_hits==3);
    one=hd_scene_camera(scene,HD_VIEW_SINGLE);
    assert(one->textures[1].revision==font+1 && one->textures[1].indices[65534]==5);
    assert(one->textures[1].indices[65535]==7 && one->textures[0].revision==bank+1);
    assert(copies==2);

    /* A camera exposes only the pages that this list references. The
       font becomes texture zero while keeping its previous cache slot. */
    unsigned slot=one->textures[1].slot;
    f.head=BANNER;
    assert(hd_scene_decode(scene,&f,&s)==1 && s.cache_hits==1);
    one=hd_scene_camera(scene,HD_VIEW_SINGLE);
    assert(one->draw_count==1 && one->texture_count==1 && hd_camera_draw(one,0)->tex==0);
    assert(one->textures[0].slot==slot && one->textures[0].revision==font+1);

    f.view=HD_VIEW_RIGHT;
    assert(!hd_scene_decode(scene,&f,&s) && !strcmp(s.reason,"missing first camera"));
    for(int mismatch=0;mismatch<3;mismatch++){
        f=frame(in,HD_VIEW_LEFT,1);
        assert(hd_scene_decode(scene,&f,NULL)==HD_BUFFERED);
        f.view=HD_VIEW_RIGHT;
        if(!mismatch)++f.serial;
        else if(mismatch==1)++f.source_width;
        else f.width-=2;
        assert(!hd_scene_decode(scene,&f,&s) && !strcmp(s.reason,"mismatched camera pair"));
        assert(!hd_scene_camera(scene,HD_VIEW_LEFT) && !hd_scene_camera(scene,HD_VIEW_RIGHT));
        assert(!hd_scene_decode(scene,&f,&s) && !strcmp(s.reason,"missing first camera"));
    }
    assert(copies==2);
    f.width=839;
    assert(!hd_scene_decode(scene,&f,&s) && !strcmp(s.reason,"invalid frame configuration"));
    f=frame(in,HD_VIEW_LEFT,1);
    assert(hd_scene_decode(scene,&f,&s)==HD_BUFFERED);
    hd_scene_reset(scene);
    assert(!hd_scene_camera(scene,HD_VIEW_LEFT));
    f.view=HD_VIEW_RIGHT;
    assert(!hd_scene_decode(scene,&f,&s));
    f.view=HD_VIEW_SINGLE;
    assert(hd_scene_decode(scene,&f,&s)==1 && copies==3);
    free(in);
}

enum {
    FAN=BANNER+FC_DRAW_PACKET_BYTES, FRONT=FAN+4*FC_DRAW_PACKET_BYTES,
    PIECE=FRONT+FC_DRAW_PACKET_BYTES
};

static const hd_camera *decode_impact(hd_scene *scene,const hd_frame *f,unsigned packets,unsigned restored){
    hd_stats s;
    assert(hd_scene_decode(scene,f,&s)==1 && s.packets==packets);
    const hd_camera *v=hd_scene_camera(scene,HD_VIEW_SINGLE);
    assert(v && v->draw_count==packets+restored && v->vertex_count==3*s.triangles);
    assert((v->order!=NULL)==(restored!=0));
    unsigned next=0;
    for(unsigned i=0;i<v->draw_count;i++){
        const hd_draw *d=hd_camera_draw(v,i);
        if(d<v->draws+packets){
            assert(d==v->draws+next);
            next++;
        }
    }
    assert(next==packets);
    assert(hd_camera_draw(v,v->draw_count-1)==v->draws+packets-1); /* foreground stays last */
    return v;
}

static void check_repair(const hd_camera *v,unsigned at,uint32_t receiver,float right,double expected){
    const hd_draw *under=hd_camera_draw(v,at-1),*d=hd_camera_draw(v,at);
    assert(under->glow_packet==receiver && under->blend==HD_OPAQUE);
    assert(d->shade==HD_MASKED_ADD && d->blend==HD_ADD && d->alpha==1);
    assert(d->tex==under->tex);
    const hd_vertex *origin=v->vertices+under->first;
    const hd_vertex *p=v->vertices+d->first;
    double area=0;
    for(unsigned i=0;i<d->count;i++){
        float weight=1-(fabsf(p[i].x-180)+fabsf(p[i].y-90))/40;
        assert(p[i].x<=right && weight>=-0.0001f);
        if(under->count==3)assert(p[i].y<=p[i].x-90);
        /* Even a clipped corner inside a wedge must sample the same
           cutout as the original 100 by 100 textured face. */
        assert(fabsf(p[i].u-(4+0.32f*(p[i].x-origin->x)))<0.0001f);
        assert(fabsf(p[i].v-(6+0.64f*(p[i].y-origin->y)))<0.0001f);
        assert(fabsf(p[i].r-weight)<0.0001f && p[i].g==p[i].r/2 && p[i].b==p[i].r/4);
        if(i%3==0){
            const hd_vertex *a=p+i,*b=a+1,*c=a+2;
            area+=fabs((b->x-a->x)*(c->y-a->y)-(b->y-a->y)*(c->x-a->x))/2;
        }
    }
    assert(fabs(area-expected)<0.01);
}

static void check_impact(hd_scene *scene,const hd_frame *f,unsigned restored){
    const hd_camera *v=decode_impact(scene,f,8,restored);
    /* Right panel, four intact wedges, glass, left panel, optional repair, foreground. */
    for(unsigned i=1;i<=4;i++){
        const hd_vertex *center=v->vertices+v->draws[i].first;
        assert(v->draws[i].count==3 && center->x==180 && center->y==90);
        assert(center->r==1 && center->g==0.5f && center->b==0.25f);
    }
    if(!restored){
        assert(v->vertex_count==36);
        return;
    }
    const hd_draw *d=hd_camera_draw(v,7);
    assert(d==v->draws+8 && d->first==36 && d->first+d->count==v->vertex_count);
    /* Only the 20-pixel right tip of the diamond was already visible. */
    check_repair(v,7,DECK,200,2*40*40-20*20);
}

static void fragment_impact(hd_scene *scene,struct input *in,hd_frame f){
    uint8_t *ram=in->bytes;
    struct fc_impact_flash *flash=in->impacts.flash;
    struct fc_impact_face *piece=&in->impacts.face[(PIECE-WALL)/FC_DRAW_PACKET_BYTES];
    flash->attachment=42;
    flash->front=6000;
    *piece=(struct fc_impact_face){.depth={6000,8000,8000,6000},.attachment=42};

    /* The first piece exactly replaces the late panel. Its opaque write
       must separate the two additions so the flash appears only once. */
    quad(ram,FRONT,0,240,1);
    put32(ram+DECK,PIECE);
    quad(ram,PIECE,FRONT,400,1);
    const hd_camera *v=decode_impact(scene,&f,9,2);
    check_repair(v,7,DECK,200,2800);
    check_repair(v,9,PIECE,200,2800);

    /* Both intact faces disappear. The piece moves off center, leaving
       only the left tip under it. An unrelated foreground overlaps it. */
    f.head=FAN;
    put32(ram+GLASS,PIECE);
    quad(ram,PIECE,FRONT,240,1);
    quad(ram,FRONT,0,600,1);
    check_repair(decode_impact(scene,&f,7,1),6,PIECE,160,20*20);
    piece->depth[0]=5999; /* one corner nearer than the burst */
    decode_impact(scene,&f,7,0);
    piece->depth[0]=6000;
    piece->attachment=43;
    decode_impact(scene,&f,7,0);
    piece->attachment=42;
    flash->attachment=0;
    decode_impact(scene,&f,7,0);
    flash->attachment=42;
    /* A hole exposes the original flash. The mask still restores the
       surrounding pixels and discards the transparent index at draw time. */
    ram[PIXELS+38*256+33]=0;
    check_repair(decode_impact(scene,&f,7,1),6,PIECE,160,20*20);
    ram[PIXELS+38*256+33]=1;

    /* A triangular piece bisects the diamond along its diagonal. */
    quad(ram,PIECE,FRONT,520,1);
    ram[PIECE+FC_DRAW_COMMAND]=0x83;
    piece->depth[3]=0;
    check_repair(decode_impact(scene,&f,7,1),6,PIECE,220,40*40);

    /* A piece already drawn before the fan needs no extra brightness. */
    f.head=PIECE;
    put32(ram+PIECE,FAN);
    put32(ram+GLASS,FRONT);
    decode_impact(scene,&f,7,0);
}

static void split_impact(hd_scene *scene){
    struct input *in=calloc(1,sizeof *in);
    assert(in);
    uint8_t *ram=in->bytes;
    memset(ram+PIXELS,1,65536);
    quad(ram,WALL,FAN,800,1);
    quad(ram,GLASS,DECK,600,1);
    quad(ram,DECK,FRONT,400,1);
    quad(ram,FRONT,0,240,1);
    static const int rim[4][2]={{880,360},{720,520},{560,360},{720,200}};
    for(unsigned i=0;i<4;i++){
        uint8_t *p=ram+FAN+i*FC_DRAW_PACKET_BYTES;
        put32(p,i==3?GLASS:FAN+(i+1)*FC_DRAW_PACKET_BYTES);
        p[FC_DRAW_COMMAND]=0x5b;
        p[FC_DRAW_FORMAT]=7;
        p[FC_DRAW_BLEND]=2;
        put32(p+FC_DRAW_COLOUR,0x2040f600);
        put16(p+fc_draw_x(0,0),720);
        put16(p+fc_draw_y(0,0),360);
        for(unsigned j=0;j<2;j++){
            put16(p+fc_draw_x(0,j+1),rim[(i+j)%4][0]);
            put16(p+fc_draw_y(0,j+1),rim[(i+j)%4][1]);
        }
    }
    struct fc_impact_pass *pass=&in->impacts;
    pass->base=WALL;
    pass->count=1;
    pass->flash[0]=(struct fc_impact_flash){.first=FAN,.key=7100,.wedges=4};
    pass->face[0]=(struct fc_impact_face){.model=1,.depth={8000,12000,12000,8000},.bias=256};
    pass->face[1]=(struct fc_impact_face){.model=1,.depth={6000,8000,8000,6000},.bias=256};
    hd_frame f={.read=read_span,.opaque=in,.head=WALL,.width=640,.height=480,
                .source_width=640,.source_height=480,.terrain=&in->terrain,.impacts=pass};
    check_impact(scene,&f,1);

    /* At x=180 the perspective-correct depth is 7500 before bias. Linear
       interpolation or ignoring the bias would accept 7300 too. */
    pass->flash[0].key=7300;
    check_impact(scene,&f,0);
    pass->flash[0].key=7100;
    pass->face[0].model=2;
    check_impact(scene,&f,0);
    pass->face[0].model=1;
    quad(ram,WALL,FAN,804,1); /* one-pixel gap */
    check_impact(scene,&f,0);
    quad(ram,WALL,FAN,800,1);
    pass->face[0].depth[1]+=100; /* projected join hides a bend */
    check_impact(scene,&f,0);
    pass->face[0].depth[1]-=100;
    pass->flash[0].wedges=3;
    check_impact(scene,&f,0);
    pass->flash[0].wedges=4;
    put16(ram+fc_draw_x(FAN,1),881); /* open rim */
    check_impact(scene,&f,0);
    put16(ram+fc_draw_x(FAN,1),880);
    ram[FAN+FC_DRAW_PACKET_BYTES+FC_DRAW_BLEND]=1;
    check_impact(scene,&f,0);
    ram[FAN+FC_DRAW_PACKET_BYTES+FC_DRAW_BLEND]=2;
    ram[PIXELS+38*256+30]=0; /* hole under the flash */
    check_impact(scene,&f,1);
    ram[PIXELS+38*256+30]=1;
    pass->face[(FRONT-WALL)/FC_DRAW_PACKET_BYTES]=(struct fc_impact_face){
        .model=2,.depth={5000,5000,5000,5000}};
    check_impact(scene,&f,1);
    quad(ram,FRONT,0,600,1); /* nearer model covers the center */
    check_impact(scene,&f,0);
    fragment_impact(scene,in,f);
    free(in);
}

/* The next camera reuses the point list. Its actor must not borrow a
   light, packet identity or screen centre from the previous eye. */
static void unit_lighting(hd_scene *scene){
    struct input *in=calloc(1,sizeof *in);
    assert(in);
    hd_stats s;
    for(int view=HD_VIEW_SINGLE;view<=HD_VIEW_RIGHT;view++){
        hd_frame f=frame(in,view,1);
        f.occlusion=NULL;
        f.impacts=&in->impacts;
        in->impacts.base=WALL;
        in->impacts.face[1]=(struct fc_impact_face){.unit=1,.model=5,.depth={4096,4096,4096,4096}};
        in->impacts.face[2]=in->impacts.face[1]; /* glass still rejects a light */
        int center=view?640:1280;
        quad(in->bytes,DECK,GLASS,center,32);
        quad(in->bytes,GLASS,BANNER,center,3);
        in->lamps=(struct fc_light_pass){.eye={256,0,512},.count=1,
            .basis={{0,0,1},{0,1,0},{-1,0,0}},
            .sources={{.center={64000,10000,-2000},.reach=T,.rgb={1,0,0},.kind=FC_LIGHT_BEACON}}};
        if(view==HD_VIEW_RIGHT)in->impacts.face[1].depth[1]=0;
        assert(hd_scene_decode(scene,&f,&s)==(view==HD_VIEW_LEFT?HD_BUFFERED:1));
        const hd_camera *v=hd_scene_camera(scene,view);
        assert(v && !v->vertices[v->draws[2].first].lights);
        const hd_vertex *unit=&v->vertices[v->draws[1].first];
        assert(!hd_lit_faces(v,1));
        assert(hd_lit_faces(v,2)==(view==HD_VIEW_RIGHT?0u:2u));
        if(view==HD_VIEW_RIGHT){
            assert(!unit->lights);
            unit=hd_scene_camera(scene,HD_VIEW_LEFT)->vertices+6;
        }
        assert(unit->lights==(HD_UNIT_LIGHT|1));
        const float *hit=unit->shadow.surface;
        assert(hit[3]==1.f/4096 && hit[0]/hit[3]==65792);
        assert(hit[1]/hit[3]==12800 && hit[2]/hit[3]==512);
        assert(v->lamps[0][7]>0 && v->lamps[0][7]<0.1f);
    }
    free(in);
}

static void solid_cover(void){
    struct fc_terrain_corner panel[4]={
        {0,-T,T,256},{0,-T,0,512},{0,T,0,512},{0,T,T,256}
    };
    const uint8_t bounds[4]={14,20,16,24};
    uint8_t page[65536];
    memset(page,1,sizeof page);
    float lamps[FC_LIGHT_LIMIT][8]={{T/2,0,0,1.f/(T*T),1,0,0,0.5f}};
    for(unsigned i=1;i<FC_LIGHT_LIMIT;i++)lamps[i][3]=1;
    struct light_walls list={0};
    page[24*256+16]=0;
    light_wall_add(&list,lamps,FC_LIGHT_LIMIT,panel,bounds,page);
    assert(!list.count); /* last texel is a cutout */
    page[24*256+16]=1;
    light_wall_add(&list,lamps,FC_LIGHT_LIMIT,panel,bounds,page);
    assert(list.count==1 && list.data.masks[0][0]==1 && !list.data.masks[0][1]);
    assert(list.data.panels[0][0]==1 && list.data.panels[0][1]==0);
    assert(list.data.panels[0][2]==-T && list.data.panels[0][3]==T);
    float out[4];
    panel[0].y=0;
    assert(!light_wall_panel(panel,out)); /* sloping upper edge */
    panel[0]=panel[1];
    assert(!light_wall_panel(panel,out)); /* degenerate */
    panel[0]=(struct fc_terrain_corner){T,-T,0,256};
    panel[3]=(struct fc_terrain_corner){T,T,0,256};
    assert(light_wall_panel(panel,out) && out[0]==-1);
    /* A nearer source replaces a weak candidate at capacity. The old
       source must lose the slot before the new one can use it. */
    for(unsigned i=1;i<HD_WALL_LIMIT;i++)
        light_wall_add(&list,lamps,FC_LIGHT_LIMIT,
            (struct fc_terrain_corner[]){{0,-T,T,256},{0,-T,0,512},{0,T,0,512},{0,T,T,256}},
            bounds,page);
    lamps[11][2]=T/4;lamps[11][3]=1.f/(T*T);lamps[11][4]=2;
    light_wall_add(&list,lamps,FC_LIGHT_LIMIT,panel,bounds,page);
    assert(list.count==HD_WALL_LIMIT && list.data.masks[2][3]==1);
    assert((unsigned)list.data.masks[0][0]==(1u<<HD_WALL_LIMIT)-2);
}

/* A flame in front of one half of a tile. Its optional two-part tip
   can be on the other side of the tile in the original packet order. */
static void check_flame(hd_scene *scene,const hd_frame *f,unsigned draws,int softened){
    hd_stats stats;
    assert(hd_scene_decode(scene,f,&stats)==1 && stats.packets==draws);
    const hd_camera *c=hd_scene_camera(scene,HD_VIEW_SINGLE);
    assert(c && !c->order && c->draw_count==draws && c->vertex_count==6*draws);
    assert(!c->soft_glows && !c->lamp_count);
    for(unsigned i=0;i<draws;i++){
        const hd_draw *d=hd_camera_draw(c,i);
        const hd_vertex *v=c->vertices+d->first;
        if(!softened || d->blend!=HD_ADD){
            for(unsigned k=0;k<6;k++)assert(!v[k].shadow.surface[3]);
            continue;
        }
        assert(v->shadow.surface[0]>0 && v[1].shadow.surface[0]<0);
        for(unsigned k=0;k<6;k++)assert(v[k].shadow.surface[3]==-3);
    }
}
static void flame(hd_scene *scene){
    struct input *in=calloc(1,sizeof *in);
    assert(in);
    hd_scene_reset(scene);
    hd_frame f=frame(in,HD_VIEW_SINGLE,1);
    f.occlusion=NULL;f.shadows=NULL;f.original=NULL;f.lights=NULL;
    f.hud_side=NULL;f.head=DECK;
    uint8_t *ram=in->bytes;
    memset(ram+PIXELS,1,65536);
    quad(ram,WALL,0,280,1);
    quad(ram,DECK,WALL,80,1);
    ram[DECK+FC_DRAW_COMMAND]=0xbc;
    ram[DECK+FC_DRAW_BLEND]=2;
    struct fc_fire_pass fire={.count=1,.sprites={{DECK,0,0,0,T/2,1200}}};
    check_flame(scene,&f,2,0);
    f.fire=&fire;
    check_flame(scene,&f,2,1);
    fire.sprites[0].packet=GLASS; /* a different sprite used the artwork */
    check_flame(scene,&f,2,0);
    fire.sprites[0].packet=DECK;
    fire.sprites[0].x=T; /* a foreground wall far from the flame */
    check_flame(scene,&f,2,0);
    fire.sprites[0].x=0;
    ram[PIXELS+38*256+30]=0;
    check_flame(scene,&f,2,0);
    ram[PIXELS+38*256+30]=1;
    quad(ram,WALL,0,500,1); /* no projected overlap */
    check_flame(scene,&f,2,0);
    quad(ram,WALL,0,280,1);
    ram[WALL+FC_DRAW_COMMAND]=0x8c;
    ram[WALL+FC_DRAW_BLEND]=1;
    check_flame(scene,&f,2,0);
    f.head=WALL;
    quad(ram,WALL,DECK,280,1);
    put32(ram+DECK,0);
    check_flame(scene,&f,2,0); /* no later surface */
    f.head=GLASS;
    quad(ram,GLASS,BANNER,80,1);
    quad(ram,BANNER,WALL,80,1);
    ram[GLASS+FC_DRAW_COMMAND]=ram[BANNER+FC_DRAW_COMMAND]=0x5c;
    ram[GLASS+FC_DRAW_BLEND]=ram[BANNER+FC_DRAW_BLEND]=2;
    for(unsigned i=0;i<4;i++){
        put16(ram+fc_draw_y(GLASS,i),i<2?200:520);
        put16(ram+fc_draw_y(BANNER,i),i<2?200:520);
    }
    check_flame(scene,&f,4,0); /* unrelated solid quads */
    fire.sprites[0].tip=GLASS;
    check_flame(scene,&f,4,1);
    for(unsigned i=0;i<4;i++){ /* the tip misses this tile */
        put16(ram+fc_draw_x(GLASS,i),720+40*i);
        put16(ram+fc_draw_x(BANNER,i),720+40*i);
    }
    check_flame(scene,&f,4,0);
    for(unsigned i=0;i<4;i++)put16(ram+fc_draw_x(GLASS,i),i==1 || i==2?480:80);
    put32(ram+GLASS,WALL);
    check_flame(scene,&f,3,0); /* incomplete tip */
    free(in);
}

/* Check a held camera against fresh projections, including a full-width
   flash and a HUD tag. No packet or source sheet may be read on a resize. */
static void compare_views(hd_scene *scene){
    struct input *in=calloc(1,sizeof *in);
    hd_scene *reference=hd_scene_create(4096);
    assert(in && reference);
    for(int view=HD_VIEW_SINGLE;view<=HD_VIEW_LEFT;view++){
        hd_frame f=frame(in,view,2);
        f.width=3840;f.height=2160;
        uint8_t *p=in->bytes+GLASS;
        p[FC_DRAW_COMMAND]=0x3c;p[FC_DRAW_BLEND]=2;
        for(unsigned i=0;i<4;i++){
            put16(p+fc_draw_x(0,i),(i==1 || i==2)?(view?1280:2560):0);
            put16(p+fc_draw_y(0,i),i>=2?1920:0);
        }
        int result=view?HD_BUFFERED:1;
        assert(hd_scene_decode(scene,&f,NULL)==result);
        const hd_camera *held=hd_scene_camera(scene,view);
        assert(held && held->vertex_count==24 && held->draws[2].full_view);
        hd_vertex original[24];
        memcpy(original,held->vertices,sizeof original);
        for(int h=FC_RES_720;h<FC_RES_COUNT;h++)for(int a=0;a<FC_RATIO_COUNT;a++){
            FcDisplayPixels size=fc_hd_target(h,a);
            f.width=size.w;f.height=size.h;
            f.aspect=a==FC_RATIO_4_3?HD_ASPECT_FIT:HD_ASPECT_EXPAND;
            assert(hd_scene_decode(reference,&f,NULL)==result);
            const hd_camera *direct=hd_scene_camera(reference,view);
            hd_camera preview;
            hd_vertex scratch[24];
            unsigned before=reads;
            hd_reframe(&preview,scratch,held,f.width,f.height,FC_LOOK_ENHANCED,FC_TEXTURE_4X);
            assert(before==reads && preview.vertices && preview.presentation.aspect==f.aspect);
            assert(preview.presentation.edge_hud && preview.presentation.surface_shadows);
            assert(preview.presentation.texture_mode==FC_TEXTURE_4X && preview.textures==held->textures);
            assert(preview.draws==held->draws && preview.order==held->order && preview.serial==held->serial);
            assert(!memcmp(original,held->vertices,sizeof original));
            for(unsigned i=0;i<24;i++){
                assert(preview.vertices[i].x==direct->vertices[i].x);
                assert(preview.vertices[i].y==direct->vertices[i].y);
            }
        }
    }
    hd_scene_destroy(reference);
    free(in);
}
int main(void){
    hd_scene *scene=hd_scene_create(4096);
    assert(scene);
    split_head();
    pair(scene);
    cache_and_refusal(scene);
    split_impact(scene);
    unit_lighting(scene);
    solid_cover();
    flame(scene);
    compare_views(scene);
    hd_scene_destroy(scene);
    return 0;
}
