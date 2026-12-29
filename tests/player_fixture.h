#ifndef FC_PLAYER_FIXTURE_H
#define FC_PLAYER_FIXTURE_H
#include <stddef.h>
#include <stdint.h>

uint64_t fc_rs_player_handle(uint32_t actor);
int32_t fc_rs_player_release(uint32_t actor,uint32_t block,uint64_t generation);
void fc_player_death(uint32_t actor);
static inline uint64_t fc_player_handle(uint32_t actor) {
    return fc_rs_player_handle(actor);
}
static inline int fc_player_is_current(uint32_t actor,uint64_t handle) {
    return handle && fc_player_handle(actor)==handle;
}

/* The wait bit pattern and both delays belong to the fixture's
   independent expectations of Precinct Assault recovery. */
enum {
    FC_RECOVERY_HIDDEN=0x800000, FC_RECOVERY_WAIT=0xa5,
    FC_RECOVERY_NORMAL=1200, FC_RECOVERY_BRIEF=150
};
void fc_refresh_player_shape(uint32_t actor,uint32_t blend);

/* Bind a synthetic actor pair in slot zero, without loading its models. */
typedef struct {
    int32_t position[3];
    int16_t heading;
} FcTestSpawn;
_Static_assert(sizeof(FcTestSpawn)==16 && _Alignof(FcTestSpawn)==4 &&
               offsetof(FcTestSpawn,position)==0 && offsetof(FcTestSpawn,heading)==12,
               "Rust spawn layout");
void fc_test_bind_player(uint32_t actor,uint32_t block,FcTestSpawn spawn);

/* Individual setup operations for the portable camera examples. */
void fc_apply_spawn_pose(uint32_t actor,uint32_t player,int16_t heading);
void fc_player_spawn(uint32_t source,uint32_t actor);
void fc_player_requests(uint32_t actor);
void fc_test_clear_transients(uint32_t player);
void fc_test_player_setup(void (*observe)(uint32_t,uint32_t,uint32_t));
#endif
