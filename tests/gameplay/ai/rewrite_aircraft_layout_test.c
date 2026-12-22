/* Independent PC record examples. Never overlay these types on live game data.
   The class 37 controller is allocated separately from the flying actor. */
#include <stddef.h>
#include "gameplay/ai/rewrite_aircraft_layout.h"
#include "gameplay/rewrite_session_layout.h"

#define AT(record,member,offset) \
    _Static_assert(offsetof(record,member)==(offset), #record "." #member)
typedef struct {
    uint8_t reserved[6],field,mode;
    uint16_t value,range;
    int32_t facing[2];
    int16_t period,countdown;
    uint32_t target,identity;
    uint8_t tail[8];
} Fire;
_Static_assert(sizeof(Fire)==PC_CADENCE_BYTES,"fire controller size");
AT(Fire,field,PC_CADENCE_FIELD);
AT(Fire,value,PC_CADENCE_VALUE);
AT(Fire,range,PC_CADENCE_RANGE);
AT(Fire,period,PC_CADENCE_PERIOD);
AT(Fire,countdown,PC_CADENCE_COUNTDOWN);
AT(Fire,target,PC_CADENCE_TARGET);
AT(Fire,identity,PC_CADENCE_TARGET_ID);

typedef struct {
    uint8_t common[160];
    Fire weapon;
    uint32_t movement_target,movement_identity;
    int32_t origin[3],goal[3],bank[3],speed;
    int16_t steering;
    uint8_t movement,options;
    int16_t pursuit,home,movement_timer,search_timer;
} Aircraft;
AT(Aircraft,weapon,PC_AIRCRAFT_CADENCE);
AT(Aircraft,weapon.target,184);
AT(Aircraft,movement_target,PC_AIRCRAFT_TARGET);
AT(Aircraft,movement_identity,PC_AIRCRAFT_TARGET_ID);
AT(Aircraft,origin,PC_AIRCRAFT_ORIGIN);
AT(Aircraft,goal,PC_AIRCRAFT_GOAL);
AT(Aircraft,bank,PC_AIRCRAFT_BANK);
AT(Aircraft,speed,PC_AIRCRAFT_SPEED);
AT(Aircraft,steering,PC_AIRCRAFT_STEERING);
AT(Aircraft,movement,PC_AIRCRAFT_MOVEMENT);
AT(Aircraft,options,PC_AIRCRAFT_OPTIONS);
AT(Aircraft,pursuit,PC_AIRCRAFT_PURSUIT_INTERVAL);
AT(Aircraft,home,PC_AIRCRAFT_HOME_INTERVAL);
AT(Aircraft,movement_timer,PC_AIRCRAFT_MOVEMENT_TIMER);
AT(Aircraft,movement_timer,PC_AIRCRAFT_RESET_TIMER);
AT(Aircraft,search_timer,PC_AIRCRAFT_SEARCH_TIMER);

typedef struct {
    int32_t opponent[3],home[3];
    int16_t countdown;
    uint8_t mode,other,policy,movement;
    int16_t threshold,steering;
    uint16_t reserved;
    int32_t speed;
    uint8_t counters[36];
    uint32_t claim_clock;
    Fire first,second;
    uint32_t meter[5];
} Captain;
_Static_assert(sizeof(Captain)==PC_CAPTAIN_BYTES,"allocation");
AT(Captain,opponent,PC_CAPTAIN_PLAYER_START);
AT(Captain,home,PC_CAPTAIN_HOME);
AT(Captain,countdown,PC_CAPTAIN_COUNTDOWN);
AT(Captain,mode,PC_CAPTAIN_MODE);
AT(Captain,other,PC_CAPTAIN_OTHER);
AT(Captain,policy,PC_CAPTAIN_POLICY);
AT(Captain,movement,PC_CAPTAIN_SAVED_MOVEMENT);
AT(Captain,threshold,PC_CAPTAIN_THRESHOLD);
AT(Captain,steering,PC_CAPTAIN_SAVED_STEERING);
AT(Captain,speed,PC_CAPTAIN_SAVED_SPEED);
AT(Captain,claim_clock,PC_CAPTAIN_CLAIM_CLOCK);
AT(Captain,first,PC_CAPTAIN_FIRST_WEAPON);
AT(Captain,second,PC_CAPTAIN_SECOND_WEAPON);
AT(Captain,first.target,104);
AT(Captain,second.target,144);
AT(Captain,meter,PC_CAPTAIN_METER);
AT(Captain,meter[1],PC_CAPTAIN_HUD_HEALTH);

/* PC setup clears four owners, two queue pairs and four outpost pairs. */
_Static_assert(PC_SESSION_CPU_POINTS==104 && PC_SESSION_CPU_GROUND==116 &&
               PC_SESSION_CPU_AIR==120 && PC_SESSION_CPU_MODE==156,"PA totals and strategy");
_Static_assert(PC_SESSION_OUTPOSTS==160 && PC_SESSION_HOME_QUEUE==176 &&
               PC_SESSION_SPECIAL_QUEUE==184 && PC_SESSION_POST_ORDERS==192 &&
               PC_SESSION_EVENT==224,"PA setup span");

int main(void) { return 0; }
