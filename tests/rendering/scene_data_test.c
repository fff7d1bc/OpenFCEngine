/* Invented PC packets. Both eyes use the same command arena, palette
   bank, font and effect passes. No display, game data or runtime. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rendering/scene_data.h"
#include "rendering/rewrite_draw_layout.h"
#include "rendering/opengl/occlusion.h"
#include "rendering/opengl/local_lights.h"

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
        4,{{0,0,T,3072},{T,0,T,3072},{T,0,0,2560},{0,0,0,2560}}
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
    assert(v->lamp_count==1 && v->lamps[0][4]==version && v->lit_faces==2);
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

int main(void){
    hd_scene *scene=hd_scene_create(4096);
    assert(scene);
    pair(scene);
    cache_and_refusal(scene);
    hd_scene_destroy(scene);
    return 0;
}
