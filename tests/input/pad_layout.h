#ifndef FC_PREVIEW_PAD_LAYOUT_H
#define FC_PREVIEW_PAD_LAYOUT_H
#include <stdint.h>
#include <string.h>

/* Two independent sets of IDs in controller.fcp. Each physical slot
   stores one action byte. A bound action can occur at most once.
   The first ten slots predate stick clicks. Keep the old tilt slot
   even when neither stick has a movement role. */
enum {
    FC_PAD_A=0,FC_PAD_B=1,FC_PAD_X=2,FC_PAD_Y=3,
    FC_PAD_LB=4,FC_PAD_RB=5,FC_PAD_LT=6,FC_PAD_RT=7,
    FC_PAD_BACK=8,FC_PAD_OLD_TILT=9,FC_PAD_L3=10,FC_PAD_R3=11,FC_PAD_CONTROLS
};
enum {
    FC_BIND_USE=0,FC_BIND_JUMP=1,FC_BIND_HEAVY=2,FC_BIND_MAP=3,
    FC_BIND_STRAFE_LEFT=4,FC_BIND_STRAFE_RIGHT=5,
    FC_BIND_SPECIAL=6,FC_BIND_GUN=7,FC_BIND_CAMERA=8,FC_BIND_TARGET=9,
    FC_PAD_ACTIONS,FC_PAD_UNUSED=255
};
/* Stored independently of buttons. Keep this order in controller.fcp. */
enum { FC_STICK_CLASSIC, FC_STICK_MOVE_STRAFE, FC_STICK_TURN, FC_STICK_STRAFE, FC_STICK_OFF, FC_STICK_ROLES };
typedef struct {
    uint8_t binding[FC_PAD_CONTROLS];
    uint8_t deadzone,left_stick,right_stick; /* shared press threshold, 10 to 40 in steps of 5 */
} fc_pad_layout;
/* Both presets open Map with a deliberate right-stick click. */
#define FC_PAD_MAP_ON_R3 1
#define FC_PAD_LAYOUT_DEFAULT {{ \
    [FC_PAD_A]=FC_BIND_USE, [FC_PAD_B]=FC_BIND_JUMP, \
    [FC_PAD_X]=FC_BIND_HEAVY, [FC_PAD_Y]=FC_BIND_TARGET, \
    [FC_PAD_LB]=FC_BIND_STRAFE_LEFT, [FC_PAD_RB]=FC_BIND_STRAFE_RIGHT, \
    [FC_PAD_LT]=FC_BIND_SPECIAL, [FC_PAD_RT]=FC_BIND_GUN, \
    [FC_PAD_BACK]=FC_BIND_CAMERA, [FC_PAD_OLD_TILT]=FC_PAD_UNUSED, \
    [FC_PAD_L3]=FC_PAD_UNUSED, [FC_PAD_R3]=FC_BIND_MAP \
},25,FC_STICK_CLASSIC,FC_STICK_OFF}
#define FC_PAD_LAYOUT_CLASSIC {{ \
    [FC_PAD_A]=FC_BIND_HEAVY, [FC_PAD_B]=FC_BIND_SPECIAL, \
    [FC_PAD_X]=FC_BIND_GUN, [FC_PAD_Y]=FC_BIND_JUMP, \
    [FC_PAD_LB]=FC_BIND_USE, [FC_PAD_RB]=FC_BIND_TARGET, \
    [FC_PAD_LT]=FC_BIND_STRAFE_LEFT, [FC_PAD_RT]=FC_BIND_STRAFE_RIGHT, \
    [FC_PAD_BACK]=FC_BIND_CAMERA, [FC_PAD_OLD_TILT]=FC_PAD_UNUSED, \
    [FC_PAD_L3]=FC_PAD_UNUSED, [FC_PAD_R3]=FC_BIND_MAP \
},25,FC_STICK_CLASSIC,FC_STICK_OFF}
static inline int fc_stick_moves(unsigned role){
    return role==FC_STICK_CLASSIC || role==FC_STICK_MOVE_STRAFE;
}
static inline int fc_stick_strafes(unsigned role){
    return role==FC_STICK_MOVE_STRAFE || role==FC_STICK_STRAFE;
}
static inline const char *fc_stick_name(unsigned role){
    static const char *const names[FC_STICK_ROLES]={"MOVE / TURN","MOVE / STRAFE","TURN ONLY","STRAFE ONLY","OFF"};
    return role<FC_STICK_ROLES?names[role]:"";
}
static inline int fc_pad_same_layout(const fc_pad_layout *a,const fc_pad_layout *b){
    return a->deadzone==b->deadzone && a->left_stick==b->left_stick && a->right_stick==b->right_stick &&
           !memcmp(a->binding,b->binding,sizeof a->binding);
}
static inline int fc_pad_report_chord(const fc_pad_layout *layout){
    return layout->binding[FC_PAD_L3]==FC_PAD_UNUSED && layout->binding[FC_PAD_R3]==FC_PAD_UNUSED;
}
static inline const char *fc_pad_action_name(unsigned action){
    static const char *const names[]={
        [FC_BIND_USE]="ACTION",[FC_BIND_JUMP]="JUMP",
        [FC_BIND_HEAVY]="FIRE HEAVY",[FC_BIND_MAP]="MAP",
        [FC_BIND_STRAFE_LEFT]="STRAFE LEFT",[FC_BIND_STRAFE_RIGHT]="STRAFE RIGHT",
        [FC_BIND_SPECIAL]="FIRE SPECIAL",[FC_BIND_GUN]="FIRE GUN",
        [FC_BIND_CAMERA]="CAMERA",[FC_BIND_TARGET]="CHANGE TARGET"
    };
    _Static_assert(sizeof names/sizeof *names==FC_PAD_ACTIONS,"missing gamepad action name");
    return action<FC_PAD_ACTIONS?names[action]:"UNUSED";
}
static inline void fc_pad_defaults(fc_pad_layout *layout){
    const fc_pad_layout defaults=FC_PAD_LAYOUT_DEFAULT;
    if(layout)*layout=defaults;
}
static inline int fc_pad_valid(const fc_pad_layout *layout){
    if(!layout || layout->deadzone<10 || layout->deadzone>40 || layout->deadzone%5)return 0;
    if(layout->left_stick>=FC_STICK_ROLES || layout->right_stick>=FC_STICK_ROLES)return 0;
    if(layout->right_stick!=FC_STICK_OFF && layout->binding[FC_PAD_OLD_TILT]!=FC_PAD_UNUSED)return 0;
    unsigned seen=0;
    for(unsigned i=0;i<FC_PAD_CONTROLS;i++){
        unsigned action=layout->binding[i];
        if(action==FC_PAD_UNUSED)continue;
        if(action>=FC_PAD_ACTIONS || (seen&(1u<<action)))return 0;
        seen|=1u<<action;
    }
    return 1;
}
/* A saved partial layout records which actions the player cleared.
 * A missing entry in an older complete layout is still an error. */
static inline unsigned fc_pad_unbound_mask(const fc_pad_layout *layout){
    unsigned missing=(1u<<FC_PAD_ACTIONS)-1;
    for(unsigned i=0;i<FC_PAD_CONTROLS;i++){
        unsigned action=layout->binding[i];
        if(action<FC_PAD_ACTIONS)missing&=~(1u<<action);
    }
    return missing;
}
static inline int fc_pad_control(const fc_pad_layout *layout,int action){
    if(!layout || action<0 || action>=FC_PAD_ACTIONS)return -1;
    for(int i=0;i<FC_PAD_CONTROLS;i++)if(layout->binding[i]==action)return i;
    return -1;
}
static inline int fc_pad_unbind(fc_pad_layout *layout,int action){
    if(!fc_pad_valid(layout) || action<0 || action>=FC_PAD_ACTIONS)return 0;
    int from=fc_pad_control(layout,action);
    if(from>=0)layout->binding[from]=FC_PAD_UNUSED;
    return 1;
}
/* Exchange assignments, including an unbound action or a free control. */
static inline int fc_pad_bind(fc_pad_layout *layout,int action,int control){
    if(!fc_pad_valid(layout) || action<0 || action>=FC_PAD_ACTIONS ||
       control<0 || control>=FC_PAD_CONTROLS)return 0;
    if(control==FC_PAD_OLD_TILT && layout->right_stick!=FC_STICK_OFF)return 0;
    int from=fc_pad_control(layout,action);
    if(from>=0)layout->binding[from]=layout->binding[control];
    layout->binding[control]=(uint8_t)action;
    return 1;
}
static inline int fc_pad_swap_actions(fc_pad_layout *layout,int first,int second){
    if(!fc_pad_valid(layout) || first<0 || first>=FC_PAD_ACTIONS ||
       second<0 || second>=FC_PAD_ACTIONS)return 0;
    int a=fc_pad_control(layout,first),b=fc_pad_control(layout,second);
    if(a>=0)layout->binding[a]=(uint8_t)second;
    if(b>=0)layout->binding[b]=(uint8_t)first;
    return 1;
}
#endif
