#ifndef FC_PLAYER_DRAW_H
#define FC_PLAYER_DRAW_H
#include <stdint.h>

/* Shared with startup and the optional muzzle trace. Seven local points
   form the marker in split play. The shot updates the style UV in place. */
enum {
    PC_BEACON_COLOUR=0x48c4e0, PC_BEACON_SOCKETS=0x48c4e4,
    PC_PLAYER_ARROW=0x48c4e8, PC_FLASH_STYLE=0x48c520,
    PC_FLASH_UV=PC_FLASH_STYLE+16, PC_FLASH_FRAMES=0x48c540,
    PC_BEACON_EDGE_COLOUR=0x4a2bf8
};

void fc_draw_player_proxy(uint32_t proxy);
#endif
