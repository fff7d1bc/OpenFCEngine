/* These IDs are the two bytes saved in scene.fcp. Original retains the
   user's HD aspect for later and always presents the game at 4:3. */
#ifndef FC_DISPLAY_MODE_H
#define FC_DISPLAY_MODE_H

enum {
    FC_RES_ORIGINAL=0, FC_RES_720=1, FC_RES_1080=2, FC_RES_2160=3,
    FC_RES_COUNT
};
enum {
    FC_RATIO_4_3=0, FC_RATIO_16_9=1, FC_RATIO_16_10=2,
    FC_RATIO_COUNT
};
typedef struct { int w,h; } FcDisplayPixels;

static inline int fc_display_valid(int resolution,int aspect) {
    return (unsigned)resolution<FC_RES_COUNT && (unsigned)aspect<FC_RATIO_COUNT;
}
static inline int fc_display_aspect(int resolution,int saved) {
    return resolution==FC_RES_ORIGINAL?FC_RATIO_4_3:saved;
}

/* Match the host's 640x480 screen in output pixels. Integer uses the
   ordinary nearest fit below 1x so every control stays reachable. */
static inline FcDisplayPixels fc_classic_fit(int w,int h,int integer) {
    if(w<=0 || h<=0)return (FcDisplayPixels){0,0};
    if(integer && w>=640 && h>=480){
        int k=w/640<h/480?w/640:h/480;
        return (FcDisplayPixels){640*k,480*k};
    }
    if(3LL*w>4LL*h)return (FcDisplayPixels){(int)(4LL*h/3),h};
    return (FcDisplayPixels){w,(int)(3LL*w/4)};
}

/* A zero target leaves the software renderer in charge. The window
   still needs a client size, normally twice the original 640 x 480. */
static inline FcDisplayPixels fc_hd_target(int resolution,int aspect) {
    static const int heights[]={
        [FC_RES_ORIGINAL]=0,[FC_RES_720]=720,[FC_RES_1080]=1080,[FC_RES_2160]=2160
    };
    static const struct { int w,h; } ratios[]={
        [FC_RATIO_4_3]={4,3},[FC_RATIO_16_9]={16,9},[FC_RATIO_16_10]={16,10}
    };
    _Static_assert(sizeof heights/sizeof *heights==FC_RES_COUNT,"missing display height");
    _Static_assert(sizeof ratios/sizeof *ratios==FC_RATIO_COUNT,"missing display aspect");
    if (!fc_display_valid(resolution,aspect)) return (FcDisplayPixels){0,0};
    int h=heights[resolution];
    return (FcDisplayPixels){h*ratios[aspect].w/ratios[aspect].h,h};
}
static inline FcDisplayPixels fc_window_target(int resolution,int aspect) {
    FcDisplayPixels hd=fc_hd_target(resolution,aspect);
    return hd.h?hd:(FcDisplayPixels){1280,960};
}
#endif
