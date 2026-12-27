/* Standalone layout checks. Point and pad records are different types. */
#include <assert.h>
#include <stddef.h>
#include "gameplay/player/player_state.h"
#include "gameplay/ai/rewrite_capture_layout.h"
#include "gameplay/ai/rewrite_aircraft_layout.h"

#define FIELD(type,member,value) \
    _Static_assert(offsetof(type,member)==(value),#type "." #member)
typedef struct {
    uint8_t prefix[92];
    int32_t center[3],radius;
    uint8_t middle[48];
    uint32_t script;
    uint8_t before_a[6],selector_a,reserved1;
    uint16_t opponent_a;
    uint8_t before_b[50];
    uint16_t opponent_b;
    uint8_t selector_b,rest[23];
    uint8_t teams[2],colors[2],steps[2];
    int16_t trigger;
    uint8_t side,reserved2[5];
    uint32_t pair;
} Point;
FIELD(Point,center[0],PC_CAPTURE_X);
FIELD(Point,center[1],PC_CAPTURE_Y);
FIELD(Point,center[2],PC_CAPTURE_Z);
FIELD(Point,radius,PC_CAPTURE_RADIUS);
FIELD(Point,script,PC_CAPTURE_SCRIPT);
FIELD(Point,selector_a,PC_CAPTURE_SELECTOR_A);
FIELD(Point,selector_b,PC_CAPTURE_SELECTOR_B);
FIELD(Point,opponent_a,PC_CAPTURE_OPPONENT_A);
FIELD(Point,opponent_b,PC_CAPTURE_OPPONENT_B);
FIELD(Point,teams,PC_CAPTURE_TEAMS);
FIELD(Point,colors,PC_CAPTURE_MARKER_STYLES);
FIELD(Point,steps,PC_CAPTURE_UV_STEPS);
FIELD(Point,trigger,PC_CAPTURE_TRIGGER);
FIELD(Point,side,PC_CAPTURE_SIDE);
FIELD(Point,pair,PC_CAPTURE_PAIR);

typedef struct {
    uint8_t prefix[160],clip[29],mode,reserved1[8];
    int16_t trigger;
    uint8_t reserved2[4];
    int16_t timer;
    uint8_t reserved3[2];
    uint32_t actor;
} Pad;
FIELD(Pad,clip,PC_GRANT_CLIP);
FIELD(Pad,mode,PC_GRANT_MODE);
FIELD(Pad,trigger,PC_GRANT_TRIGGER);
FIELD(Pad,timer,PC_GRANT_TIMER);
FIELD(Pad,actor,PC_GRANT_ACTOR);

_Static_assert(PC_ACTOR_MARKER_STYLE==35,"map marker style");
_Static_assert(PC_ACTOR_U_SHIFT==146 && PC_ACTOR_V_SHIFT==147,"model UV offsets");
_Static_assert(PC_CAPTAIN_ACTOR==PC_PLAYER_ACTORS+8,"two player slots");
_Static_assert(PC_CAPTAIN_COUNTDOWN==24 && PC_CPU_CAPTURE_COUNT==58,"captain stats");
_Static_assert(PC_PLAYER_CAPTURE_COUNT==18 && PC_PLAYER_USE_LATCH+4==64,"capture counter and Use edge");
_Static_assert(PC_SESSION_EVENT==224,"session event");

int main(void) {
    assert(pc_capture_counter(0,PC_SESSION_POINTS,0)==100);
    assert(pc_capture_counter(0,PC_SESSION_POINTS,1)==104);
    assert(pc_capture_counter(0,PC_CAPTURE_TOTALS,1)==128);
    assert(pc_capture_counter(0,PC_CAPTURE_TOTALS,-1)==120);
    assert(pc_capture_counter(256,PC_SESSION_POINTS,-128)==(uint32_t)-156);
    return 0;
}
