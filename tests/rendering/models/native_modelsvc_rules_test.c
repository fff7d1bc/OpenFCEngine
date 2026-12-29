/* Geometry and command decoding shared by terrain and the wider view. */
#include "rendering/models/native_modelsvc.h"
#include "rendering/view/native_projection.h"
#include "rendering/models/rewrite_model_layout.h"
#include <assert.h>

static void commands(void) {
    for (unsigned word=0;word<65536;word++) {
        FcModelCommand c=fc_model_command(word|0xdead0000u);
        assert(c.shape==word/256%16);
        assert(fc_model_shade(word)==(word>>4&7));
        assert(c.group_mask==1u<<(word/4096%8));
        assert(c.reflected==(word>=32768));
    }
}

static void clipping(void) {
    for (unsigned shape=0;shape<16;shape++) {
        assert(fc_model_known_primitive(shape)==(shape>=3 && shape<=8));
        for (unsigned code=0;code<256;code++) {
            int visible=shape==3 || shape==4 ? code==192 :
                        shape>=5 && shape<=8 && code%2==0;
            assert(fc_model_visible(shape,code)==visible);
        }
    }
    /* No vertex inside both axes. The two vertices still admit the face. */
    for (unsigned split=0;split<=1;split++) {
        unsigned center=fc_projection_center(split);
        unsigned x=fc_projection_code(0,1920,center,0);
        unsigned y=fc_projection_code(center*2,0,center,0);
        assert(x==64 && y==128);
        assert(fc_model_visible(3,x|y) && fc_model_visible(4,x|y));
        assert(!fc_model_visible(3,x|y|1) && !fc_model_visible(4,x|y|2));
    }
}

static uint32_t floor_quotient(int64_t value,int divisor) {
    return (uint32_t)(value/divisor-(value%divisor<0));
}

static void pose_selection(void) {
    for (unsigned byte=0;byte<256;byte++) {
        assert(fc_model_last_part(byte)==(byte>=128));
        uint32_t features=(byte<<24)|0x00ffffff;
        assert(fc_model_geometry_path(features)==(byte&2?FC_MODEL_PARTS:FC_MODEL_RIGID));
    }
    /* The fixed box and an active pose channel can coexist. A new
       resource feature read can select rigid geometry after clipping. */
    uint32_t features=PC_MODEL_ARTICULATED|PC_MODEL_HAS_CHANNELS;
    assert(fc_model_geometry_path(features)==FC_MODEL_PARTS);
    assert(fc_model_sample(FC_MODEL_MOVE_X,0,10,7).index==17);
    assert(fc_model_geometry_path(features^PC_MODEL_ARTICULATED)==FC_MODEL_RIGID);
    assert(pc_contact_boxes(0x1000,-2)==0xfe8);
    assert(pc_model_frame_offset(-2)==0xfffffffcu);
    assert(pc_model_frame_offset(2)==12);

    static const FcModelComponent components[]={
        FC_MODEL_MOVE_X,FC_MODEL_MOVE_Y,FC_MODEL_MOVE_Z,
        FC_MODEL_TURN_X,FC_MODEL_TURN_Y,FC_MODEL_TURN_Z
    };
    static const unsigned masks[]={32,16,8,4,2,1};
    static const uint16_t fields[]={0,1,32767,32768,65535};
    for (unsigned flags=0;flags<256;flags++)
    for (unsigned i=0;i<6;i++)
    for (unsigned j=0;j<sizeof fields/sizeof *fields;j++) {
        int raw=fields[j],signed_value=raw>=32768?raw-65536:raw;
        assert(pc_model_component_offset(components[i])==8+2*i);
        FcModelSample sample=fc_model_sample(components[i],flags,raw,-2);
        assert(sample.selector==masks[i]);
        if (flags&masks[i]) {
            assert(!sample.indexed && sample.constant==(uint32_t)signed_value);
        } else {
            assert(sample.indexed && sample.index==(uint32_t)(raw-2));
        }
    }
}

static void depths(void) {
    const int z[]={-32768,-1029,-17,-3,-1,0,1,7,16,1029,4095,32767};
    unsigned n=sizeof z/sizeof *z;
    for (unsigned i=0;i<n;i++) for (unsigned j=0;j<n;j++) {
        int a=z[i],b=z[j];
        for (unsigned k=0;k<n;k++) for (unsigned l=0;l<n;l++) {
            int c=z[k],d=z[l];
            assert(fc_model_triangle_depth(a,b,c)==floor_quotient(5*(a+b+c)+a,16));
            assert(fc_model_quad_depth(a,b,c,d)==floor_quotient(a+b+c+d,4));
        }
    }
}

int main(void) {
    commands();
    pose_selection();
    clipping();
    depths();
    return 0;
}
