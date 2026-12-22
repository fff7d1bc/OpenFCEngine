/* PC terrain packet layout. Keep the two callers' tracing and write
   widths at this boundary. Packet, table and scratch ranges can overlap. */
#ifndef FC_REWRITE_TERRAIN_PACKET_H
#define FC_REWRITE_TERRAIN_PACKET_H
#include "native_terrain_material.h"
#include "rendering/rewrite_draw_layout.h"

enum {
    FC_TERRAIN_SHAPES=0x48c608, FC_TERRAIN_LIGHTS=0x4a3078,
    FC_TERRAIN_UV_SCRATCH=0x4a3198, FC_TERRAIN_SCROLL=0x4a3ab8
};

typedef struct {
    uint32_t (*read)(uint32_t address,unsigned width);
    void (*write)(uint32_t address,uint32_t value,unsigned width);
} FcTerrainFields;
typedef struct { uint32_t material,uv; } FcTerrainFace;

static inline FcTerrainFace fc_terrain_face(const FcTerrainFields *io,uint32_t section,uint32_t word) {
    uint32_t material=io->read(section+4,4)+((word>>21)&0x7fe);
    uint32_t uv=io->read(section+8,4)+(word&0x7fe);
    return (FcTerrainFace){material,uv};
}

/* Read the first packed UV before the scroll offset and update all
   four pairs, even for a triangle. Carry from U into V is intentional. */
static inline uint32_t fc_terrain_uv(const FcTerrainFields *io,uint32_t uv,uint32_t material) {
    if (!(material&0x800)) return uv;
    uint32_t first=io->read(uv,2);
    uint32_t scroll=io->read(FC_TERRAIN_SCROLL,2);
    io->write(FC_TERRAIN_UV_SCRATCH,first+scroll,2);
    for (unsigned i=2;i<8;i+=2)
        io->write(FC_TERRAIN_UV_SCRATCH+i,io->read(uv+i,2)+scroll,2);
    return FC_TERRAIN_UV_SCRATCH;
}

static inline uint32_t fc_terrain_sheet(const FcTerrainFields *io,uint32_t material) {
    return io->read(fc_draw_sheet_slot((material>>8)&7),4);
}

/* The map copies every UV first. The world copies a quad's last pair
   after the bitmap fields. Only the map keeps the final packed word. */
static inline uint32_t fc_terrain_texture(const FcTerrainFields *io,uint32_t packet,
                                          uint32_t sheet,uint32_t uv,unsigned pairs) {
    for (unsigned i=0;i<2*pairs;i+=2) io->write(packet+FC_DRAW_UV+i,io->read(uv+i,2),2);
    io->write(packet+FC_DRAW_FORMAT,(io->read(sheet+36,4)>>16)&15,1);
    uint32_t pixels=io->read(sheet+40,4);
    io->write(packet+FC_DRAW_PIXELS,pixels,4);
    uint32_t slot=io->read(sheet+36,1);
    io->write(packet+FC_DRAW_SLOT,slot,1);
    return (pixels&~255u)|slot;
}

static inline void fc_terrain_bind(const FcTerrainFields *io,uint32_t packet,
                                   uint32_t sheet,FcTerrainStyle style) {
    io->write(packet+FC_DRAW_COMMAND,style.command,1);
    io->write(packet+FC_DRAW_PALETTE,io->read(sheet+48,4)+style.palette_offset,4);
}

/* Four six-bit levels are packed in face order, most significant
   first. Keep the upper bytes of the third shifted value for callers. */
static inline uint32_t fc_terrain_levels(const FcTerrainFields *io,uint32_t packet,uint32_t packed) {
    uint32_t third=packed>>6;
    io->write(packet+FC_DRAW_COLOUR,(packed>>18)<<2,1);
    io->write(fc_draw_colour(packet,1),(packed>>12)<<2,1);
    io->write(fc_draw_colour(packet,2),third<<2,1);
    return (third&~255u)|((third&63)<<2);
}

/* Both consumers write the four corners clockwise. The world caller
   tests the last light index between the upper and lower rows. */
static inline void fc_terrain_top(const FcTerrainFields *io,uint32_t packet,
                                  uint32_t tile,FcTerrainCell cell) {
    io->write(packet+FC_DRAW_COLOUR,io->read(FC_TERRAIN_LIGHTS+tile,1),1);
    io->write(fc_draw_colour(packet,1),io->read(FC_TERRAIN_LIGHTS+(cell.row|cell.right),1),1);
}
static inline uint32_t fc_terrain_bottom(const FcTerrainFields *io,uint32_t packet,
                                         FcTerrainCell cell) {
    uint32_t third=io->read(FC_TERRAIN_LIGHTS+(cell.below|cell.right),1);
    io->write(fc_draw_colour(packet,2),third,1);
    io->write(fc_draw_colour(packet,3),io->read(FC_TERRAIN_LIGHTS+(cell.below|cell.column),1),1);
    return third;
}
#endif
