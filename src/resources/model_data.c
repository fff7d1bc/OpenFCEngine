/* Cobj records stay in their original allocation. Links, animation
   lists, materials and frame tables are all bound in place. */
#include "rendering/effects/animation_channels.h"
#include "mission_catalogue.h"
#include "rewrite_resource_layout.h"
#include "descriptor_list.h"
#include "game_pool.h"
#include "native_loadsvc.h"
#include "platform/records.h"
#include "gameplay/physics/rewrite_terrain_layout.h"
#include "rendering/models/rewrite_model_layout.h"
#include "rendering/rewrite_draw_layout.h"
#include <stdio.h>

/* Geometry and reference tables share the four banks prepared by the
   terrain loader. Palette and animation lists persist across models. */
static const uint32_t banks[]={
    [FC_COBJ_VERTICES]=PC_COBJ_VERTEX_BANK, [FC_COBJ_NORMALS]=PC_COBJ_NORMAL_BANK,
    [FC_COBJ_RADII]=PC_COBJ_RADIUS_BANK, [FC_COBJ_REFERENCES]=PC_COBJ_REFERENCE_BANK
};

typedef struct {
    uint32_t part[FC_COBJ_VERTICES+1];
    uint32_t material_bytes;
    /* All banks use the same scratch allocation. An earlier model's
       entry must never satisfy a missing index in the current one. */
    uint16_t present[PC_COBJ_BANK_CAPACITY];
} Model;

static uint32_t read_model(uint32_t key,unsigned bytes) {
    if (bytes==4) return fc_get_u32(key);
    if (bytes==2) return fc_get_u16(key);
    return fc_get_u8(key);
}
static void write_model(uint32_t key,uint32_t value,unsigned bytes) {
    if (bytes==4) fc_set_u32(key,value);
    else if (bytes==2) fc_set_u16(key,value);
    else fc_set_u8(key,value);
}
static const FcModelStorage storage={read_model,write_model};

static const char *locate_parts(Model *model,uint32_t start,uint32_t bytes) {
    if (!fc_game_readable(start,bytes)) return "empty or truncated data";
    for (uint32_t offset=0;offset<bytes;) {
        if (bytes-offset<FC_COBJ_BODY) return "short chunk header";
        uint32_t chunk=start+offset;
        uint32_t length=fc_get_u32(chunk+FC_COBJ_SPAN);
        if (length<FC_COBJ_BODY || length>bytes-offset) return "invalid chunk length";
        offset+=length;
        FcModelChunk part=fc_model_chunk(fc_get_u32(chunk));
        if (part.section==FC_COBJ_UNKNOWN) continue;
        uint32_t address=chunk+part.offset;
        if (fc_model_geometry(part.section) || part.section==FC_COBJ_REFERENCES) {
            uint32_t index=fc_get_u32(chunk+FC_COBJ_INDEX);
            if (index>=PC_COBJ_BANK_CAPACITY) return "invalid geometry bank";
            if (part.section==FC_COBJ_REFERENCES &&
                (length<20 || fc_get_u32(address+4)>(length-20)/4))
                return "short geometry references";
            uint32_t bank=fc_get_u32(banks[part.section]);
            if (!fc_game_readable(bank,PC_COBJ_BANK_BYTES)) return "missing geometry storage";
            fc_set_u32(bank+4*index,address);
            model->present[index]|=1u<<part.section;
            continue;
        }
        switch (part.section) {
        case FC_COBJ_HEADER:
            if (length<PC_MODEL_SHADE+4) return "short model header";
            break;
        case FC_COBJ_BOXES:
            if (length<FC_COBJ_INDEX+PC_BOX_STRIDE+4) return "short bounds";
            break;
        case FC_COBJ_CLIPS:
            fc_set_u32(address,(length-FC_COBJ_BODY)/FC_COBJ_CLIP_BYTES);
            break;
        case FC_COBJ_MATERIALS:
            model->material_bytes=length-FC_COBJ_BODY;
            break;
        case FC_COBJ_MATERIAL_CHANNELS:
            if (fc_get_u32(chunk+FC_COBJ_INDEX)>(length-FC_COBJ_BODY)/FC_COBJ_CHANNEL_BYTES)
                return "short material channels";
            break;
        default: break;
        }
        model->part[part.section]=address;
    }
    if (!model->part[FC_COBJ_HEADER] || !model->part[FC_COBJ_BOXES] ||
        !model->part[FC_COBJ_MATERIALS] || !model->part[FC_COBJ_LINKS])
        return "missing required chunk";
    if ((fc_get_u32(model->part[FC_COBJ_HEADER]+PC_MODEL_FEATURES)&PC_MODEL_ARTICULATED) &&
        (!model->part[FC_COBJ_HIERARCHY] || !model->part[FC_COBJ_POSE_CHANNELS]))
        return "missing articulated model data";
    return NULL;
}

static int bind_table(const Model *parts,uint32_t model,uint32_t field,uint32_t index) {
    if (index>=PC_COBJ_BANK_CAPACITY || !(parts->present[index]&(1u<<FC_COBJ_REFERENCES))) return 0;
    uint32_t references=fc_get_u32(banks[FC_COBJ_REFERENCES]);
    uint32_t table=fc_get_u32(references+4*index);
    enum FcModelSection section=fc_model_chunk(fc_get_u32(table)).section;
    if (!fc_model_geometry(section)) return 0;
    uint32_t count=fc_get_u32(table+4);
    for (uint32_t i=0;i<count;i++) {
        uint32_t frame=fc_get_u32(table+8+4*i);
        if (frame>=PC_COBJ_BANK_CAPACITY || !(parts->present[frame]&(1u<<section))) return 0;
    }
    fc_set_u32(model+field,table+4);
    fc_model_bind_table(&storage,table,banks[section]);
    return 1;
}

static const char *bind_materials(uint32_t address,uint32_t bytes) {
    while (bytes) {
        unsigned size=fc_model_material_bytes(fc_get_u8(address));
        if (!size || size>bytes) return "invalid material record";
        if (size==FC_COBJ_TEXTURE) {
            uint32_t index=fc_get_u32(address+FC_COBJ_SHEET);
            if (index>=(PC_TERRAIN_POINTS-FC_DRAW_SHEETS)/4) return "invalid material sheet";
            uint32_t sheet=fc_get_u32(fc_draw_sheet_slot(index));
            fc_model_install_sheet(&storage,address,sheet,0);
        }
        address+=size;
        bytes-=size;
    }
    return NULL;
}

static void bind_channels(uint32_t model,uint32_t channels) {
    uint32_t features=fc_get_u32(model+PC_MODEL_FEATURES);
    fc_set_u32(model+PC_MODEL_MATERIAL_CHANNELS,channels);
    fc_set_u32(model+PC_MODEL_FEATURES,pc_model_channel_flags(features,channels!=0));
    if (!channels) return;
    fc_model_prepend(&storage,PC_MODEL_SURFACES,channels);
    uint32_t record=channels+FC_COBJ_BODY;
    uint32_t frames=record+FC_COBJ_CHANNEL_BYTES*fc_get_u32(channels+FC_COBJ_INDEX);
    for (uint32_t i=0;fc_model_more_channels(i,fc_get_u32(channels+FC_COBJ_INDEX));i++) {
        fc_model_bind_channel(&storage,record,frames,model+PC_MODEL_MATERIALS);
        record+=FC_COBJ_CHANNEL_BYTES;
    }
}

static const char *decode(uint32_t resource) {
    Model parts={0};
    const char *problem=locate_parts(&parts,fc_get_u32(resource),fc_get_u32(resource+32));
    if (problem) return problem;
    uint32_t model=parts.part[FC_COBJ_HEADER],boxes=parts.part[FC_COBJ_BOXES];
    fc_set_u32(model+PC_MODEL_BOXES,boxes);
    fc_set_u32(boxes+PC_BOX_STRIDE,pc_model_box_stride(fc_get_u32(model+PC_MODEL_FEATURES)));
    uint32_t normals=fc_get_u32(model+PC_MODEL_NORMALS);
    fc_set_u32(model+PC_MODEL_MATERIALS,parts.part[FC_COBJ_MATERIALS]);
    fc_set_u32(model+PC_MODEL_LINKS,parts.part[FC_COBJ_LINKS]);
    if (!bind_table(&parts,model,PC_MODEL_NORMALS,normals) ||
        !bind_table(&parts,model,PC_MODEL_VERTICES,fc_get_u32(model+PC_MODEL_VERTICES)) ||
        !bind_table(&parts,model,PC_MODEL_RADII,fc_get_u32(model+PC_MODEL_RADII)))
        return "invalid geometry table";
    problem=bind_materials(fc_get_u32(model+PC_MODEL_MATERIALS),parts.material_bytes);
    if (problem) return problem;
    bind_channels(model,parts.part[FC_COBJ_MATERIAL_CHANNELS]);

    uint32_t palette=parts.part[FC_COBJ_PALETTE];
    if (palette) {
        fc_set_u32(palette+4,fc_get_u32(model+PC_MODEL_LINKS)+4);
        fc_model_prepend(&storage,PC_MODEL_PALETTES,palette);
    }
    if (fc_get_u32(model+PC_MODEL_FEATURES)&PC_MODEL_ARTICULATED) {
        fc_set_u32(model+PC_MODEL_HIERARCHY,parts.part[FC_COBJ_HIERARCHY]);
        fc_set_u32(model+PC_MODEL_POSE_CHANNELS,parts.part[FC_COBJ_POSE_CHANNELS]);
    }
    fc_set_u32(model+PC_MODEL_CLIPS,parts.part[FC_COBJ_CLIPS]);
    fc_set_u32(model+PC_MODEL_SHADE,parts.part[FC_COBJ_SHADE]);
    fc_set_u32(resource,model);
    return NULL;
}

int fc_load_model(uint32_t resource) {
    if (fc_has_descriptor(resource)) {
        fc_discard_duplicate(resource);
        return 1;
    }
    const char *problem=decode(resource);
    if (problem) {
        fprintf(stderr,"Cannot load mission model %u (%s)\n",fc_get_u32(resource+28),problem);
        fc_pool_free(resource);
        return 0;
    }
    fc_set_u32(resource+8,0);
    fc_add_descriptor(resource);
    return 1;
}
