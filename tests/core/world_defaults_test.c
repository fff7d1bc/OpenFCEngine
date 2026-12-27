/* The engine initializes the fixed records without loading a program image. */
#include "core/startup/native_initial_values.h"
#include "platform/records.h"
#include <assert.h>

int main(void) {
    for (unsigned pass=0; pass<2; ++pass) {
        uint8_t *world=fc_game_storage_begin();
        assert(world && !fc_game_pointer(0x400000));
        assert(!fc_game_readable(FC_WORLD_START-1,1));
        assert(!fc_game_readable(0x10000000,4));
        assert(fc_get_u32(0x48c988)==0);
        fc_initial_values(world);
        assert(fc_get_u32(0x48c988)==640 && fc_get_u32(0x48c98c)==480);
        assert(!strcmp(fc_game_pointer(0x488c40),FC_MENU_CONNECTION));
        assert(!strcmp(fc_game_pointer(0x48c8c4),FC_GEOMETRY_TITLE));
        uint32_t captions=fc_get_u32(0x48b7fc);
        assert(!strcmp(fc_game_pointer(fc_get_u32(captions)),"Standard Camera"));
        assert(!strcmp(fc_game_pointer(fc_get_u32(captions+4*4)),"Sky Camera"));
        assert(fc_get_u32(0x48c890)==UINT32_MAX);
        assert(!strcmp(fc_game_pointer(0x48c8a0),"Legal_e.bmp"));
        fc_set_u32(0x48c988,1);
        fc_game_storage_end();
        assert(!fc_game_pointer(0x48c988));
    }
    return 0;
}
