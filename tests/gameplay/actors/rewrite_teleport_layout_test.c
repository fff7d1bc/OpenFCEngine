/* Keep the definition's Z,X fields independent of the saved X,Y,Z vector. */
#include <assert.h>
#include <stddef.h>
#include "gameplay/actors/rewrite_teleport_layout.h"
#include "gameplay/native_viewloop.h"

#define FIELD(type,member,value) \
    _Static_assert(offsetof(type,member)==(value),#type "." #member)
typedef struct {
    uint32_t first,bundle,definition;
} Request;
FIELD(Request,definition,PC_TELEPORT_DEFINITION);

typedef struct {
    uint8_t prefix[36];
    int32_t z,x;
    int16_t destination_height;
    int8_t destination_layer;
    uint8_t entrance_layer,byte48,filter;
    int16_t value,extent,entrance_height;
} Definition;
FIELD(Definition,z,PC_TELEPORT_DEF_DEST_Z);
FIELD(Definition,x,PC_TELEPORT_DEF_DEST_X);
FIELD(Definition,destination_height,PC_TELEPORT_DEF_DEST_HEIGHT);
FIELD(Definition,destination_layer,PC_TELEPORT_DEF_DEST_LAYER);
FIELD(Definition,entrance_layer,PC_TELEPORT_DEF_ENTRANCE_LAYER);
FIELD(Definition,byte48,PC_TELEPORT_DEF_BYTE48);
FIELD(Definition,filter,PC_TELEPORT_DEF_FILTER);
FIELD(Definition,value,PC_TELEPORT_DEF_FILTER_VALUE);
FIELD(Definition,extent,PC_TELEPORT_DEF_EXTENT);
FIELD(Definition,entrance_height,PC_TELEPORT_DEF_ENTRANCE_HEIGHT);

typedef struct {
    uint8_t prefix[160];
    int32_t destination[3];
    uint8_t byte172,filter;
    int16_t value;
} Teleporter;
FIELD(Teleporter,destination[0],PC_TELEPORT_DEST_X);
FIELD(Teleporter,destination[1],PC_TELEPORT_DEST_Y);
FIELD(Teleporter,destination[2],PC_TELEPORT_DEST_Z);
FIELD(Teleporter,byte172,PC_TELEPORT_BYTE172);
FIELD(Teleporter,filter,PC_TELEPORT_FILTER);
FIELD(Teleporter,value,PC_TELEPORT_FILTER_VALUE);
_Static_assert(sizeof(Teleporter)==PC_TELEPORT_BYTES,"class 29 size");

int main(void) {
    assert(pc_player_flash(0)==0x511f6c);
    assert(pc_player_flash(1)==0x511f6e);
    assert(pc_player_flash((uint32_t)-1)==0x511f6a);
    assert(PC_TELEPORT_FLASH_LEVEL==300);
    assert(vl_decay(PC_TELEPORT_FLASH_LEVEL,31)==254);
    assert(vl_shade(PC_TELEPORT_FLASH_LEVEL)==127);
    assert(vl_decay(PC_TELEPORT_FLASH_LEVEL,200)==0);
    return 0;
}
