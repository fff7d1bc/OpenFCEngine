#ifndef FC_NATIVE_FORM_H
#define FC_NATIVE_FORM_H
#include "input/native_action.h"

enum {
    FC_FORM_WALKER=0, FC_FORM_HOVER=1, FC_FORM_UNIT=65536,
    FC_FORM_TOGGLE=FC_INPUT_CHANGE_TARGET|FC_PLAYER_USE,
    FC_FORM_LIMITED=FC_INPUT_CAMERA|FC_INPUT_MAP,
    FC_FORM_RETAIN=FC_FORM_LIMITED|FC_PLAYER_GUN|FC_PLAYER_HEAVY|FC_PLAYER_SPECIAL,
    FC_FORM_OPPOSING=FC_INPUT_STEP_LEFT|FC_INPUT_STEP_RIGHT
};
typedef struct { uint32_t local; int toggle; } FcFormInput;
typedef struct {
    uint32_t step,raw,end;
    int reverse,complete;
} FcFormStep;
typedef struct { uint32_t proxy,body,direction; } FcFormAnimation;

FcFormInput fc_form_input(uint32_t retained,uint8_t suppress);
FcFormAnimation fc_form_start(uint32_t blend);
/* Spawn, recovery and a completed transition select the same idle clips.
   Only the exact hover byte selects the alternate pair. */
static inline FcFormAnimation fc_form_idle(uint8_t form) {
    return form==FC_FORM_HOVER?(FcFormAnimation){1,13,1}:(FcFormAnimation){0,0,1};
}
FcFormStep fc_form_step(uint32_t old,uint32_t delta,uint8_t direction);
uint32_t fc_form_height(uint32_t blend);
uint32_t fc_mover_actions(uint32_t actions);
#endif
