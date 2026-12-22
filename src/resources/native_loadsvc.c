#include "native_loadsvc.h"

/* Convert from signed mission units. Division rounds toward zero. */
int32_t fc_definition_ticks(int16_t units) { return (int32_t)units*4096 / 218; }
int32_t fc_definition_speed(int16_t rate) { return (int32_t)rate / 300; }
int32_t fc_definition_acceleration(int16_t acceleration) { return (int32_t)acceleration*256 / 300; }

FcAreaPalette fc_area_palette(int player,int alternate) {
    if (!player) return (FcAreaPalette){{96,48,0},{127,127,127}};
    if (alternate) return (FcAreaPalette){{64,64,96},{127,96,0}};
    return (FcAreaPalette){{64,64,64},{96,48,0}};
}

/* Tags are the four on-disk bytes read as a little-endian word. */
FcModelChunk fc_model_chunk(uint32_t tag) {
    switch (tag) {
    case 0x34444749: return (FcModelChunk){FC_COBJ_HEADER,0};                       /* IGD4 */
    case 0x3344414c: return (FcModelChunk){FC_COBJ_PALETTE,0};                      /* LAD3 */
    case 0x33445441: return (FcModelChunk){FC_COBJ_MATERIAL_CHANNELS,0};            /* ATD3 */
    case 0x33444242: return (FcModelChunk){FC_COBJ_BOXES,FC_COBJ_INDEX};           /* BBD3 */
    case 0x33444853: return (FcModelChunk){FC_COBJ_SHADE,FC_COBJ_INDEX};           /* SHD3 */
    case 0x416e6d44: return (FcModelChunk){FC_COBJ_CLIPS,FC_COBJ_INDEX};           /* DmnA */
    case 0x33444859: return (FcModelChunk){FC_COBJ_HIERARCHY,FC_COBJ_BODY};        /* YHD3 */
    case 0x33444d49: return (FcModelChunk){FC_COBJ_POSE_CHANNELS,FC_COBJ_BODY};    /* IMD3 */
    case 0x3344514c: return (FcModelChunk){FC_COBJ_LINKS,FC_COBJ_BODY};            /* LQD3 */
    case 0x3344544c: return (FcModelChunk){FC_COBJ_MATERIALS,FC_COBJ_BODY};        /* LTD3 */
    case 0x33445246: return (FcModelChunk){FC_COBJ_REFERENCES,FC_COBJ_BODY};       /* FRD3 */
    case 0x3344524c: return (FcModelChunk){FC_COBJ_RADII,FC_COBJ_BODY};            /* LRD3 */
    case 0x34444e4c: return (FcModelChunk){FC_COBJ_NORMALS,FC_COBJ_BODY};          /* LND4 */
    case 0x3444564c: return (FcModelChunk){FC_COBJ_VERTICES,FC_COBJ_BODY};         /* LVD4 */
    default: return (FcModelChunk){FC_COBJ_UNKNOWN,0};
    }
}

int fc_model_geometry(enum FcModelSection section) {
    return section==FC_COBJ_VERTICES || section==FC_COBJ_NORMALS || section==FC_COBJ_RADII;
}

/* Unknown tags advance by the declared span too. The byte comparison
   is unsigned and relative to the start, including across address wrap. */
FcModelAdvance fc_model_advance(uint32_t base,uint32_t chunk,uint32_t span,uint32_t bytes) {
    uint32_t next=chunk+span,consumed=next-base;
    return (FcModelAdvance){next,consumed,consumed<bytes};
}

FcModelTable fc_model_bind_table(const FcModelStorage *io,uint32_t table,uint32_t bank_slot) {
    /* An FRD3 body begins with the target kind and an unsigned count.
       Resolve indices in place. A store can change either the bank
       pointer or the remaining extent of this very table. */
    uint32_t count=io->read(table+4,4);
    if (!count) return (FcModelTable){0,0};
    uint32_t cursor=table+8,bound=0;
    do {
        uint32_t index=io->read(cursor,4);
        uint32_t bank=io->read(bank_slot,4);
        uint32_t block=io->read(bank+4*index,4);
        io->write(cursor,block,4);
        cursor+=4;
        ++bound;
        count=io->read(table+4,4);
    } while (bound<count);
    return (FcModelTable){cursor,bound};
}

unsigned fc_model_material_bytes(uint8_t tag) {
    if (tag<2) return FC_COBJ_SHORT;
    if (tag<4) return FC_COBJ_TEXTURE;
    return 0;
}

uint8_t fc_model_install_sheet(const FcModelStorage *io,uint32_t material,
                               uint32_t sheet,uint8_t replacement) {
    io->write(material+FC_COBJ_SHEET,sheet,4);
    uint8_t tag=io->read(material,1);
    if (tag==3) io->write(material,replacement,1);
    return tag;
}

uint32_t fc_model_prepend(const FcModelStorage *io,uint32_t head,uint32_t node) {
    uint32_t previous=io->read(head,4);
    io->write(node,previous,4);
    io->write(head,node,4);
    return previous;
}

void fc_model_bind_channel(const FcModelStorage *io,uint32_t channel,
                           uint32_t frames,uint32_t materials_slot) {
    /* Capture both relative offsets first. Publishing the source can
       change the material base. Capture the kind before the second store. */
    uint32_t source=io->read(channel+8,4);
    uint32_t destination=io->read(channel+12,4);
    io->write(channel+8,source+frames,4);
    uint32_t materials=io->read(materials_slot,4);
    uint8_t kind=io->read(channel+2,1);
    io->write(channel+12,destination+materials,4);
    if (kind>=16) {
        /* Periodic channels replace the signed period with a signed
           reciprocal. Divide first and narrow only on the final store. */
        int16_t period=(int16_t)io->read(channel+4,2);
        uint8_t count=io->read(channel,1);
        int32_t divisor=(int32_t)period*count;
        io->write(channel+4,divisor?(uint16_t)(131072/divisor):0,2);
    }
}
