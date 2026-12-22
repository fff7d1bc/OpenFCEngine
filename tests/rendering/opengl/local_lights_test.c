#include "rendering/opengl/local_lights.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void fire_sources(void){
    /* A stopped wreck can leave visible particles. An active wreck
       already has a light at the tip. IDs alone cannot identify jets. */
    assert(!fc_light_flame_leaves(117,0,0));
    assert(fc_light_flame_leaves(117,0,1));
    assert(!fc_light_flame_leaves(117,1,1));
    for(unsigned id=0;id<=UINT8_MAX;id++){
        for(unsigned stopped=0;stopped<=1;stopped++){
            assert(fc_light_flame_leaves(id,0,stopped)==(id==117 && stopped));
            assert(fc_light_flame_leaves(id,1,stopped)==(id==40 || id==45));
        }
    }

    /* The tip is 801 units below the road. A higher leaf exposes it to
       the road without moving the tip. The cap excludes a higher deck. */
    const int32_t tip=-801;
    int rise=fc_light_plume_rise(0,tip,tip-1);
    assert(!rise);
    rise=fc_light_plume_rise(rise,tip,-1);
    assert(rise==800 && !fc_light_faces_eye(1,tip,1,1,rise));
    assert(fc_light_plume_rise(rise,tip,-2)==rise);
    rise=fc_light_plume_rise(rise,tip,0);
    assert(rise==801 && fc_light_faces_eye(1,tip,1,1,rise));
    assert(fc_light_plume_rise(rise,tip,222)==1023);
    assert(fc_light_plume_rise(rise,tip,223)==1024);
    rise=fc_light_plume_rise(rise,tip,224);
    assert(rise==1024 && !fc_light_faces_eye(1,-1025,1,1,rise));
    assert(fc_light_plume_rise(0,INT32_MIN,INT32_MAX)==1024);
    assert(fc_light_plume_rise(0,INT32_MAX,INT32_MIN)==0);
}

static void flame_overlap(void){
    struct fc_light_pass pass={0};
    struct fc_light_position p={0};
    const uint32_t hot=0x0080ff00,white=0x7f7f7f00;
    fc_light_record(&pass,FC_LIGHT_TRAIL,p,0,0x00308000);
    struct fc_light_source shot=pass.sources[0];
    /* A stronger flame crossing a weak tracer must leave the tracer intact. */
    p.x=5200;
    fc_light_record(&pass,FC_LIGHT_FLAME,p,0,hot);
    assert(pass.count==2 && !memcmp(&shot,pass.sources,sizeof shot));
    p.z=4096;
    fc_light_record(&pass,FC_LIGHT_FLAME,p,0,0x003c7800);
    assert(pass.count==2 && pass.sources[1].center.z==0);
    p.z=FC_TILE_UNITS;
    fc_light_record(&pass,FC_LIGHT_FLAME,p,0,hot);
    assert(pass.count==3 && pass.sources[2].center.z==FC_TILE_UNITS);
    p.x=-2*FC_TILE_UNITS;
    fc_light_record(&pass,FC_LIGHT_BURN,p,0,white);
    assert(pass.count==3);
    fc_light_record(&pass,FC_LIGHT_BURN,p,4096,white);
    p.y+=1600;
    fc_light_record(&pass,FC_LIGHT_BURN,p,4096,0x00204000);
    assert(pass.count==4 && pass.sources[3].center.y==0);
    assert(pass.sources[3].reach>2*FC_TILE_UNITS);
}

static void flame_receivers(void){
    /* A road 801 units above a settled tip. Check both windings,
       a short flame, a ramp, a vertical wall and a separate deck. */
    for(int sign=-1;sign<=1;sign+=2){
        float ny=2.f*sign,below=-801*ny;
        assert(!fc_light_faces_eye(sign,below,4,ny,0));
        assert(!fc_light_faces_eye(sign,below,4,ny,800));
        assert(fc_light_faces_eye(sign,below,4,ny,801));
        assert(fc_light_faces_eye(sign,below,5,ny,1024));
        assert(!fc_light_faces_eye(sign,below,4,0,1024));
        assert(!fc_light_faces_eye(sign,below,4,-ny,1024));
        assert(!fc_light_faces_eye(sign,-4096*ny,4,ny,1024));
        assert(fc_light_faces_eye(sign,-256*ny,4,ny,0));
        assert(!fc_light_faces_eye(sign,-257*ny,4,ny,0));
        assert(fc_light_faces_eye(sign,801*ny,4,ny,0));
    }
}

int main(void){
    fire_sources();
    flame_receivers();
    flame_overlap();
    struct fc_light_pass pass={0};
    struct fc_light_position p={0};
    const uint32_t white=0x7f7f7f00;
    fc_light_record(&pass,FC_LIGHT_GLOW,p,0,white);
    fc_light_record(&pass,FC_LIGHT_BEACON,p,0,0x000003ff);
    assert(pass.count==0);

    fc_light_record(&pass,FC_LIGHT_BEACON,p,0,0x00007f00);
    struct fc_light_source *first=pass.sources;
    assert(pass.count==1 && first->rgb[0]>0 && first->rgb[1]==0 && first->rgb[2]==0);
    p.z=64;
    fc_light_record(&pass,FC_LIGHT_FLASH,p,0,white);
    fc_light_record(&pass,FC_LIGHT_TRAIL,p,0,0x40404000);
    assert(pass.count==1 && first->kind==FC_LIGHT_FLASH && first->center.z==64);
    assert(first->rgb[0]>first->rgb[1] && first->rgb[1]>first->rgb[2] && first->rgb[2]>0);

    for(unsigned i=1;i<FC_LIGHT_LIMIT;i++){
        p.x=i*FC_TILE_UNITS;
        fc_light_record(&pass,FC_LIGHT_GLOW,p,FC_TILE_UNITS,i==1?0x08080800:white);
    }
    assert(pass.count==FC_LIGHT_LIMIT);
    p.x+=FC_TILE_UNITS;
    fc_light_record(&pass,FC_LIGHT_BEACON,p,0,0x04000000);
    assert(first[1].center.x==FC_TILE_UNITS);
    fc_light_record(&pass,FC_LIGHT_WIDE_GLOW,p,INT32_MAX,white);
    assert(pass.count==FC_LIGHT_LIMIT && first[1].center.x==p.x);
    assert(first[1].reach>FC_TILE_UNITS && first[1].reach<4*FC_TILE_UNITS);
    struct fc_light_pass full=pass;
    p.x+=FC_TILE_UNITS;
    fc_light_record(&pass,FC_LIGHT_BURN,p,8192,white);
    fc_light_record(&pass,FC_LIGHT_FLAME,p,0,0x0080ff00);
    assert(!memcmp(&pass,&full,sizeof pass));
    puts("Local light colour, overlap, flame path and camera budget PASS");
}
