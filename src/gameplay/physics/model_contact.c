/* A contact first passes the broad radial test. A model may then ask
   for one or both participants' individual box masks, ordered by part. */
#include "model_contact.h"
#include "rewrite_contact_layout.h"
#include "rewrite_terrain_layout.h"
#include "native_contactpose.h"
#include "floor.h"
#include "math/native_geometry.h"
#include "platform/records.h"

typedef struct {
    uint32_t first,count,stride;
} Boxes;

static uint32_t signed_half(uint32_t key) {
    return (uint32_t)(int16_t)fc_get_u16(key);
}

static Boxes model_boxes(uint32_t instance,uint32_t model) {
    uint32_t table=fc_get_u32(model+PC_MODEL_CONTACT_BOXES);
    uint32_t frame=signed_half(instance+PC_SHAPE_FRAME);
    return (Boxes){pc_contact_boxes(table,frame),fc_get_u32(table+PC_BOX_COUNT),
                   fc_get_u32(table+PC_BOX_STRIDE)};
}

static int contains(uint32_t box,const uint32_t point[3],uint32_t radius) {
    for (unsigned i=0;i<3;i++) {
        uint32_t center=signed_half(box+PC_BOX_CENTER+2*i);
        uint32_t extent=signed_half(box+PC_BOX_EXTENT+2*i);
        if (!fc_contact_point_axis(point[i],center,extent,radius)) return 0;
    }
    return 1;
}

static uint32_t radial_contact(enum FcBoxModels side,Boxes boxes,uint32_t instance,uint32_t other) {
    uint32_t pose[12],inverse[12],center[3],point[3];
    memcpy(pose,fc_game_pointer(instance+PC_SHAPE_BASIS),sizeof pose);
    memcpy(center,fc_game_pointer(other+PC_SHAPE_X),sizeof center);
    fc_invert_pose(pose,inverse);
    fc_local_point(inverse,center,point);
    uint32_t radius=fc_get_u32(other+PC_SHAPE_VOLUME_RADIUS);
    for (unsigned i=fc_contact_first_box(boxes.count);i<boxes.count;i++) {
        if (contains(boxes.first+i*boxes.stride,point,radius))
            return fc_contact_single_hit(side,i);
    }
    return 0;
}

/* Project the half axes and center of a box together. Test its open
   intervals in the other model's coordinates before converting back. */
static void project_box(const uint32_t relative[12],uint32_t box,FcContactInterval bounds[3]) {
    uint32_t axes[12]={0},rotated[12];
    for (unsigned i=0;i<3;i++) {
        axes[4*i]=signed_half(box+PC_BOX_EXTENT+2*i)<<4;
        axes[9+i]=signed_half(box+PC_BOX_CENTER+2*i)<<4;
    }
    fc_transform_points(relative,axes,rotated,4);
    for (unsigned i=0;i<3;i++) {
        uint32_t center=relative[9+i]+rotated[9+i];
        FcVector radii={rotated[i],rotated[3+i],rotated[6+i]};
        bounds[i]=fc_contact_interval(center,radii);
    }
}

static int intersects(uint32_t box,const FcContactInterval bounds[3]) {
    for (unsigned i=0;i<3;i++) {
        uint32_t center=signed_half(box+PC_BOX_CENTER+2*i);
        uint32_t extent=signed_half(box+PC_BOX_EXTENT+2*i);
        if ((int32_t)bounds[i].upper<=(int32_t)(center-extent) ||
            (int32_t)bounds[i].lower>=(int32_t)(center+extent)) return 0;
    }
    return 1;
}

static uint32_t projected_parts(const uint32_t relative[12],uint32_t box,Boxes other) {
    FcContactInterval bounds[3];
    project_box(relative,box,bounds);
    uint32_t mask=0;
    for (unsigned i=fc_contact_first_box(other.count);i<other.count;i++)
        if (intersects(other.first+i*other.stride,bounds)) mask|=fc_contact_projection_bit(i);
    return mask;
}

static void relative_pose(uint32_t first,uint32_t second,uint32_t relative[12]) {
    uint32_t origin[12],reference[12],inverse[9];
    memcpy(origin,fc_game_pointer(first+PC_SHAPE_BASIS),sizeof origin);
    memcpy(reference,fc_game_pointer(second+PC_SHAPE_BASIS),sizeof reference);
    for (unsigned i=9;i<12;i++) origin[i]-=reference[i];
    fc_transpose(reference,inverse);
    fc_transform_points(inverse,origin,relative,4);
}

static uint32_t mutual_contacts(uint32_t first,uint32_t second,Boxes a,Boxes b) {
    /* The projection mask has one bit per part. Multi-part models
       reserve box zero as an envelope, never a contact on its own. */
    uint32_t forward[32]={0},candidates=0,relative[12];
    if (a.count>32 || b.count>32) return 0;
    relative_pose(first,second,relative);
    unsigned start=fc_contact_first_box(a.count);
    for (unsigned i=start;i<a.count;i++) {
        forward[i]=projected_parts(relative,a.first+i*a.stride,b);
        candidates|=forward[i];
    }
    if (!candidates) return 0;

    /* Invert the quantized transform. Rebuilding it from the original
       poses moves some edge contacts by one fixed-point unit. */
    uint32_t inverse[12],hits=0;
    fc_invert_pose(relative,inverse);
    for (unsigned j=fc_contact_first_box(b.count);j<b.count;j++) {
        if (!(candidates&fc_contact_projection_bit(j))) continue;
        uint32_t reverse=projected_parts(inverse,b.first+j*b.stride,a);
        for (unsigned i=start;i<a.count;i++) {
            if (!(reverse&fc_contact_projection_bit(i))) continue;
            uint32_t shift=fc_contact_part_shift(FC_BOXES_SECOND,j);
            hits|=fc_contact_confirm_pair(forward[i],i,j,shift).hits;
        }
    }
    return hits;
}

static uint32_t boxed_model(uint32_t instance) {
    uint32_t model=fc_get_u32(instance+PC_SHAPE_MODEL);
    if (!model || !(fc_get_u32(model+PC_MODEL_CONTACT_FLAGS)&PC_MODEL_HAS_BOXES)) return 0;
    return model;
}

uint32_t fc_model_overlap(uint32_t first,uint32_t second) {
    uint32_t a=boxed_model(first),b=boxed_model(second);
    if (!a && !b) return FC_FIRST_RADIAL|FC_SECOND_RADIAL;
    if (!a) return radial_contact(FC_BOXES_SECOND,model_boxes(second,b),second,first);
    if (!b) return radial_contact(FC_BOXES_FIRST,model_boxes(first,a),first,second);
    return mutual_contacts(first,second,model_boxes(first,a),model_boxes(second,b));
}

/* Aircraft use a separate signed, bilinear height field. Round each
   row before blending the two rows. The last row index is inclusive. */
static uint32_t flight_row(uint32_t p,uint32_t fraction) {
    uint32_t left=(uint32_t)(int8_t)fc_get_u8(p)<<8;
    uint32_t right=(uint32_t)(int8_t)fc_get_u8(p+1)<<8;
    return left+fc_flight_blend(left,right,fraction);
}

uint32_t fc_flight_height(uint32_t position) {
    uint32_t origin=fc_get_u32(PC_FLIGHT_FIELD_ORIGIN),stride=fc_get_u32(PC_FLIGHT_FIELD_STRIDE);
    uint32_t z=fc_get_u32(position+8)-origin,x=fc_get_u32(position)-origin;
    uint32_t column=fc_shift_signed(z,14),row=fc_shift_signed(x,14);
    if ((int32_t)column<0 || (int32_t)column>(int32_t)(stride-2) ||
        (int32_t)row<0 || (int32_t)row>(int32_t)fc_get_u32(PC_FLIGHT_FIELD_LAST_ROW)) return 0x8000;
    uint32_t start=fc_get_u32(PC_FLIGHT_FIELD)+row*stride+column;
    uint32_t a=flight_row(start,z&0x3fff),b=flight_row(start+stride,z&0x3fff);
    return a+fc_flight_blend(a,b,x&0x3fff);
}
