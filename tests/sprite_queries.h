#ifndef FC_TEST_SPRITES_H
#define FC_TEST_SPRITES_H
#include <stdint.h>

enum { FC_SPRITE_BILLBOARD=4, FC_SPRITE_ROTATED=8, FC_SPRITE_PROTECTED=64 };
typedef struct {
    uint32_t position[3];
    int16_t elevation,width,height,yaw,pitch,roll,interval;
    int8_t type,floor;
    uint8_t flags,red,green,blue;
} FcSpriteTemplate;
typedef struct { uint32_t node,duration; } FcSpriteSpawn;
_Static_assert(sizeof(FcSpriteTemplate)==32 && sizeof(FcSpriteSpawn)==8,
               "Sprite request and result cross the effect boundary by value");

void fc_load_pyramid(uint32_t resource);
void fc_insert_permanent_sprite(uint32_t definition);
FcSpriteSpawn fc_spawn_sprite(int32_t id,FcSpriteTemplate request);
void fc_place_sprite(uint32_t node,const uint32_t origin[3],uint32_t width,uint32_t height,
                     uint32_t yaw,uint32_t pitch,uint32_t roll);
void fc_collect_sprites(void);
void fc_remove_sprite(uint32_t node);
void fc_check_draw_margin_decals(uint32_t column,uint32_t row,uint32_t mask,uint32_t margin);
void fc_spawn_ribbon_sprite(uint32_t leaf);
void fc_update_ribbon_sprite(uint32_t leaf);
void fc_release_ribbon_sprite(uint32_t leaf);

#endif
