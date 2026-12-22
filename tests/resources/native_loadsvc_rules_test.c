/* Mission units and mutable Cobj model bindings without a running game. */
#include <assert.h>
#include <limits.h>
#include <string.h>
#include "resources/native_loadsvc.h"
#include "rendering/models/rewrite_model_layout.h"
#include "gameplay/weapons/native_weapon.h"

static void units(void) {
    assert(fc_definition_ticks(32)==601);
    for (int32_t v=INT16_MIN;v<=INT16_MAX;++v) {
        uint32_t magnitude=(uint32_t)(v<0?-v:v);
        int32_t sign=v<0?-1:1;
        assert(fc_definition_ticks(v)==sign*(int32_t)((magnitude<<12)/218));
        assert(fc_definition_speed(v)==sign*(int32_t)(magnitude/300));
        assert(fc_definition_acceleration(v)==sign*(int32_t)((magnitude<<8)/300));
        for (int half=0;half<=1;++half) {
            unsigned bits=half?1:2;
            uint32_t round_up=v<0?(1u<<bits)-1:0;
            unsigned option=half?FC_AMMO_HALF:FC_AMMO_QUARTER;
            FcSupplyScale s=fc_supply_scale((uint32_t)v,option);
            assert((int32_t)s.increment==sign*(int32_t)((magnitude+round_up)>>bits));
        }
    }
    assert((int32_t)fc_supply_scale(INT32_MIN,FC_AMMO_HALF).increment==INT32_MIN/2);
    assert((int32_t)fc_supply_scale(INT32_MAX,FC_AMMO_QUARTER).increment==INT32_MAX/4);
}

static void palettes(void) {
    const uint8_t expected[3][6]={{96,48,0,127,127,127},{64,64,64,96,48,0},{64,64,96,127,96,0}};
    for (int player=0;player<=1;++player) for (int alternate=0;alternate<=1;++alternate) {
        FcAreaPalette pair=fc_area_palette(player,alternate);
        const uint8_t *colors=expected[player?1+alternate:0];
        assert(!memcmp(pair.base,colors,3));
        assert(!memcmp(pair.boost,colors+3,3));
    }
}

static uint32_t disk_tag(const char *text) {
    return (uint32_t)text[0]|(uint32_t)text[1]<<8|(uint32_t)text[2]<<16|(uint32_t)text[3]<<24;
}

static void chunks(void) {
    static const struct {
        const char *tag;
        enum FcModelSection section;
        unsigned offset;
        int geometry;
    } cases[]={
        {"IGD4",FC_COBJ_HEADER,0,0},{"LAD3",FC_COBJ_PALETTE,0,0},
        {"ATD3",FC_COBJ_MATERIAL_CHANNELS,0,0},{"BBD3",FC_COBJ_BOXES,8,0},
        {"SHD3",FC_COBJ_SHADE,8,0},{"DmnA",FC_COBJ_CLIPS,8,0},
        {"YHD3",FC_COBJ_HIERARCHY,12,0},{"IMD3",FC_COBJ_POSE_CHANNELS,12,0},
        {"LQD3",FC_COBJ_LINKS,12,0},{"LTD3",FC_COBJ_MATERIALS,12,0},
        {"FRD3",FC_COBJ_REFERENCES,12,0},{"LRD3",FC_COBJ_RADII,12,1},
        {"LND4",FC_COBJ_NORMALS,12,1},{"LVD4",FC_COBJ_VERTICES,12,1},
        {"LVD3",FC_COBJ_UNKNOWN,0,0}
    };
    for (unsigned i=0;i<sizeof cases/sizeof cases[0];++i) {
        FcModelChunk found=fc_model_chunk(disk_tag(cases[i].tag));
        assert(found.section==cases[i].section && found.offset==cases[i].offset);
        assert(fc_model_geometry(found.section)==cases[i].geometry);
    }
    /* A skipped chunk still consumes its span. The next known chunk
       can end exactly at the byte limit even across address wrap. */
    FcModelAdvance skipped=fc_model_advance(0xfffffff8u,0xfffffff8u,20,36);
    assert(skipped.next==12 && skipped.consumed==20 && skipped.more);
    FcModelAdvance end=fc_model_advance(0xfffffff8u,skipped.next,16,36);
    assert(end.next==28 && end.consumed==36 && !end.more);
    assert(!fc_model_advance(12,12,20,19).more);
    assert(fc_model_advance(12,12,20,UINT32_MAX).more);
    assert(pc_model_box_stride(0xaabb0012)==288);
    assert(pc_model_box_stride(UINT32_MAX)==0xffff0);
    assert(pc_model_channel_flags(0x82000005,1)==0x83000005);
    assert(pc_model_channel_flags(0x83000005,0)==0x82000005);
}

/* A mutable little-endian record. An optional write effect changes
   one other field, so stale tags or counts produce different results. */
static uint8_t data[256];
static struct { uint32_t address,value; int width; } accesses[24];
static unsigned used;
static struct { uint32_t on,address,value; unsigned width; } change;

static void reset(void) {
    memset(data,0,sizeof data);
    used=change.width=0;
}

static void put(uint32_t address,uint32_t value,unsigned width) {
    assert(width<=4 && address<=sizeof data-width);
    for (unsigned i=0;i<width;i++) data[address+i]=(uint8_t)(value>>(8*i));
}
static uint32_t get(uint32_t address,unsigned width) {
    assert(width<=4 && address<=sizeof data-width);
    uint32_t value=0;
    for (unsigned i=0;i<width;i++) value|=(uint32_t)data[address+i]<<(8*i);
    return value;
}
static void record(uint32_t address,uint32_t value,int width) {
    assert(used<sizeof accesses/sizeof accesses[0]);
    accesses[used].address=address;
    accesses[used].value=value;
    accesses[used++].width=width;
}
static uint32_t fetch(uint32_t address,unsigned width) {
    uint32_t value=get(address,width);
    record(address,value,(int)width);
    return value;
}
static void publish(uint32_t address,uint32_t value,unsigned width) {
    record(address,value,-(int)width);
    put(address,value,width);
    if (change.width && address==change.on) {
        put(change.address,change.value,change.width);
        change.width=0;
    }
}
static const FcModelStorage io={fetch,publish};
static void after_write(uint32_t on,uint32_t address,uint32_t value,unsigned width) {
    change.on=on;
    change.address=address;
    change.value=value;
    change.width=width;
}
static void expect(unsigned i,int width,uint32_t address,uint32_t value) {
    assert(i<used && accesses[i].width==width && accesses[i].address==address);
    assert(accesses[i].value==value);
}

static void reference_tables(void) {
    reset();
    FcModelTable empty=fc_model_bind_table(&io,8,16);
    assert(!empty.cursor && !empty.bound && used==1);

    /* The first index aliases the bank pointer. Its replacement selects
       bank 96, and the same store exposes a second table entry. */
    reset();
    put(12,1,4);
    put(16,32,4);
    put(20,2,4);
    put(160,96,4);
    put(104,0x12345678,4);
    after_write(16,12,2,4);
    FcModelTable grown=fc_model_bind_table(&io,8,16);
    assert(grown.bound==2 && grown.cursor==24 && used==11);
    expect(4,-4,16,96);
    expect(5,4,12,2);
    expect(7,4,16,96);
    expect(9,-4,20,0x12345678);
    expect(10,4,12,2);

    /* An unsigned high count still enters. It can shrink after one
       slot. The signed channel loop rejects the very same count. */
    reset();
    put(12,UINT32_MAX,4);
    put(60,80,4);
    put(80,42,4);
    after_write(16,12,0,4);
    FcModelTable shrunk=fc_model_bind_table(&io,8,60);
    assert(shrunk.bound==1 && shrunk.cursor==20 && used==6);
    assert(get(16,4)==42 && !fc_model_more_channels(0,UINT32_MAX));
    assert(!fc_model_more_channels(0,0) && fc_model_more_channels(0,1));
    assert(!fc_model_more_channels(1,1) && fc_model_more_channels(1,2));
    assert(fc_model_more_channels(UINT32_MAX,0));
}

static void materials(void) {
    /* Never run the PC loop on a zero-stride record. */
    for (unsigned tag=0;tag<256;++tag)
        assert(fc_model_material_bytes(tag)==(tag<2?4u:tag<4?16u:0u));
    for (unsigned tag=2;tag<=3;++tag) {
        reset();
        put(32,5-tag,1);
        after_write(44,32,tag,1);
        uint8_t seen=fc_model_install_sheet(&io,32,0xc0ffee,0x5a);
        assert(seen==tag && used==(tag==3?3u:2u));
        expect(0,-4,44,0xc0ffee);
        expect(1,1,32,tag);
        if (tag==3) expect(2,-1,32,0x5a);
    }
}

static void channels(void) {
    reset();
    put(64,120,4);
    assert(fc_model_prepend(&io,64,80)==120);
    expect(0,4,64,120);
    expect(1,-4,80,120);
    expect(2,-4,64,80);
    assert(fc_model_prepend(&io,64,100)==80);
    assert(get(64,4)==100 && get(100,4)==80 && get(80,4)==120);

    static const struct {
        uint8_t kind,frames;
        int16_t period;
        uint16_t result;
    } cases[]={
        {15,3,-2,(uint16_t)-2},{16,3,-2,(uint16_t)-21845},{16,3,2,21845},
        {16,0,5,0},{16,2,0,0},{16,1,1,0},{17,1,4,32768},{255,255,1,514}
    };
    for (unsigned i=0;i<sizeof cases/sizeof cases[0];++i) {
        reset();
        put(32,cases[i].frames,1);
        put(34,cases[i].kind,1);
        put(36,(uint16_t)cases[i].period,2);
        put(40,11,4);
        put(44,7,4);
        /* The frame offset aliases the material pointer. Observe the
           new value. The material store changes kind after its read. */
        after_write(44,34,cases[i].kind<16?16:15,1);
        fc_model_bind_channel(&io,32,100,40);
        expect(0,4,40,11);
        expect(1,4,44,7);
        expect(2,-4,40,111);
        expect(3,4,40,111);
        expect(4,1,34,cases[i].kind);
        expect(5,-4,44,118);
        assert(get(36,2)==cases[i].result);
        if (cases[i].kind<16) assert(used==6);
        else {
            assert(used==9);
            expect(6,2,36,(uint16_t)cases[i].period);
            expect(7,1,32,cases[i].frames);
            expect(8,-2,36,cases[i].result);
        }
    }
}

int main(void) {
    units();
    palettes();
    chunks();
    reference_tables();
    materials();
    channels();
    return 0;
}
