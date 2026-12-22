/* Rules for deployed actors, mission triggers, reward pads and the
   independently aimed components carried by classes 20 and 28. */
#ifndef FC_NATIVE_HINGE_H
#define FC_NATIVE_HINGE_H
#include <stdbool.h>
#include <stdint.h>
#include "rendering/models/native_anim.h"
#include "gameplay/ai/native_capture_policy.h"
#include "math/native_vector.h"
#include "gameplay/weapons/native_weapon.h"

enum { FC_HINGE_TURN_MASK=4095, FC_HINGE_HALF_TURN=2048 };
static inline uint32_t fc_hinge_world(int16_t units) {
    return (uint32_t)units<<4;
}

/* Class 27. The speed is published before applying the minimum. Only
   positive authored speeds that truncated to zero need a second store. */
enum { FC_DEPLOY_START_FAR=8, FC_DEPLOY_SAVE_CHANNEL=64, FC_DEPLOY_CLIPS=7 };
static inline uint32_t fc_deploy_rate(int16_t speed) {
    return (uint32_t)(speed*16/300);
}
static inline bool fc_deploy_needs_minimum(int16_t speed,uint32_t rate) {
    return speed>0 && !rate;
}
static inline uint32_t fc_deploy_period(int16_t units) {
    return (uint32_t)(units*4096/218)+1;
}
static inline uint8_t fc_deploy_clip(unsigned index,uint8_t descriptor) {
    return descriptor|(index==5);
}
typedef struct { uint32_t anchor,travel; } FcDeployAxis;
static inline FcDeployAxis fc_deploy_from_far(uint32_t origin,uint32_t displacement) {
    return (FcDeployAxis){origin+displacement,0u-displacement};
}

/* The class 38 trigger replaces a circular trigger's initial bounds.
   Half-extents truncate toward zero, even for negative odd lengths. */
enum { FC_TRIGGER_ATTACHED=38, FC_TRIGGER_OVERRIDE_FILTER=8, FC_TRIGGER_FORCED_FILTER=7 };
static inline uint8_t fc_trigger_point(uint8_t authored) {
    return (uint8_t)(authored-1);
}
static inline uint32_t fc_trigger_half(int16_t length) {
    return (uint32_t)(length/2);
}
typedef struct { uint32_t z_squared,planar,vertical,volume; } FcTriggerBounds;
FcTriggerBounds fc_trigger_bounds(uint32_t x,uint32_t y,uint32_t z);

/* Class 32. Contact (fc_grant_contact) starts the clock in active mode.
   Equality alone grants, so zero elapsed time can repeat the award. The
   recipient and timer can both change during the grant and script calls. */
enum {
    FC_GRANT_IDLE=0, FC_GRANT_CLOSING=3, FC_GRANT_WAITING=4, FC_GRANT_ACTIVE=5,
    FC_GRANT_START_TICKS=400, FC_GRANT_NO_SCRIPT=0x100000, FC_GRANT_NUMBER_MASK=0x7fff
};
static inline bool fc_grant_due(uint16_t timer) {
    return timer==FC_GRANT_START_TICKS;
}
static inline uint16_t fc_grant_countdown(uint16_t timer,uint32_t elapsed) {
    return (uint16_t)(timer-elapsed);
}
static inline bool fc_grant_show_item(uint8_t mode) {
    return mode==FC_GRANT_READY || mode==FC_GRANT_ACTIVE;
}
typedef struct { bool reverse; uint32_t step; } FcGrantSpin;
static inline FcGrantSpin fc_grant_spin(uint8_t payload,uint32_t elapsed) {
    bool reverse=fc_award_slots(payload,FC_AMMO_BOOST)!=0;
    return (FcGrantSpin){reverse,reverse?0u-16*elapsed:4*elapsed};
}

/* The pad checks the first payload only. The component below consumes
   the whole packet. Both skip the initial animation boundary bit. */
enum { FC_HINGE_EVENT_MASK=(1u<<FC_EVENT_BITS)-1 };
typedef struct { uint8_t payload,mode; bool change; } FcGrantEvent;
static inline FcGrantEvent fc_grant_event(uint32_t packet) {
    uint8_t event=(packet>>1)&FC_HINGE_EVENT_MASK;
    if (event==1) return (FcGrantEvent){event,FC_GRANT_READY,true};
    if (event==2) return (FcGrantEvent){event,FC_GRANT_WAITING,true};
    return (FcGrantEvent){event,0,false};
}
typedef struct { bool enabled; uint32_t ticks; } FcGrantDelay;
static inline FcGrantDelay fc_grant_delay(int16_t seconds) {
    return (FcGrantDelay){seconds>=0,seconds<0?0u:(uint32_t)seconds*300};
}
typedef struct { uint32_t remaining; bool reset; } FcGrantRearm;
static inline FcGrantRearm fc_grant_rearm(uint32_t remaining,uint32_t elapsed) {
    remaining-=elapsed;
    return (FcGrantRearm){remaining,(int32_t)remaining<=0};
}

/* Class 21. A speed hinge takes precedence even if fixed heading is
   also set. A fixed heading replaces yaw directly and retains pitch. */
enum {
    FC_HINGE_BY_SPEED=2, FC_HINGE_NO_WEAPON=4, FC_HINGE_PARENT_WEAPON=8,
    FC_HINGE_TRACK_PITCH=0x10, FC_HINGE_FIXED_YAW=0x20, FC_HINGE_STAGED=0x80,
    FC_HINGE_LIMIT_YAW=0x4000, FC_HINGE_HOLD_YAW=0x8000,
    FC_HINGE_PARENT_WORLD=0x1000, /* separate flags on the parent */
    FC_HINGE_YAW_LIMIT=768, FC_HINGE_PITCH_LIMIT=512
};
enum FcHingePose { FC_HINGE_SPEED, FC_HINGE_FIXED, FC_HINGE_AIM };
static inline enum FcHingePose fc_hinge_pose(uint16_t flags) {
    if (flags&FC_HINGE_BY_SPEED) return FC_HINGE_SPEED;
    if (flags&FC_HINGE_FIXED_YAW) return FC_HINGE_FIXED;
    return FC_HINGE_AIM;
}
enum FcHingeAim { FC_HINGE_SPIN, FC_HINGE_HOLD, FC_HINGE_TRACK };
static inline enum FcHingeAim fc_hinge_aim(uint8_t selector,int16_t home,uint16_t flags) {
    if (!selector || home<0) return FC_HINGE_SPIN;
    if (flags&FC_HINGE_HOLD_YAW) return FC_HINGE_HOLD;
    return FC_HINGE_TRACK;
}
static inline uint32_t fc_hinge_angle(uint32_t current,uint32_t change) {
    return (current+change)&FC_HINGE_TURN_MASK;
}
uint32_t fc_hinge_distance(uint32_t target,uint32_t current);
uint32_t fc_hinge_motion(uint32_t distance,uint32_t rate,uint32_t ticks);
uint32_t fc_hinge_limit_yaw(uint32_t target,uint32_t home);
uint32_t fc_hinge_elevation(uint32_t heading);
typedef struct { uint32_t upper,pitch; } FcHingeSpeed;
FcHingeSpeed fc_hinge_speed(uint32_t limit,uint32_t speed);
typedef struct { uint32_t up,forward; } FcHingeAxes;
FcHingeAxes fc_hinge_rotate(uint32_t up,uint32_t forward,uint32_t sine,uint32_t cosine);
typedef struct { FcApproximation parts; bool diagonal; uint32_t weighted; } FcHingeRange;
FcHingeRange fc_hinge_range(uint32_t dx,uint32_t dz);

/* An event can advance a pending shot and change yaw tracking together.
   A commit has priority over the hold, even in the same animation tick. */
enum { FC_HINGE_IDLE=0, FC_HINGE_PENDING=1, FC_HINGE_READY=2 };
enum FcHingeYawEvent { FC_HINGE_KEEP, FC_HINGE_FREEZE, FC_HINGE_RELEASE };
typedef struct { enum FcHingeYawEvent yaw; bool advance; } FcHingeEvent;
static inline FcHingeEvent fc_hinge_event(uint32_t events) {
    switch (events&FC_HINGE_EVENT_MASK) {
    case 1:return (FcHingeEvent){FC_HINGE_KEEP,true};
    case 2:return (FcHingeEvent){FC_HINGE_FREEZE,true};
    case 3:return (FcHingeEvent){FC_HINGE_RELEASE,false};
    default:return (FcHingeEvent){FC_HINGE_KEEP,false};
    }
}
enum FcHingeWeapon { FC_HINGE_DISABLED, FC_HINGE_PARENT, FC_HINGE_COMPONENT };
static inline enum FcHingeWeapon fc_hinge_weapon(uint16_t flags) {
    if (flags&FC_HINGE_NO_WEAPON) return FC_HINGE_DISABLED;
    if (flags&FC_HINGE_PARENT_WEAPON) return FC_HINGE_PARENT;
    return FC_HINGE_COMPONENT;
}
/* The probe reads this bit twice. The second sample can differ. */
static inline bool fc_hinge_staged(uint8_t flags) {
    return (flags&FC_HINGE_STAGED)!=0;
}
enum FcHingeFire { FC_HINGE_WAIT, FC_HINGE_COMMIT, FC_HINGE_BLOCKED, FC_HINGE_PROBE };
static inline enum FcHingeFire fc_hinge_fire(uint16_t flags,uint8_t latch) {
    if (latch==FC_HINGE_READY) return FC_HINGE_COMMIT;
    if (latch!=FC_HINGE_IDLE) return FC_HINGE_WAIT;
    if (flags&FC_HINGE_HOLD_YAW) return FC_HINGE_BLOCKED;
    return FC_HINGE_PROBE;
}
#endif
