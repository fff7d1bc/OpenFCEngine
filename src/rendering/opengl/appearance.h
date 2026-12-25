#ifndef FC_APPEARANCE_H
#define FC_APPEARANCE_H
#include <stdint.h>
#include "texture_mode.h"
/* Combine presentation.fcp, details.fcp and visuals.fcp in memory.
   A missing record leaves its effects off. Only selecting a preset
   replaces the saved combination. */
enum {
    FC_LOOK_CLASSIC=0,
    FC_LOOK_MENU=1, FC_LOOK_HUD=2, FC_LOOK_SHADOW=4, FC_LOOK_SMOOTH=8, FC_LOOK_AA=16,
    FC_LOOK_ENHANCED_BASE=FC_LOOK_MENU|FC_LOOK_HUD|FC_LOOK_SHADOW,
    FC_LOOK_ALL=31,
    FC_LOOK_GLOW=1024, FC_LOOK_DYNAMIC=4096,
    FC_LOOK_DETAIL_MASK=FC_LOOK_GLOW|FC_LOOK_DYNAMIC,
    FC_LOOK_ACTORS=8192, FC_LOOK_BARRIERS=16384, FC_LOOK_FIRE=32768,
    FC_LOOK_EFFECTS=FC_LOOK_ACTORS|FC_LOOK_BARRIERS|FC_LOOK_FIRE,
    FC_LOOK_DIM_FLASH=1<<18,
    FC_BRIGHT_SHIFT=20, FC_LOOK_BRIGHTNESS=15<<FC_BRIGHT_SHIFT,
    FC_LOOK_COMFORT=FC_LOOK_DIM_FLASH|FC_LOOK_BRIGHTNESS,
    FC_LOOK_EXTRAS=FC_LOOK_EFFECTS|FC_LOOK_COMFORT,
    FC_LOOK_MATERIALS=FC_LOOK_DETAIL_MASK|FC_LOOK_EFFECTS|FC_LOOK_BRIGHTNESS,
    FC_LOOK_ENHANCED=FC_LOOK_ENHANCED_BASE|FC_LOOK_DETAIL_MASK|FC_LOOK_EFFECTS,
    FC_LOOK_GAME=(FC_LOOK_ALL&~FC_LOOK_MENU)|FC_LOOK_DETAIL_MASK|FC_LOOK_EFFECTS
};
/* Zero preserves the original midtones. The next four codes lift
   them, the last four darken them. Presets never change comfort. */
enum { FC_BRIGHT_STEPS=4 };
static inline int fc_valid_visuals(uint32_t bits){
    return !(bits&~(uint32_t)FC_LOOK_EXTRAS) &&
           ((bits&FC_LOOK_BRIGHTNESS)>>FC_BRIGHT_SHIFT)<=2*FC_BRIGHT_STEPS;
}
static inline int fc_brightness(int look){
    int code=(look&FC_LOOK_BRIGHTNESS)>>FC_BRIGHT_SHIFT;
    return code<=FC_BRIGHT_STEPS?code:FC_BRIGHT_STEPS-code;
}
static inline int fc_with_brightness(int look,int level){
    if(level<-FC_BRIGHT_STEPS || level>FC_BRIGHT_STEPS)return look;
    int code=level<0?FC_BRIGHT_STEPS-level:level;
    return (look&~FC_LOOK_BRIGHTNESS)|(code<<FC_BRIGHT_SHIFT);
}
/* Keep the end points fixed. A single step shifts mid-grey by 8/255. */
static inline float fc_midtone_gain(int look){
    return fc_brightness(look)*0.125f;
}
/* The same curve rounded to a Classic 5- or 6-bit channel. */
static inline int fc_midtone_channel(int v,int max,int level){
    return (v*max*8 + v*(max-v)*level + 4*max)/(8*max);
}
static inline uint16_t fc_midtone_565(uint16_t rgb,int level){
    return (uint16_t)(fc_midtone_channel(rgb>>11,31,level)<<11 |
                      fc_midtone_channel((rgb>>5)&63,63,level)<<5 |
                      fc_midtone_channel(rgb&31,31,level));
}
static inline uint32_t fc_screen_flash(int look,uint32_t color){
    return (look&FC_LOOK_DIM_FLASH)?(color>>2)&0x3f3f3f00u:color;
}
static inline int fc_look_details(int look){
    return look&FC_LOOK_DETAIL_MASK;
}
static inline int fc_look_render(int look){
    return look&FC_LOOK_MATERIALS;
}
static inline int fc_light_receivers(int look){
    return (look&FC_LOOK_DYNAMIC?1:0) | (look&FC_LOOK_ACTORS?2:0);
}
static inline int fc_light_options(int look,int barriers){
    int receivers=fc_light_receivers(look);
    return receivers && barriers && (look&FC_LOOK_BARRIERS)?receivers|4:receivers;
}
static inline int fc_surface_options(int look){
    return (look&FC_LOOK_GLOW?1:0) | (look&FC_LOOK_FIRE?2:0);
}
/* Preserve the texture implied by old profiles without upscaling.fcp.
   In particular, HUD and shadows alone used to imply original textures. */
static inline int fc_look_default_texture(int look){
    return (look&FC_LOOK_ALL)==FC_LOOK_ENHANCED_BASE?FC_TEXTURE_4X:FC_TEXTURE_ORIGINAL;
}
enum { FC_PRESET_CUSTOM=-1, FC_PRESET_CLASSIC, FC_PRESET_ENHANCED };
static inline int fc_look_preset_index(int look,int texture){
    look&=FC_LOOK_GAME;
    if(look==FC_LOOK_CLASSIC && texture==FC_TEXTURE_ORIGINAL)return FC_PRESET_CLASSIC;
    if(look==(FC_LOOK_ENHANCED&FC_LOOK_GAME) && texture==FC_TEXTURE_4X)return FC_PRESET_ENHANCED;
    return FC_PRESET_CUSTOM;
}
static inline const char *fc_look_preset(int look,int texture){
    switch(fc_look_preset_index(look,texture)){
    case FC_PRESET_CLASSIC:return "CLASSIC";
    case FC_PRESET_ENHANCED:return "ENHANCED";
    default:return "CUSTOM";
    }
}
static inline void fc_look_apply_preset(int preset,int *look,int *texture){
    *look=(*look&FC_LOOK_COMFORT)|(preset==FC_PRESET_ENHANCED?FC_LOOK_ENHANCED:FC_LOOK_CLASSIC);
    *texture=fc_look_default_texture(*look);
}
static inline void fc_look_switch(int *look,int *texture){
    int preset=((*look&FC_LOOK_GAME) || *texture)?FC_PRESET_CLASSIC:FC_PRESET_ENHANCED;
    fc_look_apply_preset(preset,look,texture);
}
/* The menus have different layouts. Actions change only the draft pair,
   independent of row numbers, shortcuts and the stored profile format. */
enum fc_look_action {
    FC_EDIT_NONE, FC_EDIT_PRESET, FC_EDIT_HUD, FC_EDIT_SHADOWS, FC_EDIT_FILTER,
    FC_EDIT_UPSCALING, FC_EDIT_MSAA, FC_EDIT_GLOWS, FC_EDIT_LIGHTS,
    FC_EDIT_ACTORS, FC_EDIT_BARRIERS, FC_EDIT_FIRE
};
static inline void fc_look_adjust(enum fc_look_action action,int direction,int unavailable,
                                  int *look,int *texture){
    switch(action){
    case FC_EDIT_NONE:break;
    case FC_EDIT_PRESET:fc_look_switch(look,texture);break;
    case FC_EDIT_HUD:*look^=FC_LOOK_HUD;break;
    case FC_EDIT_SHADOWS:*look^=FC_LOOK_SHADOW;break;
    case FC_EDIT_FILTER:*look^=FC_LOOK_SMOOTH;break;
    case FC_EDIT_UPSCALING:*texture=fc_texture_step(*texture,direction);break;
    case FC_EDIT_MSAA:
        /* Pause may turn off unavailable MSAA. Lighting choices remain
           editable even when a particular preview cannot show them. */
        if(!(unavailable&FC_LOOK_AA) || (*look&FC_LOOK_AA))*look^=FC_LOOK_AA;
        break;
    case FC_EDIT_GLOWS:*look^=FC_LOOK_GLOW;break;
    case FC_EDIT_LIGHTS:*look^=FC_LOOK_DYNAMIC;break;
    case FC_EDIT_ACTORS:*look^=FC_LOOK_ACTORS;break;
    case FC_EDIT_BARRIERS:
        if(fc_light_receivers(*look))*look^=FC_LOOK_BARRIERS;
        break;
    case FC_EDIT_FIRE:*look^=FC_LOOK_FIRE;break;
    }
}
int fc_appearance(void);
void fc_visit_label(unsigned difficulty);
const char *fc_mission(void);
#endif
