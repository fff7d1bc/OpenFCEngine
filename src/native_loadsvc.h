#ifndef FC_NATIVE_LOADSVC_H
#define FC_NATIVE_LOADSVC_H
#include <stdint.h>
/* Timing fields share one conversion in actor and player weapons.
   The speed and acceleration in the shot use different scales. */
int32_t fc_definition_ticks(int16_t units);
int32_t fc_definition_speed(int16_t rate);
int32_t fc_definition_acceleration(int16_t acceleration);
typedef struct { uint8_t base[3], boost[3]; } FcAreaPalette;
FcAreaPalette fc_area_palette(int player,int alternate);

/* Each Cobj chunk starts with a tag, a byte span including the header,
   and an index. Different consumers retain different starting words. */
enum FcModelSection {
    FC_COBJ_UNKNOWN, FC_COBJ_HEADER, FC_COBJ_PALETTE, FC_COBJ_CLIPS,
    FC_COBJ_BOXES, FC_COBJ_SHADE, FC_COBJ_HIERARCHY, FC_COBJ_POSE_CHANNELS,
    FC_COBJ_LINKS, FC_COBJ_MATERIALS, FC_COBJ_MATERIAL_CHANNELS,
    FC_COBJ_REFERENCES, FC_COBJ_RADII, FC_COBJ_NORMALS, FC_COBJ_VERTICES
};
enum {
    FC_COBJ_SPAN=4, FC_COBJ_INDEX=8, FC_COBJ_BODY=12,
    FC_COBJ_CLIP_BYTES=16, FC_COBJ_CHANNEL_BYTES=16
};
typedef struct { enum FcModelSection section; unsigned offset; } FcModelChunk;
FcModelChunk fc_model_chunk(uint32_t tag);
int fc_model_geometry(enum FcModelSection section);
typedef struct { uint32_t next,consumed; int more; } FcModelAdvance;
FcModelAdvance fc_model_advance(uint32_t base,uint32_t chunk,uint32_t span,uint32_t bytes);

/* The source and destination can be the same mutable allocation. Each
   read and write has a byte width. All addresses are unsigned offsets. */
typedef struct {
    uint32_t (*read)(uint32_t address,unsigned width);
    void (*write)(uint32_t address,uint32_t value,unsigned width);
} FcModelStorage;
typedef struct { uint32_t cursor,bound; } FcModelTable;
FcModelTable fc_model_bind_table(const FcModelStorage *io,uint32_t table,uint32_t bank_slot);

/* A material tag outside 0..3 leaves the cursor unchanged on PC.
   Test that case with the size rule alone. */
enum { FC_COBJ_SHORT=4, FC_COBJ_TEXTURE=16, FC_COBJ_SHEET=12 };
unsigned fc_model_material_bytes(uint8_t tag);
uint8_t fc_model_install_sheet(const FcModelStorage *io,uint32_t material,
                               uint32_t sheet,uint8_t replacement);

/* Animation lists use the first word of the original chunk as a link.
   Material channels address frames relative to the end of the initial
   channel array and destinations relative to the current material base. */
uint32_t fc_model_prepend(const FcModelStorage *io,uint32_t head,uint32_t node);
static inline int fc_model_more_channels(uint32_t index,uint32_t count) {
    return (int32_t)index<(int32_t)count;
}
void fc_model_bind_channel(const FcModelStorage *io,uint32_t channel,
                           uint32_t frames,uint32_t materials_slot);
#endif
