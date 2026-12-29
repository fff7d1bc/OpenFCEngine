/* Actor membership and the special inactive identity. */
#include <assert.h>
#include "gameplay/actors/native_actor_selection.h"

int main(void) {
    assert(!fc_roster_member(0) && !fc_active_identity(0));
    assert(fc_roster_member(1) && fc_active_identity(1));
    assert(fc_roster_member(0xffffffffu) && !fc_active_identity(0xffffffffu));
    return 0;
}
