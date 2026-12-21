/* PC class 29. The construction request points to an authored definition.
   Setup resolves both heights and saves the destination for contact. */
#ifndef FC_REWRITE_TELEPORT_LAYOUT_H
#define FC_REWRITE_TELEPORT_LAYOUT_H
#include <stdint.h>

enum { PC_TELEPORT_DEFINITION=8 };

/* The definition orders the horizontal coordinates Z then X.
   Both height offsets are signed halfwords scaled by 16 at setup. */
enum {
    PC_TELEPORT_DEF_DEST_Z=36, PC_TELEPORT_DEF_DEST_X=40,
    PC_TELEPORT_DEF_DEST_HEIGHT=44, PC_TELEPORT_DEF_DEST_LAYER=46,  /* i8 */
    PC_TELEPORT_DEF_ENTRANCE_LAYER=47,                              /* u8 */
    PC_TELEPORT_DEF_BYTE48=48, PC_TELEPORT_DEF_FILTER=49,
    PC_TELEPORT_DEF_FILTER_VALUE=50, PC_TELEPORT_DEF_EXTENT=52,
    PC_TELEPORT_DEF_ENTRANCE_HEIGHT=54
};

/* The actor holds world coordinates in X, Y, Z order. Setup also copies
   byte 48 to byte 172. Only the following filter and value enter the query. */
enum {
    PC_TELEPORT_DEST_X=160, PC_TELEPORT_DEST_Y=164, PC_TELEPORT_DEST_Z=168,
    PC_TELEPORT_BYTE172=172, PC_TELEPORT_FILTER=173,
    PC_TELEPORT_FILTER_VALUE=174, PC_TELEPORT_BYTES=176
};

/* Teleport contact and distance-based flashes write the same per-view
   intensity. The view loop decays this halfword before drawing. */
enum {
    PC_PLAYER_FLASH=0x511f6c, PC_PLAYER_FLASH_BYTES=2,
    PC_TELEPORT_FLASH_LEVEL=300
};
static inline uint32_t pc_player_flash(uint32_t slot) {
    return PC_PLAYER_FLASH+PC_PLAYER_FLASH_BYTES*slot;
}
#endif
