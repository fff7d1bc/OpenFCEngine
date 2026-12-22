#ifndef FC_NATIVE_INITIAL_RASTER_H
#define FC_NATIVE_INITIAL_RASTER_H

#include <stdint.h>
#include <string.h>

/* The order agrees with the mode number issued by the packet renderer.
   The setup routine is shared by modes 0, 1 and 14.
   Mode 2 enters the common setup at its start. The remaining modes enter
   with their respective sets of interpolants. */
static inline void fc_init_raster(unsigned char *image) {
    enum { width=640, height=480, stride=32 };
    const uint32_t extent[]={width, height};
    const float clip[]={0, 0, width, height};
    memcpy(image+0x8c988,extent,sizeof extent);
    memcpy(image+0x8c990,clip,sizeof clip);

    /* From the top vertex, locate the other two in either winding. */
    for (unsigned top=0;top<3;++top) {
        unsigned char *pair=image+0x8ccf4+4*top;
        pair[0]=pair[3]=(unsigned char)(stride*((top+1)%3));
        pair[1]=pair[2]=(unsigned char)(stride*((top+2)%3));
    }
    const float factors[]={1.0f,256.0f,stride};
    const uint32_t cold=UINT32_MAX;
    memcpy(image+0x8cd00,factors,sizeof factors);
    memcpy(image+0x8cd0c,&cold,sizeof cold);

    const uint32_t fan=FC_ENTRY_resume_rastersetup_11;
    const uint32_t setup[]={
        fan,fan,FC_ENTRY_rastersetup,
        FC_ENTRY_resume_rastersetup_0,FC_ENTRY_resume_rastersetup_1,
        FC_ENTRY_resume_rastersetup_2,FC_ENTRY_resume_rastersetup_3,
        FC_ENTRY_resume_rastersetup_4,FC_ENTRY_resume_rastersetup_5,
        FC_ENTRY_resume_rastersetup_6,FC_ENTRY_resume_rastersetup_7,
        FC_ENTRY_resume_rastersetup_8,FC_ENTRY_resume_rastersetup_9,
        FC_ENTRY_resume_rastersetup_10,fan
    };
    const uint32_t span[]={
        FC_ENTRY_rastermode0, FC_ENTRY_rastermode1, FC_ENTRY_rastermode2,
        FC_ENTRY_rastermode3, FC_ENTRY_rastermode4, FC_ENTRY_rastermode5,
        FC_ENTRY_rastermode6, FC_ENTRY_rastermode7, FC_ENTRY_rastermode8,
        FC_ENTRY_rastermode9, FC_ENTRY_rastermode10,FC_ENTRY_rastermode11,
        FC_ENTRY_rastermode12,FC_ENTRY_rastermode13,FC_ENTRY_rastermode14
    };
    _Static_assert(sizeof setup==15*4 && sizeof span==sizeof setup,"drawing modes");
    for (unsigned mode=0;mode<15;++mode) {
        /* CPU detection may select either column. Both use the native
           implementation of this mode, as in the other renderer paths. */
        const uint32_t row[]={setup[mode],FC_ENTRY_resume_rastersetup_17,
                              span[mode],span[mode]};
        memcpy(image+0x8cd10+sizeof row*mode,row,sizeof row);
    }

    /* Saved control word, nearest, truncate and padding. Start with the
       primary column and a 486 profile until CPU detection completes. */
    const uint16_t nearest=0x007f, truncate=nearest|0x0c00;
    const uint16_t control[]={0,nearest,truncate,0};
    const uint32_t primary=0;
    memcpy(image+0x8ce00,control,sizeof control);
    memcpy(image+0x8ce08,&primary,sizeof primary);
    image[0x8ce0c]=4;
}

#endif
