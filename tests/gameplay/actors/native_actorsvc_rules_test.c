#include <assert.h>
#include "gameplay/scripts/native_commands.h"
#include "gameplay/actors/rewrite_part_layout.h"

static void check_terminal(void) {
    /* The three class 5 bytes overlap one attachment pointer on classes
       20 and 28. The route and clock precede that class-specific tail. */
    assert(PC_TERMINAL_CLIP==344 && PC_ANIMATED_COLOR==345 && PC_TERMINAL_STATE==346);
    assert(PC_ACTOR_PARTS==344 && PC_ANIMATED_BYTES==348);
    assert(PC_ANIMATED_CLOCK+PC_ANIM_FRAME==212 && PC_ANIMATED_ROUTE_FLAGS==280);
}

static void check_fall(void) {
    assert(PC_ANIMATED_ROUTE+PC_ROUTE_HEIGHT==258);
    assert(PC_ANIMATED_ROUTE+PC_ROUTE_PITCH==304 && PC_ANIMATED_ROUTE+PC_ROUTE_BANK_AMOUNT==310);
    assert(PC_FALL_RATE==170 && PC_FALL_SPEED==172 && PC_FALL_PITCH==176 && PC_FALL_ROLL==180);
}

static void check_part_definitions(void) {
    assert(PC_HINGE_BUNDLE==4 && PC_HINGE_DEFINITION==8);
    assert(PC_HINGE_FLAGS==232 && PC_HINGE_PARENT==236);
    assert(PC_OWNER_DEF_SPEED==72 && PC_OWNER_DEF_HEADING==74 && PC_OWNER_DEF_PART_FLAGS==76);
    assert(PC_CARRIER_DEF_BANDS==77 && PC_SQUAD_DEF_BANDS==80);
    assert(PC_PART_MODEL_SLOTS==32 && PC_PART_MODEL_STRIDE==8);
    assert(PC_SQUAD_DEF_CADENCE==68 && PC_SQUAD_CADENCE_STRIDE==16);
    assert(PC_SQUAD_PART_COUNT==115 && PC_ACTOR_PARTS==344 && FC_COMMAND_PART_LIMIT==4);
    assert(PC_CARRIER_BYTES==348 && PC_SQUAD_BYTES==360);
}

int main(void) {
    check_terminal();
    check_fall();
    check_part_definitions();
    return 0;
}
