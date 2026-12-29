/* Independent value checks. The offset witnesses are never used as
   views of live game data. */
#include <assert.h>
#include <stddef.h>
#include "gameplay/weapons/impact.h"
#include "gameplay/weapons/native_weapon.h"
#include "gameplay/combat/rewrite_impact_layout.h"

#define FIELD(type,member,value) \
    _Static_assert(offsetof(type,member)==(value),#type "." #member)
typedef struct {
    uint8_t startup,override,reserved[2],channels[5][4],policy,other,alternate,pad;
} Aggregate;
FIELD(Aggregate,policy,PC_IMPACT_POLICY);
FIELD(Aggregate,alternate,PC_IMPACT_ALTERNATE);

typedef struct {
    uint8_t prefix[112];
    int16_t frame;
    uint8_t reserved,child_effect;
    uint32_t other;
    int32_t direction[3],speed;
    uint8_t common[24];
    int16_t spawn[3],range;
    int32_t previous[3],bank[3];
    uint32_t target_id,target,source,source_id;
    int16_t blast,acceleration,nominal;
    uint16_t spin;
    int16_t operand,timer;
    uint8_t subtype,selector,pad[2];
    uint32_t mode,options;
    struct {
        uint32_t table,clip,budget;
        int16_t frame,last;
        uint8_t controls[4];
    } anim;
} Projectile;
_Static_assert(sizeof(Projectile)==PC_FLIGHT_BYTES,"projectile size");
#define FLIGHT(member,name) FIELD(Projectile,member,PC_FLIGHT_##name)
FLIGHT(frame,FRAME);
FLIGHT(child_effect,CHILD_EFFECT);
FLIGHT(direction,DIRECTION);
FLIGHT(speed,SPEED);
FLIGHT(spawn[0],SPAWN_X);
FLIGHT(spawn[1],SPAWN_Y);
FLIGHT(spawn[2],SPAWN_Z);
FLIGHT(range,RANGE);
FLIGHT(previous,PREVIOUS);
FLIGHT(bank,BANK);
FLIGHT(target_id,TARGET_ID);
FLIGHT(target,TARGET);
FLIGHT(source,SOURCE);
FLIGHT(source_id,SOURCE_ID);
FLIGHT(blast,BLAST);
FLIGHT(acceleration,ACCELERATION);
FLIGHT(nominal,NOMINAL);
FLIGHT(spin,SPIN);
FLIGHT(operand,OPERAND);
FLIGHT(timer,TIMER);
FLIGHT(subtype,SUBTYPE);
FLIGHT(selector,SELECTOR);
FLIGHT(mode,MODE);
FLIGHT(options,OPTIONS);
FLIGHT(anim,ANIM);
FLIGHT(anim.clip,CLIP);
FLIGHT(anim.frame,ANIM_FRAME);

static void impact_routes(void) {
    assert(PC_IMPACT_OWNER==192 && PC_IMPACT_SOURCE==200);
    assert(PC_IMPACT_SELECTOR==32);
    assert(pc_impact_aggregate(0x100)==0x4a0f70);
    assert(pc_impact_aggregate(255)==0x4a136c);
    assert(pc_impact_channel(256)==offsetof(Aggregate,channels[0]));
    assert(pc_impact_channel(4)==offsetof(Aggregate,channels[4]));
}

int main(void) {
    impact_routes();
    return 0;
}
