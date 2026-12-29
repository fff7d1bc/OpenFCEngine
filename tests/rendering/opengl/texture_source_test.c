/* The loader may free the source immediately, then reload another bitmap
   at both old addresses. Use deliberately unaligned synthetic data. */
#include "rendering/opengl/texture_source.h"
#include "platform/game_memory.h"
#include "platform/rewrite_display_layout.h"
#include "rendering/rewrite_draw_layout.h"
#include "resources/game_pool.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

void fc_check_register_bitmap(uint32_t item);
void fc_texture_reset(void);
void fc_texture_forget(unsigned slot);
void fc_texture_capture(unsigned slot,uint32_t bank,uint32_t asset,uint32_t size,
                        uint32_t descriptor,const uint8_t *(*read)(uint32_t,size_t));

enum {
    ASSET=0x13000000, BANK=0x14000000, INDEX=BANK+64,
    COUNT=65536, CCB=12, PX16=76+8, PLUT=PX16+COUNT*2+20,
    SIZE=PLUT+512, INSTALLED=64+COUNT+64*512
};
static uint8_t input[SIZE+1],memory[INSTALLED+1];
static uint8_t *const data=input+1,*const image=memory+1;
static uint16_t decoded[COUNT];
static unsigned reads,blocked;

static void put(uint8_t *p,uint32_t v) {
    for (unsigned i=0;i<4;i++) p[i]=(uint8_t)(v>>(i*8));
}
static const uint8_t *span(uint32_t address,size_t bytes) {
    reads++;
    if (address==blocked) return NULL;
    if (address==BANK && bytes==INSTALLED) return image;
    if (address==ASSET && bytes<=SIZE) return data;
    assert(0);
    return NULL;
}

static void prepare(unsigned slot) {
    memset(data,0,SIZE);
    memcpy(data," BCC",4);
    put(data+4,76);
    put(data+CCB+40,ASSET+PX16);
    put(data+CCB+44,ASSET+PLUT-8);
    memcpy(data+PX16-8,"61XP",4);
    put(data+PX16-4,COUNT*2+8);
    /* Exercise every source word, including zero and marked black. */
    for (unsigned i=0;i<COUNT;i++) {
        data[PX16+i*2]=(uint8_t)i;
        data[PX16+i*2+1]=(uint8_t)(i>>8);
    }
    memcpy(data+PLUT-20,"TULP",4);
    put(data+PLUT-16,532);
    put(data+PLUT,0xffff0000);
    memset(image,0,INSTALLED);
    put(image+36,0x70000|slot);
    put(image+40,INDEX);
    put(image+44,INDEX+COUNT+32*512);
    put(image+48,INDEX+COUNT);
    memset(image+65,1,COUNT-1);
    for (unsigned level=0;level<64;level++) {
        unsigned light=level<32?level-(level>16):31;
        put(image+64+COUNT+level*512+2,(light<<11)|(light<<6)|32|light);
    }
}
static void capture(unsigned slot) {
    fc_texture_capture(slot,BANK,ASSET,SIZE,ASSET+CCB,span);
}
static uint64_t resolve(unsigned slot,uint64_t known,uint16_t *out) {
    return fc_texture_original(slot,INDEX,image+64,image+64+COUNT,known,out);
}
static void lifetime(void) {
    prepare(0);
    capture(0);
    uint64_t first=resolve(0,0,NULL);
    assert(first && !resolve(10,0,NULL));
    fc_texture_page pages[FC_TEXTURE_SHEETS];
    fc_texture_pages(pages);
    assert(pages[0].serial==first && !pages[10].serial && !pages[10].source);
    assert(!memcmp(pages[0].indices,image+64,COUNT));
    assert(!memcmp(pages[0].neutral,image+64+COUNT+32*512,512));
    memset(data,0,SIZE);
    assert(resolve(0,0,decoded)==first);
    assert(!memcmp(pages[0].source,decoded,COUNT*2));
    for (unsigned i=0;i<COUNT;i++) assert(decoded[i]==i);
    decoded[0]=42;
    assert(resolve(0,first,decoded)==first && decoded[0]==42);
    assert(!fc_texture_original(0,INDEX+1,image+64,image+64+COUNT,0,decoded));
    assert(!fc_texture_original(0,INDEX,NULL,image+64+COUNT,0,decoded));
    assert(!fc_texture_original(0,INDEX,image+64,NULL,0,decoded));
    image[64+COUNT-1]^=1;
    assert(!resolve(0,0,decoded));
    image[64+COUNT-1]^=1;
    image[INSTALLED-1]^=1;
    assert(!resolve(0,first,decoded) && decoded[0]==42);
    image[INSTALLED-1]^=1;
    assert(resolve(0,first,NULL)==first);

    /* Identical indexed data cannot identify a new source colour. */
    prepare(0);
    data[PX16+2]=77;
    capture(0);
    uint64_t second=resolve(0,first,decoded);
    assert(second && second!=first && decoded[1]==77);
    prepare(10);
    capture(10);
    assert(resolve(10,0,NULL));
    fc_texture_forget(10);
    assert(!resolve(10,0,NULL) && resolve(0,0,NULL)==second);
    capture(10);
    fc_texture_reset();
    fc_texture_pages(pages);
    for(unsigned i=0;i<FC_TEXTURE_SHEETS;i++)assert(!pages[i].serial);
    fc_texture_enable(0);
    prepare(0);capture(0);assert(!resolve(0,0,NULL));
    fc_texture_enable(1);
    assert(!resolve(10,0,NULL) && !resolve(0,0,NULL));
    prepare(0);
    capture(0);
    assert(resolve(0,first,decoded)!=first && decoded[1]==1);
}
static void invalid(void) {
    prepare(0);
    capture(0);
    reads=0;
    capture(11);
    fc_texture_forget(UINT32_MAX);
    assert(!reads && !resolve(11,0,NULL) && resolve(0,0,NULL));
    fc_texture_capture(0,BANK,ASSET,UINT32_MAX,ASSET+CCB,span);
    fc_texture_capture(0,BANK,BANK,SIZE,BANK+CCB,span);
    fc_texture_capture(0,BANK,0x7effff00,SIZE,ASSET+CCB,span);
    fc_texture_capture(0,UINT32_MAX,ASSET,SIZE,ASSET+CCB,span);
    fc_texture_capture(0,0,ASSET,SIZE,ASSET+CCB,span);
    assert(!reads && !resolve(0,0,NULL));
    for (unsigned i=0;i<2;i++) {
        blocked=i?ASSET:BANK;
        capture(0);
        assert(!resolve(0,0,NULL));
    }
    blocked=0;
    fc_texture_capture(0,BANK,ASSET,SIZE-1,ASSET+CCB,span);
    assert(!resolve(0,0,NULL));
    fc_texture_capture(0,BANK,ASSET,SIZE,ASSET+CCB+4,span);
    assert(!resolve(0,0,NULL));
    unsigned fields[]={36,38,40,44,48,INSTALLED-1};
    for (unsigned i=0;i<sizeof fields/sizeof *fields;i++) {
        image[fields[i]]^=1;
        capture(0);
        image[fields[i]]^=1;
        assert(!resolve(0,0,NULL));
    }
    unsigned chunks[]={0,4,CCB+40,CCB+44,PX16-8,PX16-4,PLUT-20,PLUT-16,PLUT+3};
    for (unsigned i=0;i<sizeof chunks/sizeof *chunks;i++) {
        data[chunks[i]]^=1;
        capture(0);
        data[chunks[i]]^=1;
        assert(!resolve(0,0,NULL));
    }
    capture(0);
    assert(resolve(0,0,NULL));
    memcpy(data+PX16-8,"TADP",4);
    capture(0);
    assert(!resolve(0,0,NULL));
    put(data+4,0);
    capture(0);
    assert(!resolve(0,0,NULL));
}
/* The mission path must publish the installed bank before release and
   copy any original art while the upload is still owned by the loader. */
enum { LOOKUP=SIZE+8, ITEM=ASSET+LOOKUP+1024 };
static unsigned allocations,releases;

uint32_t fc_pool_alloc(uint32_t bytes,uint32_t kind) {
    assert(bytes==INSTALLED && kind==2 && allocations==releases);
    allocations++;
    return BANK;
}
void fc_pool_free(uint32_t item) {
    assert(item==ITEM && allocations==releases+1);
    uint32_t bank;
    memcpy(&bank,fc_game_pointer(FC_DRAW_SHEETS),sizeof bank);
    assert(bank==BANK);
    releases++;
}
static void registration(void) {
    assert(fc_game_storage_begin());
    assert(fc_map_record_pages(ASSET>>16,3*65536));
    assert(fc_map_record_pages(BANK>>16,2*65536));
    uint8_t *asset=fc_game_pointer(ASSET),*bank=fc_game_pointer(BANK),*item=fc_game_pointer(ITEM);
    prepare(0);
    memcpy(asset,data,SIZE);
    put(asset+CCB+36,7u<<16);
    memcpy(asset+SIZE,"pUkL",4);
    put(asset+SIZE+4,1032);
    memset(asset+LOOKUP,1,1024); /* one candidate for every nonzero word */
    put(item,ASSET);put(item+28,1);put(item+32,LOOKUP+1024);
    *(uint8_t *)fc_game_pointer(PC_DISPLAY_RGB565)=1;
    fc_check_register_bitmap(ITEM);
    assert(allocations==1 && releases==1);
    assert(!memcmp(bank+64,image+64,INSTALLED-64));
    uint64_t serial=fc_texture_original(0,INDEX,bank+64,bank+64+COUNT,0,decoded);
    assert(serial && decoded[0]==0 && decoded[0xffff]==0xffff);

    /* Valid software data with a partial trailing chunk cannot supply HD. */
    put(item+32,LOOKUP+1023);
    /* Keep a complete lookup before appending malformed tail bytes. */
    put(asset+SIZE+4,1030);
    fc_check_register_bitmap(ITEM);
    assert(allocations==2 && releases==2 && !resolve(0,0,NULL));
    assert(!memcmp(bank+64,image+64,INSTALLED-64));

    /* RGB555 keeps the original marker high and never publishes a page. */
    put(asset+SIZE+4,1032);
    put(item+32,LOOKUP+1024);
    *(uint8_t *)fc_game_pointer(PC_DISPLAY_RGB565)=0;
    fc_check_register_bitmap(ITEM);
    assert(allocations==3 && releases==3 && !resolve(0,0,NULL));
    assert(bank[64+COUNT+2]==0 && bank[64+COUNT+3]==128);
    put(item+32,7);
    fc_check_register_bitmap(ITEM);
    assert(allocations==4 && releases==4);
    fc_unmap_record_pages(ASSET>>16);
    fc_unmap_record_pages(BANK>>16);
    fc_game_storage_end();
}

int main(void) {
    lifetime();
    invalid();
    registration();
    puts("PASS texture source words, stable copies, invalidation, reused addresses and malformed sheets");
    return 0;
}
