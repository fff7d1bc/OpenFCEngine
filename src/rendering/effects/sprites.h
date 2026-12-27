#ifndef FC_GAME_SPRITES_H
#define FC_GAME_SPRITES_H
#include <stdint.h>

typedef struct {
    uint32_t position[3];
    int16_t elevation,width,height,yaw,pitch,roll,interval;
    int8_t type,floor;
    uint8_t flags,red,green,blue;
} FcSpriteTemplate;
typedef struct { uint32_t node,duration; } FcSpriteSpawn;

void fc_load_pyramid(uint32_t resource);
void fc_insert_permanent_sprite(uint32_t definition);
FcSpriteSpawn fc_spawn_sprite(int32_t id,FcSpriteTemplate request);
void fc_place_sprite(uint32_t node,const uint32_t origin[3],uint32_t width,uint32_t height,
                     uint32_t yaw,uint32_t pitch,uint32_t roll);
void fc_collect_sprites(void);
void fc_remove_sprite(uint32_t node);
uint32_t fc_create_sprite_effect(uint32_t definition);
void fc_update_sprites(uint32_t owner,uint32_t ticks);
void fc_draw_sprites(uint32_t column,uint32_t row,uint32_t visibility);
/* One visible cell in the wider terrain pass, using its private output. */
void fc_draw_margin_decals(uint32_t column,uint32_t row,uint32_t mask);
void fc_spawn_ribbon_sprite(uint32_t leaf);
void fc_update_ribbon_sprite(uint32_t leaf);
void fc_release_ribbon_sprite(uint32_t leaf);

#endif
