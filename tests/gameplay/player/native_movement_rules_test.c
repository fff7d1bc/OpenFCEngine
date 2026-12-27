/* Pending contact impulse rules on a small, shared word array. */
#include "gameplay/player/native_movement.h"
#include "gameplay/physics/native_contact.h"
#include "gameplay/physics/native_contactpose.h"
#include <assert.h>

enum { PUSH_X=0, PUSH_Y=4, PUSH_Z=8, VX=12, VY=16, VZ=20, FORCE=24 };
enum Access { READ, WRITE };
static uint32_t words[9];
static struct { enum Access access; uint32_t offset,value; } logbook[16];
static unsigned count;

static void record(enum Access access,uint32_t offset,uint32_t value) {
    assert(count<sizeof logbook/sizeof logbook[0]);
    logbook[count].access=access;
    logbook[count].offset=offset;
    logbook[count].value=value;
    ++count;
}
static uint32_t load(uint32_t offset) {
    assert(offset<sizeof words && offset%4==0);
    uint32_t v=words[offset/4];
    record(READ,offset,v);
    return v;
}
static void store(uint32_t offset,uint32_t value) {
    assert(offset<sizeof words && offset%4==0);
    record(WRITE,offset,value);
    words[offset/4]=value;
}
static const FcImpulseOps vectors={load,store};

static void expect(unsigned i,enum Access access,uint32_t offset,uint32_t value) {
    assert(i<count && logbook[i].access==access);
    assert(logbook[i].offset==offset && logbook[i].value==value);
}

/* Flat ground, no steering, stationary player. Each example starts with
   a single contact along X. Check its contribution before the terrain
   solver can constrain the new position. */
static void stationary_shove(void) {
    FcMotionRequest idle=fc_motion_request(65536,0,0,0,0);
    assert(!idle.force_x && !idle.force_z);

    /* A radial neighbor on the right overlaps by 512 world units.
       Its normalized X is +1 in 16.16. One update spans eight ticks. */
    uint32_t gap=fc_contact_clamp(3584,4096);
    uint32_t radial=fc_fixed_product(65536,2*gap*8);
    assert((int32_t)radial==-8192);
    assert((int32_t)fc_contact_clamp(0,5000)==-4096);

    /* The other model supplies a box instead. With identity rotation,
       moving past the left face contributes no Z, even with zero input. */
    FcContact part=fc_contact_direction((FcVector){-3,0,1},0,1,2,2);
    assert(!part.inside_x && part.inside_z && !part.push.z);
    uint32_t box=part.push.x<<4;
    assert((int32_t)box==-147456);

    const uint32_t pushes[]={0,radial,box};
    const int32_t dx[]={0,-32,-576};
    for (unsigned i=0;i<3;i++) {
        count=0;
        words[PUSH_X/4]=pushes[i];
        words[FORCE/4]=idle.force_x;
        FcImpulseForce axis=fc_impulse_force(&vectors,PUSH_X,&words[FORCE/4],0);
        assert(!axis.before && axis.sum==pushes[i]);
        assert((int32_t)fc_shift_signed(axis.sum,8)==dx[i]);
    }
}

/* A footprint can touch the same wall with several rays. Only the
   first point processed per code contributes, even at a corner. */
static void wall_push(void) {
    uint32_t seen=fc_mark_surface(0,3);
    assert(seen==(1u<<3));
    assert(fc_mark_surface(seen,3)==seen && fc_mark_surface(seen,0)==seen);
    assert(fc_mark_surface(seen,4)==((1u<<3)|(1u<<4)));

    /* A diagonal can cancel before the fixed step is chosen.
       On surface 3 the sums are -3 and -4. Surface 4 uses X minus Z. */
    FcWallProjection small=fc_wall_projection(3,-5,2);
    assert(!small.x && !small.z && !fc_surface_step(small.x));
    FcWallProjection past=fc_wall_projection(3,-6,2);
    assert((int32_t)past.x==-1 && past.z==past.x);
    assert((int32_t)fc_surface_step(past.x)==-0x24000);
    FcWallProjection across=fc_wall_projection(4,2,6);
    assert((int32_t)across.x==-1 && across.z==1);
    assert(fc_surface_step(across.z)==0x24000);

    FcWallProjection along_x=fc_wall_projection(1,7,9);
    FcWallProjection along_z=fc_wall_projection(2,7,9);
    assert(along_x.x==7 && along_x.z==0 && along_z.x==0 && along_z.z==9);
    FcWallProjection sum=fc_wall_projection(3,INT32_MAX,1);
    FcWallProjection difference=fc_wall_projection(4,INT32_MIN,1);
    assert((int32_t)sum.x==-536870912 && sum.z==sum.x);
    assert(difference.x==536870911 && (int32_t)difference.z==-536870911);
}

static void reductions(void) {
    /* The caller has already captured X. Its old slot must not be read
       again during the in-place reduction. The next reduction affects
       the amount added to force and leaves the pending vector intact. */
    count=0;
    words[PUSH_X/4]=99;
    words[PUSH_Y/4]=7;
    words[PUSH_Z/4]=UINT32_MAX;
    words[FORCE/4]=100;
    fc_impulse_airborne(&vectors,PUSH_X,0u-5);
    expect(0,READ,PUSH_Y,7);
    expect(1,WRITE,PUSH_X,0u-3);
    expect(2,READ,PUSH_Z,UINT32_MAX);
    expect(3,WRITE,PUSH_Y,3);
    expect(4,WRITE,PUSH_Z,UINT32_MAX);
    FcImpulseForce axis=fc_impulse_force(&vectors,PUSH_X,&words[FORCE/4],1);
    expect(5,READ,PUSH_X,0u-3);
    assert(words[FORCE/4]==100 && count==6 && axis.before==100 && axis.contribution==0u-2 && axis.sum==98);
    assert(words[PUSH_X/4]==0u-3);

    static const int32_t samples[][3]={
        {INT32_MIN,-1073741824,-536870912},{-5,-3,-2},{-1,-1,-1},{0,0,0},
        {1,0,0},{7,3,1},{INT32_MAX,1073741823,536870911}
    };
    for (unsigned i=0;i<sizeof samples/sizeof samples[0];++i) {
        for (int airborne=0;airborne<=1;++airborne) {
            for (int reduced=0;reduced<=1;++reduced) {
                count=0;
                words[PUSH_X/4]=(uint32_t)samples[i][0];
                if (airborne) fc_impulse_airborne(&vectors,PUSH_X,words[PUSH_X/4]);
                axis=fc_impulse_force(&vectors,PUSH_X,&words[FORCE/4],reduced);
                assert((int32_t)words[PUSH_X/4]==samples[i][airborne]);
                assert((int32_t)axis.contribution==samples[i][airborne+reduced]);
            }
        }
    }
}

static void overlap(void) {
    /* Output one component ahead. Each new sum becomes the next input. */
    count=0;
    words[PUSH_X/4]=0u-5;
    words[PUSH_Y/4]=10;
    words[PUSH_Z/4]=20;
    words[VX/4]=30;
    const uint32_t expected[]={7,23,41};
    for (unsigned i=0;i<3;i++) {
        uint32_t dst=PUSH_Y+4*i;
        FcImpulseForce axis=fc_impulse_force(&vectors,PUSH_X+4*i,&words[dst/4],1);
        assert(axis.sum==expected[i]);
        store(dst,axis.sum);
    }
    assert(count==6);
    expect(2,READ,PUSH_Y,7);
    expect(4,READ,PUSH_Z,23);

    words[PUSH_X/4]=(uint32_t)INT32_MIN;
    FcImpulseForce same=fc_impulse_force(&vectors,PUSH_X,&words[PUSH_X/4],0);
    assert(same.before==0x80000000u && same.contribution==same.before && same.sum==0);
}

static void damping(void) {
    /* +292 loses 36 and survives at 256. +293 loses 36 and produces
       two Y stores. Neither negative Y nor horizontal speed is clamped. */
    static const struct { int32_t y,damped; int clear; } cases[]={
        {292,256,0},{293,257,1},{-293,-257,0},{-7,-7,0},{0,0,0},
        {INT32_MAX,1879048192,1},{INT32_MIN,-1879048192,0}
    };
    for (unsigned i=0;i<sizeof cases/sizeof cases[0];++i) {
        count=0;
        words[PUSH_X/4]=1;
        words[PUSH_Y/4]=2;
        words[PUSH_Z/4]=3;
        words[VX/4]=293;
        words[VY/4]=(uint32_t)cases[i].y;
        words[VZ/4]=0u-17;
        FcImpulseZ z=fc_impulse_damp(&vectors,PUSH_X,VX);
        expect(0,READ,VX,293);
        expect(1,WRITE,VX,257);
        expect(2,READ,VY,(uint32_t)cases[i].y);
        expect(3,WRITE,VY,(uint32_t)cases[i].damped);
        unsigned next=4;
        if (cases[i].clear) expect(next++,WRITE,VY,0);
        expect(next++,READ,VZ,0u-17);
        expect(next++,WRITE,PUSH_Z,0);
        expect(next++,WRITE,PUSH_Y,0);
        expect(next++,WRITE,PUSH_X,0);
        assert(count==next && words[VZ/4]==0u-17);
        assert(z.before==0u-17 && z.loss==0u-2 && z.remaining==0u-15);
    }
}

int main(void) {
    stationary_shove();
    wall_push();
    reductions();
    overlap();
    damping();
    return 0;
}
