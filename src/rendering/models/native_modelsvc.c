#include "native_modelsvc.h"

uint32_t fc_model_lit_rgb(uint32_t color,uint32_t intensity) {
    uint32_t result=0;
    for (unsigned bit=0;bit<24;bit+=8) {
        uint32_t channel=(color>>bit)&255;
        uint32_t level=32+((intensity*channel)>>12);
        result|=(level>255?255:level)<<bit;
    }
    return result;
}

/* Both vectors lose two low bits before multiplication. Wrap the sum
   before shifting, even for an overflowing product. The last row also
   exposes its Y product and the last bit shifted out. */
FcModelLightRow fc_model_light_row(FcModelVector axis,FcModelVector light) {
    uint32_t x=fc_asr32(axis.x,2)*fc_asr32(light.x,2);
    uint32_t y=fc_asr32(axis.y,2)*fc_asr32(light.y,2);
    uint32_t z=fc_asr32(axis.z,2)*fc_asr32(light.z,2);
    uint32_t sum=x+y+z;
    return (FcModelLightRow){fc_asr32(sum,12),y,(sum>>11)&1};
}

FcModelCross fc_model_cross(uint32_t a,uint32_t b,uint32_t c) {
    int32_t dx=(int16_t)b-(int16_t)a,dy=(int16_t)(b>>16)-(int16_t)(a>>16);
    int32_t ex=(int16_t)c-(int16_t)a,ey=(int16_t)(c>>16)-(int16_t)(a>>16);
    uint32_t first=(uint32_t)dx*(uint32_t)ey,second=(uint32_t)ex*(uint32_t)dy;
    uint32_t determinant=first-second;
    return (FcModelCross){first,second,determinant,determinant>>31};
}

FcModelBillboard fc_model_billboard(FcModelXY center,uint32_t rx,uint32_t ry) {
    uint32_t left=center.x-rx,right=center.x+rx,top=center.y-ry,bottom=center.y+ry;
    return (FcModelBillboard){{{left,top},{right,top},{right,bottom},{left,bottom}}};
}

static uint32_t mirror_component(uint32_t component,uint32_t projection) {
    return (uint32_t)((int32_t)(component*projection)>>11);
}

FcModelVector fc_model_reflect(FcModelVector incident,FcModelVector normal) {
    /* The two narrowing steps straddle the dot product. The output here
       still includes the upper lanes used at the rotation boundary. */
    uint32_t dot=incident.x*normal.x+incident.y*normal.y+incident.z*normal.z;
    uint32_t projection=(uint32_t)((int32_t)dot>>12);
    return (FcModelVector){
        mirror_component(normal.x,projection)-incident.x,
        mirror_component(normal.y,projection)-incident.y,
        mirror_component(normal.z,projection)-incident.z
    };
}

uint32_t fc_glow_samples(uint32_t radius,uint32_t cap,int star) {
    uint32_t desired=star?radius*4:(uint32_t)((int32_t)radius/4)*4;
    if ((int32_t)desired<4) desired=4;
    return (int32_t)(desired-cap)<0?desired:cap;
}

FcGlowPoint fc_glow_quadrant(FcGlowPoint center,FcGlowPoint ray,unsigned quadrant) {
    switch (quadrant&3) {
    case 0: return (FcGlowPoint){center.x+ray.x,center.y+ray.y};
    case 1: return (FcGlowPoint){center.x-ray.y,center.y+ray.x};
    case 2: return (FcGlowPoint){center.x-ray.x,center.y-ray.y};
    default:return (FcGlowPoint){center.x+ray.y,center.y-ray.x};
    }
}

FcGlowStar fc_glow_star(FcGlowPoint center,FcGlowPoint ray,unsigned shift,unsigned quadrant) {
    FcGlowPoint inner={
        (uint32_t)((int32_t)ray.x>>(shift&31)),
        (uint32_t)((int32_t)ray.y>>(shift&31))
    };
    /* Opposite inner endpoints are reused across quadrants. Odd
       quadrants reverse the ordering to match the packet winding. */
    return (FcGlowStar){fc_glow_quadrant(center,ray,quadrant),
                        fc_glow_quadrant(center,inner,1-quadrant),
                        fc_glow_quadrant(center,inner,3-quadrant)};
}
