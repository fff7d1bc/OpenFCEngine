/* Reference points use 16.16 units. The same record can hold a source,
   a destination, or both. Preserve the observed order on overlap. */
#include <assert.h>
#include <stddef.h>
#include <string.h>
#include "math/native_geometry.h"

enum { UNIT=65536, LATERAL=65504 };

static void orientations(void) {
    /* A unit perpendicular uses only this packed reciprocal square root. */
    const uint16_t roots[FC_ROOT_COUNT]={[256]=0xffe9};
    const uint32_t up[]={0,UNIT,0},forward[]={0,0,UNIT};
    const uint32_t upright[]={LATERAL,0,0, 0,LATERAL,0, 0,0,UNIT};
    const uint32_t from_up[]={LATERAL,0,0, 0,UNIT,0, 0,0,LATERAL};
    const uint32_t side[]={0,-LATERAL,0, LATERAL,0,0, 0,0,UNIT};
    uint32_t basis[9];
    fc_orientation(FC_FORWARD_UP,forward,up,basis,roots);
    assert(!memcmp(basis,upright,sizeof basis));
    fc_orientation(FC_FORWARD,forward,NULL,basis,roots);
    assert(!memcmp(basis,upright,sizeof basis));
    fc_orientation(FC_UP_HEADING,up,forward,basis,roots);
    assert(!memcmp(basis,from_up,sizeof basis));
    fc_orientation(FC_SIDE_AXIS,forward,NULL,basis,roots);
    assert(!memcmp(basis,side,sizeof basis));
    /* Parallel axes leave the perpendicular at zero without a lookup. */
    fc_orientation(FC_FORWARD_UP,up,up,basis,NULL);
    assert(!memcmp(basis,(uint32_t[]){0,0,0, 0,0,0, 0,UNIT,0},sizeof basis));

    uint32_t x[]={UNIT,0,0};
    fc_cross(x,up,x);
    assert(!x[0] && !x[1] && !x[2]); /* X was overwritten before computing Z. */
}

static void transforms(void) {
    const uint32_t identity[]={UNIT,0,0, 0,UNIT,0, 0,0,UNIT};
    const uint32_t point[]={UNIT,2*UNIT,3*UNIT};
    uint32_t matrix[9];
    memcpy(matrix,identity,sizeof matrix);
    fc_transform_points(matrix,point,matrix+1,1);
    assert(!memcmp(matrix+1,point,sizeof point));
    memcpy(matrix,identity,sizeof matrix);
    fc_transform_point(matrix,point,matrix+1);
    assert(matrix[1]==UNIT && matrix[2]==3*UNIT && matrix[3]==6*UNIT);
    /* Each point in a batch can observe a preceding output. */
    uint32_t points[]={1,2,3, 4,5,6, 7,8,9};
    fc_transform_points(identity,points,points+3,2);
    assert(!memcmp(points,points+6,3*sizeof *points));
    fc_transform_points(NULL,NULL,NULL,0);
    fc_transform_points(NULL,NULL,NULL,UINT32_MAX);

    uint32_t transposed[]={1,2,3, 4,5,6, 7,8,9};
    fc_transpose(transposed,transposed);
    assert(!memcmp(transposed,(uint32_t[]){1,4,7, 4,5,8, 7,8,9},sizeof transposed));
    uint32_t pose[]={UNIT,0,0, 0,UNIT,0, 0,0,UNIT, -3,4,7};
    fc_invert_pose(pose,pose);
    assert(!memcmp(pose,identity,sizeof identity));
    assert(pose[9]==3 && pose[10]==0u-4 && pose[11]==0u-7);
}

static void distances(void) {
    const uint32_t offset[]={256,0,256},zero[]={0,0,0};
    assert(fc_vector_length(offset)==362);
    assert(fc_separation(offset,zero)==320);
    assert(fc_ground_distance(offset,zero)==384);
    assert(fc_ground_distance((uint32_t[]){0x80000000u,1,0},zero)==0xc0000000u);
    const int32_t cases[][3]={
        {0,0,0},{-1,1,-UNIT},{511,511,65535},{512,512,UNIT},{513,512,65664},
        {0x800000,0x800000,UNIT},{-0x800001,0x800000,-65544}
    };
    for (unsigned i=0;i<sizeof cases/sizeof *cases;i++) {
        uint32_t point[]={(uint32_t)cases[i][0],0,0};
        assert(fc_guidance(point)==(uint32_t)cases[i][1]);
        assert(point[0]==(uint32_t)cases[i][2] && !point[1] && !point[2]);
    }
    uint32_t planar[]={0,2*UNIT,17};
    assert(fc_planar(planar)==2*UNIT && !planar[0] && planar[1]==UNIT && planar[2]==17);
    fc_scale_point(planar,UNIT/2,FC_SCALE_XYZ);
    assert(planar[1]==UNIT/2 && planar[2]==8);
}

static void motion(void) {
    uint32_t base[]={10,20,30};
    const uint32_t direction[]={-1,3,7};
    fc_step(base,direction,UNIT/2,base,FC_STEP_COARSE);
    assert(base[0]==8 && base[1]==20 && base[2]==32);
    fc_step(base,direction,UNIT/2,base,FC_STEP_FULL);
    assert(base[0]==7 && base[1]==21 && base[2]==35);
    uint32_t listener[]={0,0,0,0,123};
    fc_listener_pose(base,0u-4097,listener);
    assert(!memcmp(base,listener,sizeof base) && listener[3]==UINT32_MAX);
    fc_listener_pose(base,0u-4095,listener);
    assert(listener[3]==1);
    fc_listener_pose(base,INT32_MAX,listener);
    assert(listener[3]==UINT32_MAX && listener[4]==123);
}

int main(void) {
    orientations();
    transforms();
    distances();
    motion();
    return 0;
}
