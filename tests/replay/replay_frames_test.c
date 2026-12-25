/* Exercise retained replay pictures without a graphics context or game data. */
#include "replay/replay_frames.h"
#include "replay/replay_bookmarks.h"
#include "rendering/rewrite_draw_layout.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { BUDGET=4*1024*1024 };

static void classic(void){
    static uint8_t rgb[480*1280];
    fc_replay_frames *frames=fc_replay_frames_create(BUDGET);
    fc_replay_picture p={.tick=2,.elapsed=1,.classic=rgb};
    assert(frames && !fc_replay_frames_find(frames,2));
    rgb[0]=23;
    rgb[sizeof rgb-1]=91;
    assert(fc_replay_frames_push(frames,&p));
    size_t one=fc_replay_frames_bytes(frames);
    memset(rgb,42,sizeof rgb);
    assert(fc_replay_frames_push(frames,&p) && fc_replay_frames_bytes(frames)==one);
    const fc_replay_picture *a=fc_replay_frames_find(frames,2);
    assert(a && !a->main && !a->left && a->classic!=rgb);
    assert(a->classic[0]==23 && a->classic[sizeof rgb-1]==91);
    p.tick=7;
    assert(fc_replay_frames_push(frames,&p));
    assert(!fc_replay_frames_next(frames,3) && !fc_replay_frames_next(frames,7));
    assert(fc_replay_frames_next(frames,2)==fc_replay_frames_find(frames,7));
    assert(fc_replay_frames_find(frames,7)->classic[sizeof rgb-1]==42);
    size_t two=fc_replay_frames_bytes(frames);
    fc_replay_frames_destroy(frames);

    frames=fc_replay_frames_create(two);
    for(unsigned i=1;i<=16;i++){
        p.tick=i;
        rgb[0]=(uint8_t)i;
        assert(fc_replay_frames_push(frames,&p));
        if(i>1){
            assert(fc_replay_frames_bytes(frames)==two && !fc_replay_frames_find(frames,i-2));
            assert(fc_replay_frames_find(frames,i-1)->classic[0]==i-1);
            assert(fc_replay_frames_next(frames,i-1)->classic[0]==i);
        }
    }
    fc_replay_frames_destroy(frames);
    frames=fc_replay_frames_create(one-1);
    assert(frames && !fc_replay_frames_push(frames,&p) && !fc_replay_frames_find(frames,p.tick));
    fc_replay_frames_destroy(frames);
}

static void timing(void){
    hd_vertex vertices[3]={0};
    hd_draw draw={.count=3};
    hd_camera v={.vertices=vertices,.vertex_count=3,.draws=&draw,.draw_count=1};
    fc_replay_frames *frames=fc_replay_frames_create(BUDGET);
    fc_replay_picture p={.main=&v};
    assert(!fc_replay_frames_push(frames,&p));
    /* Keep both pictures at the same clock through exactly ten seconds.
       An arbitrarily large gap leaves only the new picture. */
    const uint64_t times[]={1,1,5,3000,3001,3006,UINT64_MAX};
    const unsigned oldest[]={1,1,1,1,1,4,7};
    for(unsigned i=0;i<sizeof times/sizeof *times;i++){
        p.tick=i+1;
        p.elapsed=times[i];
        assert(fc_replay_frames_push(frames,&p));
        assert(!fc_replay_frames_find(frames,oldest[i]-1));
        assert(fc_replay_frames_find(frames,oldest[i])->elapsed==times[oldest[i]-1]);
    }
    assert(!fc_replay_frames_next(frames,6));
    p.tick=8;
    p.elapsed=0;
    assert(!fc_replay_frames_push(frames,&p));
    p.tick=6;
    p.elapsed=UINT64_MAX;
    assert(!fc_replay_frames_push(frames,&p));
    fc_replay_frames_destroy(frames);

    /* Skip one picture at the ten-second boundary. A second rewind
       falls just outside the picture cache and needs the clock index. */
    frames=fc_replay_frames_create(BUDGET);
    fc_watch_history history={0};
    unsigned tick=0;
    for(unsigned t=30;t<=6000;t+=30){
        if(t==3000)continue;
        p.tick=++tick;
        p.previous=history.latest;
        p.elapsed=t;
        fc_watch_remember(&history,tick,t);
        assert(fc_replay_frames_push(frames,&p));
    }
    fc_watch_point first=fc_watch_back(&history,tick,p.elapsed);
    assert(first.tick==149 && first.elapsed==4500);
    assert(fc_replay_frames_find(frames,first.tick)->previous==148);
    fc_watch_point second=fc_watch_back(&history,first.tick,first.elapsed);
    assert(second.tick==99 && second.elapsed==2970);
    assert(!fc_replay_frames_find(frames,second.tick));
    assert(fc_replay_frames_find(frames,100)->previous==99);
    fc_replay_frames_destroy(frames);
}

static void geometry(void){
    static uint8_t indices[FC_PAGE_PIXELS];
    static uint16_t palette[64*256],art[FC_PAGE_PIXELS];
    indices[65535]=42;
    palette[63*256+255]=17;
    hd_texture t={.indices=indices,.palette=palette,.format=HD_INDEXED_8BIT,.rows=64,
                  .slot=HD_MAX_TEXTURES-1,.revision=8,.sheet=3,.serial=9,.original=art};
    hd_draw draws[2]={{.count=3,.shade=HD_INDEXED},{.count=3,.first=3,.shade=HD_SOLID}};
    hd_vertex vertices[6]={0};
    vertices[5].shadow.ids[3]=37;
    uint16_t order[]={1,0};
    float casters[1][8]={{1}},lamps[1][8]={{2}};
    hd_light_walls walls={.panels={{16,32,8,64}},.masks={{1}}};
    hd_camera v={.vertices=vertices,.vertex_count=6,.draws=draws,.draw_count=2,.order=order,
                 .textures=&t,.texture_count=1,
                 .casters=(const float (*)[8])casters,.caster_count=1,
                 .lamps=(const float (*)[8])lamps,.lamp_count=1,.walls=&walls};
    fc_replay_picture p={.tick=1,.main=&v};
    fc_replay_frames *frames=fc_replay_frames_create(BUDGET);
    assert(fc_replay_frames_push(frames,&p));
    size_t one=fc_replay_frames_bytes(frames);
    p.tick=2;
    t.serial++;
    t.in_world=1;
    order[0]=0;
    order[1]=1;
    vertices[5].shadow.ids[3]=0;
    draws[1].alpha=1;
    casters[0][0]=lamps[0][0]=0;
    walls.panels[0][0]=0;
    walls.masks[0][0]=0;
    v.walls=NULL;
    assert(fc_replay_frames_push(frames,&p));
    size_t two=fc_replay_frames_bytes(frames);
    assert(two-one<FC_PAGE_PIXELS);
    const hd_camera *a=fc_replay_frames_find(frames,1)->main;
    const hd_camera *b=fc_replay_frames_find(frames,2)->main;
    assert(a->vertices[5].shadow.ids[3]==37 && !b->vertices[5].shadow.ids[3]);
    assert(a->casters[0][0]==1 && a->lamps[0][0]==2);
    assert(a->walls && a->walls!=&walls && !b->walls);
    assert(a->walls->panels[0][0]==16 && a->walls->masks[0][0]==1);
    assert(hd_camera_draw(a,0)->first==3 && !a->draws[1].alpha && b->draws[1].alpha==1);
    assert(a->textures!=b->textures && a->textures->indices==b->textures->indices);
    assert(a->textures->palette==b->textures->palette && a->textures->serial==9);
    assert(!a->textures->in_world && b->textures->in_world && b->textures->serial==10);
    assert(!a->textures->original && !b->textures->original && b->textures->sheet==3);
    t.revision++;
    indices[65535]=9;
    palette[63*256+255]=31;
    p.tick=3;
    assert(fc_replay_frames_push(frames,&p));
    const hd_texture *old=fc_replay_frames_find(frames,2)->main->textures;
    const hd_texture *newer=fc_replay_frames_find(frames,3)->main->textures;
    assert(old->indices[65535]==42 && old->palette[16383]==17);
    assert(newer->indices[65535]==9 && newer->palette[16383]==31);
    assert(newer->indices!=indices && newer->palette!=palette);
    fc_replay_frames_destroy(frames);

    /* With room for only one picture, a shared page must survive the
       eviction of its previous owner. A new revision takes its place. */
    v.walls=&walls; /* Restore the exact layout measured for picture one. */
    frames=fc_replay_frames_create(one);
    assert(fc_replay_frames_push(frames,&p));
    const uint8_t *shared=fc_replay_frames_find(frames,3)->main->textures->indices;
    p.tick=4;
    assert(fc_replay_frames_push(frames,&p));
    assert(!fc_replay_frames_find(frames,3));
    assert(fc_replay_frames_find(frames,4)->main->textures->indices==shared);
    p.tick=5;
    t.revision++;
    indices[0]=12;
    assert(fc_replay_frames_push(frames,&p) && fc_replay_frames_bytes(frames)==one);
    assert(fc_replay_frames_find(frames,5)->main->textures->indices[0]==12);
    p.tick=6;
    v.lamps=NULL;
    assert(!fc_replay_frames_push(frames,&p));
    v.lamps=(const float (*)[8])lamps;
    t.slot=HD_MAX_TEXTURES;
    assert(!fc_replay_frames_push(frames,&p) && !fc_replay_frames_find(frames,6));
    assert(fc_replay_frames_bytes(frames)==one);
    fc_replay_frames_destroy(frames);
}

/* The two halves decode a packed glyph from the same guest addresses
   with different data, then reuse the arena on the next picture. */
enum { COMMAND=4, INK=64, PIXELS=128, END=PIXELS+FC_PAGE_PIXELS/2 };
static const uint8_t *read_span(void *memory,uint32_t address,size_t n){
    if(address>=END || n>END-address)return NULL;
    return (uint8_t *)memory+address;
}
static void split(void){
    uint8_t ram[END]={0};
    ram[COMMAND+FC_DRAW_COMMAND]=0x84;
    ram[COMMAND+FC_DRAW_FORMAT]=HD_PACKED_4BIT;
    ram[COMMAND+FC_DRAW_PIXELS]=PIXELS;
    ram[COMMAND+FC_DRAW_PALETTE]=INK;
    hd_frame f={.read=read_span,.opaque=ram,.head=COMMAND,.width=1280,.height=720,
                .source_width=640,.source_height=480};
    hd_scene *scene=hd_scene_create(1280);
    fc_replay_frames *frames=fc_replay_frames_create(BUDGET);
    for(unsigned i=1;i<=3;i++){
        f.serial=i;
        f.view=HD_VIEW_LEFT;
        ram[END-1]=0x47;
        assert(hd_scene_decode(scene,&f,NULL)==HD_BUFFERED);
        fc_replay_picture p={.tick=i,.elapsed=i,.left=hd_scene_camera(scene,HD_VIEW_LEFT)};
        assert(!fc_replay_frames_push(frames,&p));
        f.view=HD_VIEW_RIGHT;
        ram[END-1]=0x80+i;
        assert(hd_scene_decode(scene,&f,NULL)==1);
        p.main=hd_scene_camera(scene,HD_VIEW_RIGHT);
        assert(fc_replay_frames_push(frames,&p));
    }
    hd_scene_destroy(scene);
    const fc_replay_picture *first=fc_replay_frames_find(frames,1);
    const fc_replay_picture *last=fc_replay_frames_find(frames,3);
    assert(first->left->textures->slot==first->main->textures->slot);
    assert(first->left->textures->revision==first->main->textures->revision);
    assert(first->left->textures->indices==last->left->textures->indices);
    assert(first->left->textures->indices[65535]==7);
    assert(first->main->textures->indices[65535]==1 && last->main->textures->indices[65535]==3);
    assert(!first->main->order && !last->main->lamps && !last->left->casters);
    assert(first->main->serial==1 && last->left->serial==3);
    fc_replay_frames_destroy(frames);
}

int main(void){
    assert(!fc_replay_frames_create(0));
    fc_replay_frames_destroy(NULL);
    classic();
    timing();
    geometry();
    split();
    puts("PASS replay picture ownership, precise stepping, time and memory limits, texture revisions and split views");
    return 0;
}
