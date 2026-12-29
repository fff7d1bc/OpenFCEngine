/* Generated data only. No game installation, window or GL required. */
#include "rendering/opengl/texture_mode.h"
void fc_art_enlarge(uint16_t *dst,const uint16_t *source,
                    const uint8_t *indices,const uint8_t *neutral,int mode);
#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint16_t src[FC_PAGE_PIXELS];
static uint8_t idx[FC_PAGE_PIXELS],pal[512];
static uint16_t storage[FC_PAGE_PIXELS*16+2],other[FC_PAGE_PIXELS*16];

static uint16_t *enlarge(int mode) {
    unsigned size=fc_texture_scale(mode);
    size=size*size*FC_PAGE_PIXELS;
    memset(storage,0xcd,sizeof storage);
    fc_art_enlarge(storage+1,src,idx,pal,mode);
    assert(storage[0]==0xcdcd && storage[size+1]==0xcdcd);
    return storage+1;
}

static void coverage(void) {
    const unsigned p=123*256+124;
    for (unsigned i=0;i<FC_PAGE_PIXELS;i++) src[i]=0x7c00;
    for (unsigned kind=0;kind<3;kind++) {
        memset(idx,1,sizeof idx);
        src[p]=kind==2 ? 0x801f : 0x001f;
        idx[p]=kind==0 ? 0 : 2;
        pal[4]=kind==1 ? 32 : 0;
        for (int mode=FC_TEXTURE_2X;mode<FC_TEXTURE_COUNT;mode++) {
            const uint16_t *out=enlarge(mode);
            unsigned s=fc_texture_scale(mode);
            for (unsigned y=0;y<256*s;y++) for (unsigned x=0;x<256*s;x++)
                assert((out[y*256*s+x]&0x7fff)==(src[y/s*256+x/s]&0x7fff));
        }
    }
}

static void transpose(void) {
    memset(idx,1,sizeof idx);
    unsigned seed=17;
    for (unsigned i=0;i<FC_PAGE_PIXELS;i++) {
        seed=seed*1664525u+1013904223u;
        src[i]=(uint16_t)(((seed>>16)&0x7fff)|1);
    }
    for (int mode=FC_TEXTURE_2X;mode<FC_TEXTURE_COUNT;mode++) {
        unsigned w=256*fc_texture_scale(mode);
        memcpy(other,enlarge(mode),w*w*2);
        for (int j=0;j<256;j++) for (int i=0;i<j;i++) {
            uint16_t tmp=src[j*256+i]; src[j*256+i]=src[i*256+j]; src[i*256+j]=tmp;
        }
        const uint16_t *out=enlarge(mode);
        for (unsigned i=0;i<w;i++) for (unsigned j=0;j<w;j++)
            assert(other[i*w+j]==out[j*w+i] && out[j*w+i]<32768);
    }
}

static void contrast(void) {
    /* A high-contrast stroke with a shaded outer edge, beside a fine
       low-contrast surface. Keep it neutral without widening its base. */
    memset(idx,1,sizeof idx);
    for(int i=0;i<FC_PAGE_PIXELS;i++) {
        unsigned x=i%256;
        unsigned v=x==101?16:x==100 || x==102?10:2;
        src[i]=(uint16_t)(v*0x421);
    }
    memcpy(other,enlarge(FC_TEXTURE_4X),sizeof other);
    const uint16_t *sharp=enlarge(FC_TEXTURE_4X_SHARP);
    int stronger=0;
    for(int x=98*4;x<105*4;x++) {
        unsigned v=sharp[x]&31;
        assert(sharp[x]==v*0x421 && v>=2 && v<=16);
        assert(sharp[x]==sharp[203*4-1-x]);
        stronger+=v>(other[x]&31);
    }
    assert(stronger>0);
}

int main(void) {
    assert(!fc_texture_scale(FC_TEXTURE_ORIGINAL) && !fc_texture_scale(-1));
    assert(!fc_texture_scale(FC_TEXTURE_COUNT) && fc_texture_scale(FC_TEXTURE_DIRECT)==1);
    assert(fc_texture_scale(FC_TEXTURE_2X)==2 && fc_texture_scale(FC_TEXTURE_4X)==4
           && fc_texture_scale(FC_TEXTURE_4X_SHARP)==4);
    memset(idx,1,sizeof idx);
    for (int i=0;i<FC_PAGE_PIXELS;i++) src[i]=0x7c1f;
    for (int mode=FC_TEXTURE_2X;mode<FC_TEXTURE_COUNT;mode++) {
        const uint16_t *out=enlarge(mode);
        unsigned w=256*fc_texture_scale(mode);
        for (unsigned i=0;i<w*w;i++) assert(out[i]==0x7c1f);
    }
    contrast();
    coverage();
    transpose();
    puts("PASS pixel bounds, diagonal choice, colour, contrast, transparency and orientation");
    return 0;
}
