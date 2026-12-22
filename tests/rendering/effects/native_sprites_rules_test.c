/* Registry decisions, cell order and placement without a PC image. */
#include "rendering/effects/native_sprites.h"
#include <assert.h>

static unsigned reads;
static uint32_t now;
static uint8_t flags;

static uint32_t read_clock(void) {
    reads=reads*10+2;
    return now;
}

static uint8_t read_flags(uint32_t node) {
    assert(node==7);
    reads=reads*10+1;
    return flags;
}

static void lifetime(void) {
    static const int32_t ticks[]={INT32_MIN,-17,-1,0,1,16,INT32_MAX};
    for (unsigned i=0;i<sizeof ticks/sizeof *ticks;i++) {
        now=(uint32_t)ticks[i];
        for (unsigned j=0;j<sizeof ticks/sizeof *ticks;j++) {
            int32_t duration=ticks[j];
            int64_t end=duration<0?duration:(int64_t)ticks[i]+duration;
            reads=0;
            uint32_t deadline=fc_sprite_deadline(duration,read_clock);
            assert(deadline==(uint32_t)end && reads==(duration<0?0u:2u));

            int32_t expiry=ticks[j];
            int expired=expiry>=0 && expiry<=ticks[i];
            assert(fc_sprite_permanent(expiry)==(expiry<0));
            assert(fc_sprite_expired(expiry,ticks[i])==expired);
            for (unsigned bits=0;bits<256;bits++) {
                reads=0;
                flags=(uint8_t)bits;
                enum FcSpriteVisit step=fc_sprite_visit(7,expiry,read_flags,read_clock);
                if (expiry<0) assert(step==FC_SPRITE_STOP_CELL && !reads);
                else if (bits&64) assert(step==FC_SPRITE_STOP_CELL && reads==1);
                else assert(step==(expired?FC_SPRITE_RELEASE:FC_SPRITE_KEEP) && reads==12);
            }
        }
    }
}

static uint32_t next_link(uint32_t node) {
    assert(node>=1 && node<=3);
    reads=reads*10+node;
    return node==3?0:node+1;
}

static void cells(void) {
    reads=0;
    FcSpriteCursor cursor=fc_sprite_find(0,7,next_link);
    assert(!cursor.previous && !cursor.current && !reads);
    for (unsigned target=0;target<=4;target++) {
        reads=0;
        cursor=fc_sprite_find(1,target,next_link);
        unsigned hit=target>=1 && target<=3?target:0;
        assert(cursor.current==hit && cursor.previous==(hit?target-1:3));
        assert(reads==(hit==1?0u:hit==2?1u:hit==3?12u:123u));
    }
    assert(fc_sprite_cell(0x1ffff,0x1ffff,11)==0);
    assert(fc_sprite_cell(0x20000,0x40000,11)==13);
    assert(fc_sprite_cell(-1,0x20000,11)==(uint32_t)-10);
    assert(fc_sprite_cell(0,-131073,11)==(uint32_t)-2);
    assert(fc_sprite_cell(0x40000,0x20000,UINT32_MAX)==UINT32_MAX);
    for (int i=INT16_MIN;i<=INT16_MAX;i++) {
        assert(fc_sprite_move(i,(uint32_t)i)==FC_SPRITE_STAY);
        assert(fc_sprite_move(i,(uint32_t)i+65536)==(i<0?FC_SPRITE_ATTACH:FC_SPRITE_RELINK));
        assert(fc_sprite_animated(i)==(i<0));
    }
    assert(!fc_sprite_animated(0x8000));
}

/* Floor division by sixteen, independent of signed right shift. */
static uint32_t quantize(int64_t v) {
    return (uint32_t)(v/16-(v%16<0));
}

static void geometry(int32_t width,int32_t height) {
    int64_t delta=(int64_t)height-width;
    if (delta>INT32_MAX) delta-=INT64_C(1)<<32;
    if (delta<INT32_MIN) delta+=INT64_C(1)<<32;
    FcSpriteBound bound=fc_sprite_bound(width,height);
    assert(bound.delta==(uint32_t)delta);
    assert(bound.bound==(uint32_t)(height-(delta<0?delta:0)));
    FcSpriteXZ half=fc_sprite_halves(width,height);
    assert(half.x==(uint32_t)(height/2) && half.z==(uint32_t)(width/2));
    uint32_t x=quantize(height/2),z=quantize(width/2);
    FcSpriteXZ points[5];
    fc_sprite_quad(width,height,points);
    assert(!points[0].x && !points[0].z);
    assert(points[1].x==0u-x && points[1].z==z);
    assert(points[2].x==x && points[2].z==z);
    assert(points[3].x==x && points[3].z==0u-z);
    assert(points[4].x==0u-x && points[4].z==0u-z);
    FcSpriteBillboard box=fc_sprite_billboard(width,height,width,height);
    assert(box.x==quantize(width)%8192 && box.z==quantize(height)%8192);
    assert(box.width==quantize(width) && box.height==quantize(height));
}

static void placement(void) {
    for (int i=INT8_MIN;i<=INT8_MAX;i++) {
        FcSpriteFloor floor=fc_sprite_floor(i);
        assert(floor.query==(i!=-3));
        if (floor.query) assert(floor.layer==(i==0?-1:i==1?-2:i-2));
        else assert(!floor.layer);
    }
    static const int32_t lengths[]={INT32_MIN,-65539,-33,-31,-1,0,1,31,33,0x20000,INT32_MAX};
    for (unsigned i=0;i<sizeof lengths/sizeof *lengths;i++)
        for (unsigned j=0;j<sizeof lengths/sizeof *lengths;j++)
            geometry(lengths[i],lengths[j]);
}

int main(void) {
    lifetime();
    cells();
    placement();
    return 0;
}
