#ifndef FC_NATIVE_INITIAL_HOST_H
#define FC_NATIVE_INITIAL_HOST_H

#include <stdint.h>
#include <string.h>

static inline void fc_init_scope(unsigned char *destination,uint32_t filter,uint32_t handler) {
    const uint32_t scope[]={UINT32_MAX,filter,handler};
    memcpy(destination,scope,sizeof scope);
}

static inline void fc_init_host(unsigned char *image) {
    /* Texture coordinates use Q16. Clip against the inclusive limits of
       the reference view in quarter pixels, with reversed horizontal sign. */
    const float texture_unit=65536.0f;
    const float limits[]={-(640*4-1),480*4-1};
    memcpy(image+0x845f0,&texture_unit,sizeof texture_unit);
    memcpy(image+0x84660,limits,sizeof limits);

    fc_init_scope(image+0x84698,FC_ENTRY_winfilter,FC_ENTRY_winunwind);
    fc_init_scope(image+0x84758,FC_ENTRY_workerfilter,FC_ENTRY_workerabort);
    fc_init_scope(image+0x84768,FC_ENTRY_processfilter,FC_ENTRY_processabort);

    const double unit=1.0;
    memcpy(image+0x847e4,"(null)",sizeof "(null)");
    memcpy(image+0x847f0,&unit,sizeof unit);
    memcpy(image+0x847f8,"IsProcessorFeaturePresent",sizeof "IsProcessorFeaturePresent");
    memcpy(image+0x84814,"KERNEL32",sizeof "KERNEL32");
}

#endif
