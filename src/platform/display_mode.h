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

/* Integer is a gameplay option. Fit the full image below 1x. */
static inline FcDisplayPixels fc_classic_fit(int w,int h,int integer) {
    if(w<=0 || h<=0)return (FcDisplayPixels){0,0};
    if(integer && w>=640 && h>=480){
        int k=w/640<h/480?w/640:h/480;
        return (FcDisplayPixels){640*k,480*k};
    }
    if(3LL*w>4LL*h)return (FcDisplayPixels){(int)(4LL*h/3),h};
    return (FcDisplayPixels){w,(int)(3LL*w/4)};
}

/* The menus always occupy a centred 4:3 field in output pixels. Artwork
   uses either 640 or 1280 design units across that same field. Round the
   two edges of a rectangle separately so adjacent controls share an edge. */
typedef struct { int x,y,w,h; } FcMenuView;
static inline FcMenuView fc_menu_view(int w,int h) {
    FcDisplayPixels size=fc_classic_fit(w,h,0);
    return (FcMenuView){(w-size.w)/2,(h-size.h)/2,size.w,size.h};
}
static inline int fc_menu_edge(int value,int units,int extent) {
    return (int)(((long long)value*extent+units/2)/units);
}
/* Invert the rounded edges at the output pixel under this window point.
   At an exact half-pixel the edge rounded up, so the tie belongs to the
   preceding cell. Return a coordinate outside the layout for either bar. */
static inline int fc_menu_cell(double point,int window,int output,int origin,int extent,int units) {
    if(point<0 || window<=0 || extent<=0)return -1;
    int pixel=(int)(point*output/window)-origin;
    if(pixel<0)return -1;
    if(pixel>=extent)return units;
    return (int)(((2LL*pixel+1)*units-1)/(2LL*extent));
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
