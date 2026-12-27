#include "ui/frontend_actions.h"
#include <assert.h>

int main(void) {
    for(int selection=-1;selection<=1;selection++) {
        assert(fc_prompt_accepted(FC_QUIT_GAME,0,selection)==(selection==0));
        assert(fc_prompt_accepted(FC_START_OVER,0,selection)==(selection==0));
        assert(fc_prompt_accepted(FC_QUIT_GAME,1,selection));
        assert(!fc_prompt_accepted(FC_START_OVER,1,selection));
    }
    return 0;
}
