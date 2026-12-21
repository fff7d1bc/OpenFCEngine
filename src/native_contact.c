/* Player collision shapes. Blend affects both the swept quadrilateral
   and the solid bounds. Preserve the different fixed-point scales. */
#include "native_contact.h"

FcFootprint fc_footprint(uint32_t x,uint32_t z,uint32_t rx,uint32_t rz,uint32_t blend) {
    uint32_t width=rx+fc_shift_signed(fc_shift_signed(blend,2)*rx,16);
    uint32_t depth=fc_shift_signed((fc_shift_signed(blend,4)+4096u)*rz,12);
    uint32_t y=174u+fc_shift_signed(0u-154u*blend,16);
    uint32_t center=z+fc_shift_signed(rz*blend,16);
    uint32_t height=294u+fc_shift_signed(0u-358u*blend,17);
    uint32_t padding=fc_shift_signed((65536u-blend)*51u,17);
    uint32_t horizontal=width*width+depth*depth;
    return (FcFootprint){x,y,center,width,depth,height,padding,horizontal,horizontal+height*height};
}

static uint32_t outward(uint32_t d,uint32_t amount) {
    return d>>31?0u-amount:amount;
}
FcContact fc_contact_direction(FcVector delta,uint32_t flags,int within_height,
                               uint32_t radius_x,uint32_t radius_z) {
    uint32_t strength=(flags&0x400u)?0x4000u:0x2400u;
    FcContact c={{outward(delta.x,strength),outward(delta.y,strength),outward(delta.z,strength)},0,0};
    /* Outside the vertical interval, retain all three local components.
       The subsequent rotation can transfer a vertical term into X or Z. */
    if (!within_height) return c;
    c.push.y=0;
    c.inside_x=fc_inside_extent(delta.x,radius_x);
    c.inside_z=fc_inside_extent(delta.z,radius_z);
    if (c.inside_x && c.inside_z) {
        c.push.x=outward(delta.x,strength/2);
        c.push.z=outward(delta.z,strength/2);
    } else if (c.inside_x) c.push.x=0;
    else if (c.inside_z) c.push.z=0;
    return c;
}
