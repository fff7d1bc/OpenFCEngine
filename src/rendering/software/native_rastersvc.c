/* Independent software span rules. The format is selected before drawing. */
#include "native_rastersvc.h"
#include <math.h>
#include <string.h>

void fc_raster_add_rgb565(uint8_t *pixels,uint32_t count,uint32_t gb,uint32_t red,
                          uint32_t gb_step,uint32_t red_step) {
    /* Blue advances in the low half. Its carry contributes to green.
       Independent pixel coordinates let the compiler blend several at once. */
    for (uint32_t i=0;i<count;i++) {
        uint32_t shade=gb+i*gb_step;
        FcRasterChannels gain={(shade>>10)&63u,shade>>26,(red+i*red_step)>>26};
        uint16_t color;
        memcpy(&color,pixels+2*i,sizeof color);
        color=(uint16_t)fc_raster_combine(color,gain,1,0);
        memcpy(pixels+2*i,&color,sizeof color);
    }
}

uint32_t fc_raster_half(uint32_t source,uint32_t destination,unsigned wide) {
    unsigned red=wide?11:10;
    unsigned green=wide?63:31;
    uint32_t blue=((source&31u)+(destination&31u))>>1;
    uint32_t middle=(((source>>5)&green)+((destination>>5)&green))>>1;
    uint32_t top=(((source>>red)&31u)+((destination>>red)&31u))>>1;
    return blue|(middle<<5)|(top<<red);
}

/* Raster setup requests x87 single precision for the edge arithmetic.
   The integer loads themselves are exact. Honor the host transport's
   binary64 setting when that mode remains active across a dispatch. */
double fc_raster_precision(double value,uint16_t control) {
    if (control&0x300u) return value;
    float rounded=(float)value;
    unsigned direction=(control>>10)&3u;
    if (!direction || (double)rounded==value) return rounded;
    if (direction==3) direction=signbit(value)?2u:1u;
    if (direction==1 && (double)rounded>value) rounded=nextafterf(rounded,-INFINITY);
    if (direction==2 && (double)rounded<value) rounded=nextafterf(rounded, INFINITY);
    return rounded;
}

uint32_t fc_raster_integer(double value,uint16_t control) {
    /* The x87 invalid result and INT32_MIN share the same bit pattern.
       Check before truncating so that even NaNs never reach the cast. */
    if (!(value>-2147483648.0 && value<2147483648.0)) return 0x80000000u;
    int32_t whole=(int32_t)value;
    uint32_t bits=(uint32_t)whole;
    /* Compare the input itself in the directed modes. Subtracting zero
       first can flush a very small nonzero fraction on some hosts. */
    switch ((control>>10)&3) {
    case 1: return bits-(value<whole);  /* toward negative infinity */
    case 2: return bits+(value>whole);  /* toward positive infinity */
    case 3: return bits;               /* toward zero */
    default: {
        /* At a tie, keep an even integer or step away from zero.
           A carry from INT32_MAX produces the invalid result. */
        double distance=fabs(value-whole);
        if (distance<0.5 || (distance==0.5 && !(bits&1))) return bits;
        return value<0?bits-1:bits+1;
    }
    }
}
