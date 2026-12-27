#ifndef FC_SOFTWARE_MODES_H
#define FC_SOFTWARE_MODES_H

#include <stdint.h>

/* The original software selector took the first 25 results. The 23
   standard desktop sizes, plus any new size on this display, appeared at
   8 bpp before RGB565. This leaves 640x480 and sometimes 800x600. Host
   output resolutions and aspect ratios are configured independently. */
static inline int fc_software_has_800(int width,int height) {
    if (width<640 || height<480 || width>3840 || height>2160) return 1;
    static const uint16_t modes[][2]={
        {640,480},{800,600},{1024,768},{1152,864},{1280,720},{1280,768},
        {1280,800},{1280,960},{1280,1024},{1360,768},{1366,768},{1440,900},
        {1600,900},{1600,1200},{1680,1050},{1920,1080},{1920,1200},
        {2560,1080},{2560,1440},{2560,1600},{3440,1440},{3840,1600},{3840,2160}
    };
    for (unsigned i=0;i<sizeof modes/sizeof modes[0];i++)
        if (width==modes[i][0] && height==modes[i][1]) return 1;
    return 0;
}

/* Search up from the requested row, then back down. */
static inline unsigned fc_software_resolution(unsigned request,int has_800) {
    return request>4 && has_800?5:4;
}

#endif
