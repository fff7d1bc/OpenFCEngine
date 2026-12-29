/* The menu opens media through the host. Exercise its real stream reader
   with a bounded two-member file, including padding and the final trailer. */
#include "platform/game_files.h"
#include "platform/records.h"
#include "platform/rewrite_display_layout.h"
#include "resources/bitmap.h"
#include <string.h>
#include <assert.h>

typedef struct {
    uint8_t *pixels;
    int32_t width,height,pitch;
} FcSurface;
uint32_t fc_bitmap_load(uint32_t path);
void fc_bitmap_release(uint32_t image);
uint32_t fc_bitmap_at(uint32_t list,uint32_t index);
uint32_t fc_bitmap_load_list(uint32_t name);
void fc_bitmap_free_list(uint32_t list);
int fc_bitmap_surface(uint32_t image,FcSurface *surface);

enum { NAME=0x500000, MEMBER=61, BYTES=4+2*MEMBER };
static uint8_t input[BYTES];
static size_t available;
static unsigned opened,closed;

FILE *fc_game_open(const char *name) {
    assert(!strcmp(name,"C:\\\\atlas.bin") || !strcmp(name,"image.bmp"));
    FILE *f=tmpfile();
    assert(f && available<=sizeof input);
    size_t start=!strcmp(name,"image.bmp")?4:0;
    assert(fwrite(input+start,1,available-start,f)==available-start);
    rewind(f);
    ++opened;
    return f;
}
void fc_game_close(FILE *file) {
    assert(!fclose(file));
    ++closed;
}
void fc_game_exit(uint32_t code) {
    (void)code;
    assert(0);
}

static void member(uint8_t *p,uint8_t red) {
    p[0]='B';p[1]='M';p[2]=MEMBER;p[10]=54;p[14]=40;
    p[18]=1;p[22]=1;p[26]=1;p[28]=24;
    p[54]=8;p[55]=4;p[56]=red;p[57]=0xcc;
    p[58]=1;p[59]=2;p[60]=3;
}

int main(void) {
    assert(fc_game_storage_begin());
    strcpy(fc_game_pointer(NAME),"atlas.bin");
    input[0]=2;
    member(input+4,248);
    member(input+4+MEMBER,0);
    assert(!fc_bitmap_load_list(NAME) && !opened);
    assert(!strcmp(fc_game_pointer(0x499760),"C:\\\\atlas.bin"));
    fc_set_u8(PC_DISPLAY_ACTIVE,1);
    fc_set_u8(PC_DISPLAY_RGB565,1);
    for(available=0;available<BYTES;available++) {
        assert(!fc_bitmap_load_list(NAME));
        assert(opened==closed);
    }
    input[0]=255;
    assert(!fc_bitmap_load_list(NAME));
    input[0]=2;
    input[4+2]=53;
    assert(!fc_bitmap_load_list(NAME));
    input[4+2]=MEMBER;
    input[4+MEMBER+10]=55;
    assert(!fc_bitmap_load_list(NAME));
    input[4+MEMBER+10]=54;

    uint32_t list=fc_bitmap_load_list(NAME);
    assert(list && !fc_bitmap_at(list,0));
    FcSurface first,second;
    assert(fc_bitmap_surface(fc_bitmap_at(list,1),&first));
    assert(fc_bitmap_surface(fc_bitmap_at(list,2),&second));
    assert(first.width==1 && first.height==1 && first.pitch==4);
    assert(first.pixels[0]==33 && first.pixels[1]==248);
    assert(!first.pixels[2] && !first.pixels[3]);
    assert(second.pixels[0]==33 && !second.pixels[1]);
    fc_bitmap_free_list(list);

    unsigned previous=opened;
    strcpy(fc_game_pointer(NAME),"bad.name.bmp");
    assert(!fc_bitmap_load(NAME) && opened==previous);
    strcpy(fc_game_pointer(NAME),"image.bmp");
    uint32_t single=fc_bitmap_load(NAME);
    assert(single && fc_bitmap_surface(single,&first));
    fc_bitmap_release(single);
    assert(opened==closed && opened==previous+1);
    fc_game_storage_end();
    return 0;
}
