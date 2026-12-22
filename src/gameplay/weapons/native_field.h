#ifndef FC_NATIVE_FIELD_H
#define FC_NATIVE_FIELD_H
#include <stdint.h>

/* Only the source number carries these tags. Tracking an actor across
   updates also requires its full, separate instance identity. */
uint32_t fc_projectile_number(uint32_t source_number,unsigned source_class);
uint32_t fc_field_flags(uint32_t flags,uint32_t source);
uint32_t fc_shot_initial_speed(uint32_t nominal,uint32_t acceleration);
uint32_t fc_mine_initial_countdown(uint32_t draw,uint32_t lifetime);

/* Travel uses a fixed 16.16 time step rounded down once. Gravity and
   displayed speed divide their wrapped product by the clock rate. */
enum { FC_FIELD_HZ=300, FC_FIELD_STEP=65536/FC_FIELD_HZ };
enum FcFieldAxis { FC_FIELD_X, FC_FIELD_Y, FC_FIELD_Z };
uint32_t fc_field_tick(uint32_t speed,uint32_t elapsed);

/* Class 7 subtypes. Only a change from nonnegative Y velocity to
   negative Y can split the shell. Read the subtype after motion. */
enum {
    FC_SPLIT_PARENT=20, FC_SPLIT_CHILD=4, FC_SPLIT_HIT=8,
    FC_SPLIT_ATTEMPTS=4, FC_SPLIT_BAND=8192
};
typedef struct { uint32_t vertical; int crossed; } FcSplitFall;
FcSplitFall fc_split_fall(uint32_t vertical,uint32_t gravity,uint32_t elapsed);
typedef struct { uint32_t sample,center,delta; } FcSplitSide;
FcSplitSide fc_split_side(enum FcFieldAxis axis,uint32_t lane,uint32_t draw);
uint32_t fc_split_drop(uint32_t band,uint32_t draw);

/* One draw and one write per axis. The first draw latches the lane
   for both horizontal signs. The second samples the live vertical
   band. Even a failed allocation advances both caller-owned cursors. */
typedef struct {
    void *context;
    int (*clone)(void *);
    void (*scatter)(void *,enum FcFieldAxis);
    void (*attach_if_present)(void *);
    void (*advance)(void *);
} FcSplitBurst;
static inline void fc_split_children(const FcSplitBurst *burst) {
    void *ctx=burst->context;
    for (unsigned i=0;i<FC_SPLIT_ATTEMPTS;++i) {
        if (burst->clone(ctx)) {
            burst->scatter(ctx,FC_FIELD_X);
            burst->scatter(ctx,FC_FIELD_Y);
            burst->scatter(ctx,FC_FIELD_Z);
            burst->attach_if_present(ctx);
        }
        burst->advance(ctx);
    }
}

/* Class 15 mines. Signed positions and velocities are held as unsigned
   bit patterns so differences, products and negation wrap as on PC. */
enum {
    FC_MINE_SETTLED=1, FC_MINE_TRIGGERED=2, FC_MINE_NO_TEAM=255,
    FC_MINE_LINKED_MODEL=11, FC_MINE_SKIP_CONTACT=1,
    FC_MINE_AXIS_LIMIT=65536, FC_MINE_SETTLE_LIMIT=6144
};
typedef struct { uint32_t diameter,square; } FcMineSensor;
FcMineSensor fc_mine_sensor(int16_t radius);
typedef struct { uint32_t xy,z,distance,limit; int inside; } FcFieldRange;
int fc_field_small(uint32_t speed,uint32_t limit);
FcFieldRange fc_field_range(uint32_t x,uint32_t y,uint32_t z,uint32_t diameter,
                            uint32_t square,uint32_t other);
typedef struct { uint8_t state; uint32_t remaining,vertical,gravity; } FcMineTrigger;
FcMineTrigger fc_mine_trigger(uint8_t state);

enum FcMineMotion { FC_MINE_WAIT, FC_MINE_TRAVEL, FC_MINE_SPIN };
enum FcMineMotion fc_mine_motion(uint8_t state);
uint32_t fc_mine_fall(uint32_t vertical,uint32_t gravity,uint32_t elapsed);
typedef uint32_t (*FcMineVelocity)(void *,enum FcFieldAxis);
typedef struct { uint32_t vertical; int settle; } FcMineLanding;
FcMineLanding fc_mine_landing(void *mine,FcMineVelocity velocity);
uint32_t fc_field_bounce(uint32_t speed,int vertical);
typedef struct { uint32_t remaining; int expired; } FcMineTimer;
FcMineTimer fc_mine_countdown(uint32_t remaining,uint32_t elapsed,uint32_t cutoff);
#endif
