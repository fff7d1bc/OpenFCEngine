/* Shared Graphics labels for Display, Picture Options and the frozen
   comparison. Resolution and aspect have the same IDs in all three. */
#ifndef FC_PICTURE_CHOICES_H
#define FC_PICTURE_CHOICES_H
#include "platform/display_mode.h"
#include "rendering/opengl/appearance.h"

static const char *const resolution[]={
    [FC_RES_ORIGINAL]="480P ORIGINAL",[FC_RES_720]="720P HD",
    [FC_RES_1080]="1080P HD",[FC_RES_2160]="2160P HD"
};
static const char *const ratios[]={
    [FC_RATIO_4_3]="4:3",[FC_RATIO_16_9]="16:9",[FC_RATIO_16_10]="16:10"
};
_Static_assert(SDL_arraysize(resolution)==FC_RES_COUNT,"missing resolution label");
_Static_assert(SDL_arraysize(ratios)==FC_RATIO_COUNT,"missing aspect label");
static const char *aspect_name(int height,int aspect){
    return ratios[fc_display_aspect(height,aspect)];
}
static inline const char *fc_panel_texture_name(int mode){
    switch(mode){
    case FC_TEXTURE_DIRECT:return "PC 16-BIT";
    case FC_TEXTURE_2X:return "2X";
    case FC_TEXTURE_4X:return "4X";
    case FC_TEXTURE_4X_SHARP:return "4X SHARPENED";
    default:return "OFF";
    }
}
static inline const char *look_value(int look,int texture,enum fc_look_action action){
    switch(action){
    case FC_EDIT_PRESET:return fc_look_preset(look,texture);
    case FC_EDIT_HUD:return look&FC_LOOK_HUD?"EDGES":"CENTER";
    case FC_EDIT_SHADOWS:return look&FC_LOOK_SHADOW?"SURFACE":"CLASSIC";
    case FC_EDIT_FILTER:return look&FC_LOOK_SMOOTH?"SOFT":"ORIGINAL";
    case FC_EDIT_UPSCALING:return fc_panel_texture_name(texture);
    case FC_EDIT_MSAA:return look&FC_LOOK_AA?"4X MSAA":"ORIGINAL";
    case FC_EDIT_GLOWS:return look&FC_LOOK_GLOW?"ON":"OFF";
    case FC_EDIT_LIGHTS:return look&FC_LOOK_DYNAMIC?"ON":"OFF";
    case FC_EDIT_ACTORS:return look&FC_LOOK_ACTORS?"ON":"OFF";
    case FC_EDIT_BARRIERS:return look&FC_LOOK_BARRIERS?"ON":"OFF";
    case FC_EDIT_FIRE:return look&FC_LOOK_FIRE?"ON":"OFF";
    case FC_EDIT_NONE:break;
    }
    return NULL;
}
#endif
