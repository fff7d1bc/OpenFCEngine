/* Each Sect owns its relocated cell tables. ScTA and SLFX records bind
   to the most recent section in this resource, in file order. */
#include "level_terrain.h"
#include "descriptor_list.h"
#include "game_pool.h"
#include "platform/records.h"
#include "gameplay/physics/rewrite_terrain_layout.h"
#include "rendering/effects/animation_channels.h"
#include "rendering/view/native_buffer.h"
#include "rendering/view/rewrite_view_layout.h"
#include <stdio.h>

enum {
    SECT=0x53656374, SCTA=0x53635441, SLFX=0x534c4658,
    SECTION_ROWS=970,
    GRID_CAPACITY=(PC_VIEW_FIELDS-PC_LIGHT_GRIDS)/4
};

/* Publish links only once the entire descriptor is valid. */
typedef struct {
    uint32_t base,limit,animations;
    uint32_t grids[GRID_CAPACITY];
    unsigned count,dynamic;
} Section;

static int bind_section(Section *section,uint32_t base,uint32_t length) {
    if (length<PC_TERRAIN_SECTION_HEADER) return 0;
    int rows=(int16_t)fc_get_u16(base+SECTION_ROWS);
    int words=(int16_t)fc_get_u16(base+10);
    if (rows<0 || words<0) return 0;
    uint32_t first=base+PC_TERRAIN_SECTION_HEADER+4*rows;
    uint32_t second=first+2*words;
    uint32_t third=second+2*fc_get_u16(base+8);
    if (third>base+length) return 0;
    section->base=base;
    section->limit=base+length;
    fc_set_u32(base+8,first);
    fc_set_u32(base,second);
    fc_set_u32(base+4,third);
    fc_set_u8(base+PC_SECTION_LIGHT_GRID,255);
    return 1;
}

static int bind_animations(Section *section,uint32_t chunk,uint32_t length) {
    if (!section->base || length<12) return 0;
    uint32_t count=fc_get_u32(chunk+8);
    if (count>(length-12)/PC_CHANNEL_BYTES) return 0;
    uint32_t p=chunk+12,frames=p+count*PC_CHANNEL_BYTES;
    uint32_t cells=fc_get_u32(section->base+8);
    for (unsigned i=0;i<count;i++,p+=PC_CHANNEL_BYTES) {
        uint32_t src=fc_get_u32(p+8),dest=fc_get_u32(p+12);
        unsigned mode=fc_get_u8(p+2),size=fc_get_u8(p+3)&1?8:6;
        unsigned n=fc_get_u8(p);
        if (!n || fc_get_u8(p+1)>=n || (mode==2 && n<2)) return 0;
        uint32_t available=chunk+length-frames;
        if (src>available || n*size>available-src) return 0;
        available=section->limit-cells;
        if (dest>available || size>available-dest) return 0;
        fc_set_u32(p+8,frames+src);
        fc_set_u32(p+12,cells+dest);
        if (mode>=16) {
            uint32_t remainder;
            int16_t time=(int16_t)fc_get_u16(p+4);
            fc_set_u16(p+4,fc_sector_period(n,time,&remainder));
        }
    }
    fc_set_u32(chunk,section->animations);
    section->animations=chunk;
    return 1;
}

static int bind_light(Section *section,uint32_t key) {
    if (!section->base) return 0;
    if ((key>>28)==1) {
        section->dynamic=1;
        key&=0xffffff03;
    }
    unsigned index=section->count;
    while (index && section->grids[index-1]!=key) --index;
    if (index) --index;
    else {
        if (section->count==GRID_CAPACITY) return 0;
        index=section->count++;
        section->grids[index]=key;
    }
    fc_set_u8(section->base+PC_SECTION_LIGHT_GRID,index);
    return 1;
}

static const char *decode(uint32_t id,uint32_t data,uint32_t bytes) {
    uint32_t directory=fc_get_u32(PC_TERRAIN_SECTIONS);
    if (id>=FC_LEVEL_SECTION_COUNT || !fc_game_readable(directory,4*FC_LEVEL_SECTION_COUNT))
        return "invalid section directory";
    if (!fc_game_readable(data,bytes)) return "empty or truncated section";
    unsigned count=fc_get_u8(PC_LIGHT_GRID_COUNT);
    if (count>GRID_CAPACITY) return "invalid light grid count";
    Section section={.animations=fc_get_u32(PC_TERRAIN_MATERIALS),.count=count};
    for (unsigned i=0;i<count;i++) section.grids[i]=fc_get_u32(PC_LIGHT_GRIDS+4*i);
    while (bytes) {
        if (bytes<8) return "short chunk header";
        uint32_t length=fc_get_u32(data+4);
        if (length<8 || length>bytes) return "invalid chunk length";
        switch (fc_get_u32(data)) {
        case SECT:
            if (!bind_section(&section,data,length)) return "invalid cell tables";
            break;
        case SCTA:
            if (!bind_animations(&section,data,length)) return "invalid section animations";
            break;
        case SLFX:
            if (length<12 || !bind_light(&section,fc_get_u32(data+8)))
                return "invalid section light";
            break;
        }
        data+=length;
        bytes-=length;
    }
    if (!section.base) return "missing section";
    fc_set_u32(directory+4*id,section.base);
    fc_set_u32(PC_TERRAIN_MATERIALS,section.animations);
    for (unsigned i=count;i<section.count;i++) fc_set_u32(PC_LIGHT_GRIDS+4*i,section.grids[i]);
    fc_set_u8(PC_LIGHT_GRID_COUNT,section.count);
    if (section.dynamic) fc_set_u8(PC_GRID_DYNAMIC,1);
    return NULL;
}

int fc_load_level_section(uint32_t resource) {
    uint32_t id=fc_get_u32(resource+PC_RESOURCE_ID);
    const char *problem=decode(id,fc_get_u32(resource),fc_get_u32(resource+32));
    if (problem) {
        fprintf(stderr,"Cannot load mission section %u (%s)\n",id,problem);
        fc_pool_free(resource);
        return 0;
    }
    fc_add_descriptor(resource);
    return 1;
}
