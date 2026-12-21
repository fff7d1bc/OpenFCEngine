/* Sheet tables are built in game memory. Publish only after every
   definition has its frame count, size exponent, palette and UV base. */
#include "native_sprites.h"
#include "rewrite_sprite_layout.h"
#include "rewrite_sprites_frame.h"

enum {
    PYR_PALETTES=0x4a2c04,
    PYR_PAGE=0x50e2d8, PYR_PAGE2=0x50e2dc,
    PYR_DISPLAY=0x511f90, PYR_RGB565=0x511ee0,
    PYR_COLORS=256, PYR_VARIANTS=64, PYR_LIGHT_BYTES=0x8004,
    PYR_NEUTRAL=0x4004, PYR_FRAME_BYTES=8
};

void fc_guest_pyrpublish(void) {
    g_eax=MEM32(g_esp+4);
    sprites_store(PC_SPRITE_ANIMATIONS,g_eax);
    g_esp+=4;
}

void fc_guest_pyrregister(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebp;
    g_ebp=MEM32(sp+8);
    g_eax=g_ebp*3;
    g_ecx=4+g_eax*4;
    SPRITES_INVOKE(sp-4,0x448843,FC_ENTRY(fc_guest_poolalloc),g_ecx,2);
    MEM32(sp+8)=g_eax;
    player_test(g_eax);
    if (!g_eax) {
        player_flags(FK_NARROW(FK_TEST,24),0,0,0);
    } else {
        player_test(g_ebp);
        sprites_store(g_eax,g_ebp);
        if ((int32_t)g_ebp>0) {
            MEM32(sp-8)=g_edi;
            MEM32(sp-12)=g_esi;
            MEM32(sp-16)=g_ebx;
            g_edi=MEM32(sp+4);
            g_ebx=0;
            g_esi=g_eax+4;
            do {
                uint32_t def=sprites_word(g_edi);
                g_eax=fc_frame_low8(g_eax,sprites_byte(def+2));
                sprites_store8(g_esi,g_eax);
                g_ecx=sprites_word(g_edi);
                g_edx=sprites_byte(g_ecx+3);
                player_test(0);
                SPRITES_INVOKE(sp-16,0x448878,FC_ENTRY(fc_guest_firstbit),g_edx);
                sprites_store8(g_esi+1,g_eax);
                g_ecx=sprites_word(PYR_PALETTES)+g_ebx+PYR_NEUTRAL;
                sprites_store(g_esi+4,g_ecx);
                g_edx=sprites_word(g_edi)+4;
                sprites_store(g_esi+8,g_edx);
                g_eax=0;
                g_ecx=fc_frame_low8(g_ecx,sprites_byte(g_esi));
                if (g_ecx&255) {
                    do {
                        g_ecx=sprites_word(g_edi)+PYR_FRAME_BYTES*g_eax+10;
                        uint32_t page=sprites_byte(g_ecx);
                        ++g_eax;
                        sprites_store8(g_ecx,page+128);
                        g_edx=sprites_byte(g_esi);
                    } while ((int32_t)g_eax<(int32_t)g_edx);
                }
                g_ebx+=PYR_LIGHT_BYTES;
                g_edi+=4;
                player_flags(FK_DEC,g_ebp,1,g_esi+12<g_esi);
                g_esi+=12;
            } while (--g_ebp);
            g_eax=MEM32(sp+8);
            g_ebx=MEM32(sp-16);
            g_esi=MEM32(sp-12);
            g_edi=MEM32(sp-8);
        }
        SPRITES_INVOKE(sp-4,0x4488d1,FC_ENTRY(fc_guest_pyrpublish),g_eax);
        g_eax=fc_frame_low8(g_eax,1);
    }
    g_ebp=MEM32(sp-4);
    g_esp=sp+4;
}

/* Copy variable-length frame definitions before building the palettes.
   The original re-reads both levels of the pointer table after storing. */
static void pyr_frames(uint32_t frame) {
    g_esi+=12;
    g_ebp=0;
    MEM32(frame+16)=g_esi;
    do {
        g_edx=sprites_byte(g_esi+2);
        g_ebx=4+PYR_FRAME_BYTES*g_edx;
        player_test(0);
        SPRITES_INVOKE(frame,0x448454,FC_ENTRY(fc_guest_poolalloc),g_ebx,2);
        g_ecx=sprites_word(PC_PYR_DEFINITIONS);
        sprites_store(g_ecx+4*g_ebp,g_eax);
        g_edx=sprites_word(PC_PYR_DEFINITIONS);
        g_edi=sprites_word(g_edx+4*g_ebp);
        sprites_copy(g_edi,g_esi,g_ebx/4,4);
        g_edi+=g_ebx;
        g_esi+=g_ebx;
        g_ecx=0; /* The block is 4+8*n bytes, including an empty REP MOVSB tail. */
        g_edx=MEM32(frame+16)+g_ebx;
        g_eax=MEM32(frame+20);
        ++g_ebp;
        MEM32(frame+16)=g_edx;
        g_esi=g_edx;
    } while ((int32_t)g_ebp<(int32_t)g_eax);
    g_ebx=g_eax;
}

/* Each palette contains 256 source colors. Keep one copy for every
   brightness level. The second half starts at normal brightness. */
static void pyr_lighting(uint32_t frame) {
    uint32_t src=g_esi+8;
    uint32_t table=g_eax,offset=0;
    MEM32(frame+36)=g_ebx;
    MEM32(frame+28)=0;
    do {
        uint32_t key=sprites_word(src);
        src+=4;
        sprites_store(table+offset,key);
        table=sprites_word(PYR_PALETTES);
        MEM32(frame+24)=src;
        g_edi=table+offset+4;
        for (unsigned level=0;level<PYR_VARIANTS;++level) {
            for (unsigned i=0;i<PYR_COLORS;++i) {
                uint16_t pixel=(uint16_t)sprites_half(src+i*2);
                int rgb565=!sprites_word(PYR_DISPLAY) && sprites_byte(PYR_RGB565);
                sprites_store16(g_edi,fc_sprite_tint(pixel,level,rgb565));
                g_edi+=2;
            }
        }
        MEM32(frame+32)=0;
        g_ebp=src-g_edi;
        src=MEM32(frame+24)+PYR_COLORS*2;
        offset=MEM32(frame+28)+PYR_LIGHT_BYTES;
        MEM32(frame+24)=src;
        MEM32(frame+28)=offset;
        --MEM32(frame+36);
        if (!MEM32(frame+36)) break;
        table=sprites_word(PYR_PALETTES);
    } while (1);
    g_esi=MEM32(frame+16);
    g_ebx=MEM32(frame+20);
}

/* Expand one rectangle at a time into the two 16-bit sheets. A source
   row is 256 bytes and a destination row is 512 bytes, even when the
   frame covers only a few columns. */
static void pyr_rectangles(uint32_t frame) {
    g_edi=0;
    MEM32(frame+44)=g_ebx;
    MEM32(frame+32)=0;
    do {
        uint32_t palette=sprites_word(PYR_PALETTES)+MEM32(frame+32)+PYR_NEUTRAL;
        g_eax=sprites_word(PC_PYR_DEFINITIONS);
        MEM32(frame+48)=palette;
        MEM32(frame+16)=0;
        g_esi=0;
        g_ecx=sprites_word(g_eax+g_edi);
        g_eax=fc_frame_low8(g_eax,sprites_byte(g_ecx+2));
        if (g_eax&255) {
            do {
                uint32_t table=sprites_word(PC_PYR_DEFINITIONS);
                MEM32(frame+24)=0;
                uint32_t def=sprites_word(table+g_edi);
                uint32_t item=def+PYR_FRAME_BYTES*g_esi;
                uint32_t y=sprites_byte(item+5);
                uint32_t x=sprites_byte(item+4);
                uint32_t page=sprites_byte(item+10);
                uint32_t origin=y*256+x;
                uint32_t src=sprites_word(PYR_PAGE+4*page)+origin;
                g_ebp=y;
                MEM32(frame+36)=src;
                MEM32(frame+28)=MEM32(frame+40)+(page*65536+origin)*2;
                if (sprites_byte(item+9)) {
                    g_ebp=PYR_FRAME_BYTES*g_esi+8;
                    do {
                        uint32_t dst=MEM32(frame+28);
                        if (sprites_byte(def+g_ebp)) {
                            uint32_t col=0;
                            do {
                                uint32_t index=sprites_byte(src+col);
                                uint32_t color=sprites_half(MEM32(frame+48)+index*2);
                                sprites_store16(dst+2*col,color);
                                table=sprites_word(PC_PYR_DEFINITIONS);
                                def=sprites_word(table+g_edi);
                                ++col;
                            } while (col<sprites_byte(def+g_ebp));
                        }
                        g_esi=MEM32(frame+16);
                        table=sprites_word(PC_PYR_DEFINITIONS);
                        src=MEM32(frame+36)+256;
                        MEM32(frame+28)+=512;
                        def=sprites_word(table+g_edi);
                        ++MEM32(frame+24);
                        uint32_t height=sprites_byte(def+PYR_FRAME_BYTES*g_esi+9);
                        MEM32(frame+36)=src;
                        if (MEM32(frame+24)>=height) break;
                    } while (1);
                }
                table=sprites_word(PC_PYR_DEFINITIONS);
                ++g_esi;
                def=sprites_word(table+g_edi);
                MEM32(frame+16)=g_esi;
                g_eax=sprites_byte(def+2);
            } while (g_esi<g_eax);
            g_ebx=MEM32(frame+20);
            g_ebp=MEM32(frame+40);
        }
        g_edx=MEM32(frame+32)+PYR_LIGHT_BYTES;
        g_edi+=4;
        g_eax=MEM32(frame+44);
        player_flags(FK_DEC,g_eax,1,g_edi<4);
        --g_eax;
        MEM32(frame+32)=g_edx;
        MEM32(frame+44)=g_eax;
    } while (g_eax);
}

void fc_guest_pyrupload(void) {
    uint32_t sp=g_esp,frame=sp-52;
    player_sub(sp,36);
    fc_frame_save(sp-36);
    SPRITES_INVOKE(frame,0x4483de,FC_ENTRY(fc_guest_poolalloc),0x20000,0);
    sprites_store(PYR_PAGE,g_eax);
    player_test(g_eax);
    if (!g_eax) goto failed;
    sprites_store(PYR_PAGE2,g_eax+0x10000);
    g_eax=MEM32(sp+4);
    g_esi=sprites_word(g_eax);
    g_ebx=sprites_word(g_esi+8);
    player_sub(g_ebx,1);
    MEM32(frame+20)=g_ebx;
    if ((int32_t)g_ebx<1) goto failed;
    g_ecx=4*g_ebx;
    sprites_store(PC_PYR_COUNT,g_ebx);
    SPRITES_INVOKE(frame,0x448423,FC_ENTRY(fc_guest_poolalloc),g_ecx,2);
    sprites_store(PC_PYR_DEFINITIONS,g_eax);
    player_test(g_eax);
    if (!g_eax) goto failed;
    pyr_frames(frame);
    g_ecx=(g_ebx<<13)+g_ebx;
    player_shift(g_ecx<<2,(g_ecx>>30)&1);
    g_ecx<<=2;
    SPRITES_INVOKE(frame,0x4484a2,FC_ENTRY(fc_guest_poolalloc),g_ecx,2);
    sprites_store(PYR_PALETTES,g_eax);
    player_test(g_eax);
    if (!g_eax) goto failed;
    pyr_lighting(frame);
    g_edi=sprites_word(PYR_PAGE);
    g_edx=g_ebx*129;
    g_esi+=g_edx*4+16;
    sprites_copy(g_edi,g_esi,0x8000,4);
    g_esi+=0x20000;
    g_edi+=0x20000;
    g_ecx=0;
    g_eax=sprites_word(PYR_DISPLAY);
    player_test(g_eax);
    if ((int32_t)g_eax>0) {
        SPRITES_INVOKE(frame,0x448608,FC_ENTRY(fc_guest_poolalloc),0x40000,0);
        g_ebp=g_eax;
        player_test(g_ebp);
        MEM32(frame+40)=g_ebp;
        if (!g_ebp) goto failed;
        sprites_fill(g_ebp,0,0x10000);
        pyr_rectangles(frame);
        g_ecx=sprites_word(PYR_PAGE);
        SPRITES_INVOKE(frame,0x448795,FC_ENTRY(fc_guest_poolfree),g_ecx);
        g_edx=g_ebp+0x20000;
        sprites_store(PYR_PAGE,g_ebp);
        sprites_store(PYR_PAGE2,g_edx);
        SPRITES_INVOKE(frame,0x4487c9,FC_ENTRY(fc_guest_textureupload),g_ebp,0,256,256,512,16,11,0,0);
        g_eax=sprites_word(PYR_PAGE2);
        SPRITES_INVOKE(frame,0x4487f0,FC_ENTRY(fc_guest_textureupload),g_eax,0,256,256,512,16,12,0,0);
    }
    g_ecx=sprites_word(PC_PYR_DEFINITIONS);
    SPRITES_INVOKE(frame,0x448800,FC_ENTRY(fc_guest_pyrregister),g_ecx,g_ebx);
    player_flags(FK_NARROW(FK_TEST,24),g_eax<<24,g_eax<<24,0);
    if (g_eax&255) goto done;
failed:
    sprites_call(0x44880c,FC_ENTRY(fc_guest_resume_pyrrelease_0),frame-4,0);
done:
    g_edx=MEM32(sp+4);
    SPRITES_INVOKE(frame,0x448816,FC_ENTRY(fc_guest_poolfree),g_edx);
    fc_frame_return(sp-36);
    player_add(sp-36,36);
    g_esp=sp+4;
}

static uint32_t sprite_clock(void) {
    return sprites_word(PC_SPRITE_CLOCK);
}

static uint32_t sprite_next(uint32_t node) {
    return sprites_word(node+PC_SPRITE_NEXT);
}

/* Explicit release always returns the record to the pool. A stale
   membership leaves the cell untouched. The PC uses different call
   sites for a removed head, a failed search and the other cases. */
void fc_guest_spriteunlink(void) {
    uint32_t sp=g_esp;
    uint32_t node=g_edx=MEM32(sp+4);
    int16_t cell=(int16_t)sprites_half(node+PC_SPRITE_CELL);
    g_eax=fc_frame_low16(g_eax,cell);
    fc_frame_test_value16(cell);
    uint32_t site=0x436e15;
    if (cell>=0) {
        uint32_t slot=sprites_word(PC_SPRITE_GRID)+4u*cell;
        FcSpriteCursor link=fc_sprite_find(sprites_word(slot),node,sprite_next);
        if (link.current!=node) {
            g_eax=0;
            g_ecx=link.previous?0:slot;
            player_test(0);
            if (link.previous) site=0x436dfe;
        } else if (link.previous) {
            player_sub(link.current,node);
            g_eax=link.previous;
            g_ecx=sprite_next(node);
            sprites_store(link.previous+PC_SPRITE_NEXT,g_ecx);
        } else {
            player_sub(link.current,node);
            g_ecx=slot;
            g_eax=sprite_next(node);
            sprites_store(slot,g_eax);
            site=0x436ddc;
        }
    }
    MEM32(sp-4)=node;
    g_edx=sprites_word(PC_SPRITE_POOL);
    MEM32(sp-8)=g_edx;
    sprites_call(site,FC_ENTRY(fc_guest_coordbase),sp-12,2);
    g_esp=sp+4;
}

static uint8_t sprite_scan_flags(uint32_t node) {
    uint8_t flags=(uint8_t)sprites_byte(node+PC_SPRITE_FLAGS);
    fc_frame_test8(flags,FC_SPRITE_PROTECTED);
    return flags;
}

/* Collection already holds a member of this cell. After unlinking the
   head, save the new head before returning the record. After unlinking
   an interior record, read its predecessor's live link after the call. */
static void sprite_expire(uint32_t sp) {
    uint32_t node=g_esi,slot=g_ecx+4*g_ebp;
    g_edi=sprites_word(slot);
    player_sub(node,g_edi);
    if (g_edi==node) {
        g_edx=sprite_next(node);
        g_eax=node;
        sprites_store(slot,g_edx);
        g_ecx=sprites_word(PC_SPRITE_GRID);
        g_edx=sprites_word(PC_SPRITE_POOL);
        MEM32(sp-20)=node;
        g_esi=sprites_word(g_ecx+4*g_ebp);
        MEM32(sp-24)=g_edx;
        sprites_call(0x437253,FC_ENTRY(fc_guest_coordbase),sp-28,2);
        g_ecx=sprites_word(PC_SPRITE_GRID);
        return;
    }
    for (;;) {
        g_eax=sprite_next(g_edi);
        player_sub(g_eax,node);
        if (g_eax==node) break;
        g_edi=g_eax;
    }
    g_eax=sprite_next(node);
    MEM32(sp-20)=node;
    sprites_store(g_edi+PC_SPRITE_NEXT,g_eax);
    g_ecx=sprites_word(PC_SPRITE_POOL);
    MEM32(sp-24)=g_ecx;
    sprites_call(0x437281,FC_ENTRY(fc_guest_coordbase),sp-28,2);
    g_ecx=sprites_word(PC_SPRITE_GRID);
    g_esi=sprite_next(g_edi);
}

static void sprite_collect_cell(uint32_t sp) {
    g_esi=sprites_word(g_ecx+4*g_ebp);
    player_test(g_esi);
    while (g_esi) {
        g_eax=sprites_word(g_esi+PC_SPRITE_EXPIRY);
        player_test(g_eax);
        enum FcSpriteVisit step=fc_sprite_visit(g_esi,(int32_t)g_eax,sprite_scan_flags,sprite_clock);
        if (step==FC_SPRITE_STOP_CELL) break;
        if (step==FC_SPRITE_RELEASE) sprite_expire(sp);
        else g_esi=sprite_next(g_esi);
        player_test(g_esi);
    }
}

void fc_guest_spritecollect(void) {
    uint32_t sp=g_esp;
    g_ecx=sprites_word(PC_SPRITE_GRID);
    MEM32(sp-4)=g_ebp;
    player_test(g_ecx);
    if (!g_ecx) goto done;
    g_ebp=sprites_word(PC_SPRITE_ROWS);
    g_ebp*=sprites_word(PC_SPRITE_STRIDE);
    player_flags(FK_DEC,g_ebp,1,0);
    if ((int32_t)--g_ebp<0) goto done;
    MEM32(sp-8)=g_edi;
    MEM32(sp-12)=g_esi;
    MEM32(sp-16)=g_ebx;
    g_ebx=fc_frame_low8(g_ebx,FC_SPRITE_PROTECTED);
    do {
        sprite_collect_cell(sp);
        player_flags(FK_DEC,g_ebp,1,g_flag_cf);
    } while ((int32_t)--g_ebp>=0);
    g_ebx=MEM32(sp-16);
    g_esi=MEM32(sp-12);
    g_edi=MEM32(sp-8);
done:
    g_ebp=MEM32(sp-4);
    g_esp=sp+4;
}

/* Registration reports success. Only direct creators receive a handle. */
void fc_guest_spriteregister(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+8);
    g_ecx=MEM32(sp+4);
    SPRITES_INVOKE(sp,0x4372ba,FC_ENTRY(fc_guest_spritecreate),g_ecx,g_eax);
    g_eax=(g_eax!=0);
    player_sub(0,0u-g_eax);
    g_esp=sp+4;
}

enum { SPRITE_RESOURCE_ID=28, SPRITE_RESOURCE_LENGTH=32, SPRITE_TACT=0x74414354 };

/* The tACT lookup returns a pointer four bytes into the template.
   Register it with a permanent lifetime and release the resource
   regardless of whether a sprite could be created. */
void fc_guest_load_permanent_sprite(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    g_eax=sprites_word(g_esi+SPRITE_RESOURCE_ID);
    g_ecx=sprites_word(g_esi+SPRITE_RESOURCE_LENGTH);
    g_edx=sprites_word(g_esi);
    SPRITES_INVOKE(sp-4,0x4372e5,FC_ENTRY(fc_guest_chunkbody),g_edx,g_ecx,SPRITE_TACT,g_eax);
    player_sub(g_eax,4);
    g_eax-=4;
    SPRITES_INVOKE(sp-4,0x4372f3,FC_ENTRY(fc_guest_spriteregister),g_eax,UINT32_MAX);
    SPRITES_INVOKE(sp-4,0x4372fc,FC_ENTRY(fc_guest_poolfree),g_esi);
    fc_frame_return_esi(sp);
}

/* The continuation receives the frame below the saved registers.
   The two scratch arrays occupy all 88 bytes above those registers. */
enum {
    INSERT_POINTS=16,
    INSERT_BASIS=INSERT_POINTS+FC_SPRITE_POINT_COUNT*PC_SPRITE_POINT_BYTES,
    INSERT_ORIGIN=INSERT_BASIS+36,
    INSERT_FRAME=INSERT_ORIGIN+12, INSERT_LOCALS=INSERT_FRAME-16,
    INSERT_NODE=INSERT_FRAME+4, INSERT_X=INSERT_FRAME+8,
    INSERT_Z=INSERT_FRAME+12, INSERT_Y=INSERT_FRAME+16,
    INSERT_WIDTH=INSERT_FRAME+20, INSERT_HEIGHT=INSERT_FRAME+24,
    INSERT_YAW=INSERT_FRAME+28, INSERT_PITCH=INSERT_FRAME+32, INSERT_ROLL=INSERT_FRAME+36
};
_Static_assert(INSERT_FRAME==104,"sprite insertion resume depth");

static void sprite_relink(uint32_t node,uint32_t cell) {
    int16_t previous=(int16_t)sprites_half(node+PC_SPRITE_CELL);
    enum FcSpriteMove move=fc_sprite_move(previous,cell);
    if (move==FC_SPRITE_STAY) return;
    if (move==FC_SPRITE_RELINK) {
        uint32_t slot=sprites_word(PC_SPRITE_GRID)+4u*previous;
        FcSpriteCursor old=fc_sprite_find(sprites_word(slot),node,sprite_next);
        if (old.current==node) {
            uint32_t link=old.previous?old.previous+PC_SPRITE_NEXT:slot;
            sprites_store(link,sprite_next(node));
        }
    }

    /* Only a negative deadline requests the tail. Protected temporary
       sprites still prepend. The empty permanent case reads the head
       again and takes the ordinary prepend path. */
    int32_t expiry=(int32_t)sprites_word(node+PC_SPRITE_EXPIRY);
    sprites_store16(node+PC_SPRITE_CELL,cell);
    uint32_t slot=sprites_word(PC_SPRITE_GRID)+4*cell;
    if (fc_sprite_permanent(expiry)) {
        uint32_t tail=fc_sprite_find(sprites_word(slot),0,sprite_next).previous;
        if (tail) {
            sprites_store(tail+PC_SPRITE_NEXT,node);
            sprites_store(node+PC_SPRITE_NEXT,0);
            return;
        }
    }
    sprites_store(node+PC_SPRITE_NEXT,sprites_word(slot));
    sprites_store(sprites_word(PC_SPRITE_GRID)+4*cell,node);
}

static void sprite_oriented(uint32_t frame) {
    uint32_t x=MEM32(frame+INSERT_X),z=MEM32(frame+INSERT_Z);
    uint32_t origin=frame+INSERT_ORIGIN;
    MEM32(origin+4)=MEM32(frame+INSERT_Y);
    MEM32(origin)=x&FC_SPRITE_CELL_MASK;
    MEM32(origin+8)=z&FC_SPRITE_CELL_MASK;
    fc_frame_test32(z,FC_SPRITE_CELL_MASK);
    g_eax=MEM32(frame+INSERT_ROLL);
    g_ecx=MEM32(frame+INSERT_PITCH);
    g_edx=MEM32(frame+INSERT_YAW);
    SPRITES_INVOKE(frame,0x436f8c,FC_ENTRY(fc_guest_worldbasis),g_edx,g_ecx,g_eax,frame+INSERT_BASIS);

    /* Each eight-byte point has a padding halfword that stays intact. */
    FcSpriteXZ points[FC_SPRITE_POINT_COUNT];
    fc_sprite_quad(g_ebx,g_edi,points);
    for (unsigned i=0;i<FC_SPRITE_POINT_COUNT;++i) {
        uint32_t p=frame+INSERT_POINTS+PC_SPRITE_POINT_BYTES*i;
        MEM16(p)=(uint16_t)points[i].x;
        MEM16(p+2)=0;
        MEM16(p+4)=(uint16_t)points[i].z;
    }
    g_eax=g_esi+PC_SPRITE_POINTS;
    g_ecx=frame+INSERT_POINTS;
    g_edx=frame+INSERT_BASIS;
    player_sub(0,points[2].x); /* Final negation uses the full half extent. */
    SPRITES_INVOKE(frame,0x437007,FC_ENTRY(fc_guest_model_local),g_edx,g_ecx,g_eax,FC_SPRITE_POINT_COUNT);
}

static void sprite_write_billboard(uint32_t frame,FcSpriteBillboard box,uint8_t flags,uint32_t delta) {
    sprites_store16(g_esi+PC_SPRITE_X,box.x);
    /* Read Y after storing X. The stack argument can alias the record. */
    sprites_store16(g_esi+PC_SPRITE_Y,MEM32(frame+INSERT_Y)>>4);
    sprites_store16(g_esi+PC_SPRITE_Z,box.z);
    sprites_store16(g_esi+PC_SPRITE_HEIGHT,box.height);
    sprites_store16(g_esi+PC_SPRITE_WIDTH,box.width);
    g_ecx=MEM32(frame+INSERT_YAW);
    g_edx=box.width;
    /* Test the entire angle before narrowing. Zero clears the bit and
       leaves the previous angle in the record. */
    if (g_ecx) {
        flags|=FC_SPRITE_ROTATED;
        sprites_store16(g_esi+PC_SPRITE_ANGLE,g_ecx);
        fc_frame_test_value8(flags);
    } else {
        fc_frame_test8(flags,(uint8_t)~FC_SPRITE_ROTATED);
        flags&=(uint8_t)~FC_SPRITE_ROTATED;
    }
    g_eax=fc_frame_low8(delta,flags);
    sprites_store8(g_esi+PC_SPRITE_FLAGS,flags);
}

/* Both placement paths and the separate resume use the live width and
   height registers. The mask query takes Z first, then X. */
static void sprite_bounds(uint32_t frame) {
    FcSpriteXZ half=fc_sprite_halves(g_ebx,g_edi);
    uint32_t x=MEM32(frame+INSERT_X),z=MEM32(frame+INSERT_Z);
    g_eax=half.z;
    g_edx=x;
    g_ecx=z;
    g_edi=z-half.z;
    player_sub(z,half.z);
    SPRITES_INVOKE(frame,0x43703b,FC_ENTRY(fc_guest_proplinks),z,x,z-half.z,z+half.z,x-half.x,x+half.x);
    sprites_store16(g_esi+PC_SPRITE_MASK,g_eax);
    fc_frame_return(frame+16);
    player_add(frame+16,INSERT_LOCALS);
    g_esp=frame+INSERT_FRAME+4;
}

void fc_guest_spriteinsert(void) {
    uint32_t frame=g_esp-INSERT_FRAME;
    uint32_t x=MEM32(frame+INSERT_X),z=MEM32(frame+INSERT_Z);
    uint32_t cell=fc_sprite_cell(x,z,sprites_word(PC_SPRITE_STRIDE));
    fc_frame_save(frame+16);
    g_esi=MEM32(frame+INSERT_NODE);
    g_ebp=0;
    sprite_relink(g_esi,cell);
    g_edi=MEM32(frame+INSERT_HEIGHT);
    g_ebx=MEM32(frame+INSERT_WIDTH);
    FcSpriteBound size=fc_sprite_bound(g_ebx,g_edi);
    uint8_t flags=(uint8_t)sprites_byte(g_esi+PC_SPRITE_FLAGS);
    sprites_store(g_esi+PC_SPRITE_BOUND,size.bound);
    if (flags&FC_SPRITE_BILLBOARD) {
        FcSpriteBillboard box=fc_sprite_billboard(x,z,g_ebx,g_edi);
        sprite_write_billboard(frame,box,flags,size.delta);
    } else sprite_oriented(frame);
    sprite_bounds(frame);
}

void fc_guest_resume_spriteinsert_0(void) { sprite_bounds(g_esp); }

enum {
    /* The resolved floor replaces the caller's template argument. */
    SPRITE_FLOOR_SLOT=16+4
};

/* A negative template byte is already the animation key. Otherwise
   resolve the first matching bitmap ID to its row index. Keep this key
   in EBX across the allocation and any collection pass. */
static int sprite_resolve_key(uint32_t source) {
    int8_t type=(int8_t)sprites_byte(source+PC_SPRITE_TEMPLATE_TYPE);
    g_edx=fc_frame_low8(g_edx,type);
    fc_frame_test_value8(g_edx);
    if (fc_sprite_animated(type)) {
        g_ebx=(uint32_t)type;
        return 1;
    }
    g_ecx=sprites_word(PC_SPRITE_BITMAPS);
    g_eax=0;
    g_edi=sprites_word(g_ecx);
    int32_t count=(int32_t)g_edi;
    if (count>0) {
        g_ebp=(uint32_t)type;
        g_ecx+=PC_SPRITE_BITMAP_HEADER+PC_SPRITE_BITMAP_ID;
        for (;(int32_t)g_eax<count;++g_eax,g_ecx+=PC_SPRITE_BITMAP_BYTES) {
            g_edx=sprites_byte(g_ecx);
            if (g_edx==(uint32_t)type) break;
        }
    }
    player_sub(g_eax,g_edi);
    if ((int32_t)g_eax>=count) return 0;
    g_ebx=g_eax;
    return 1;
}

/* EDI holds the allocated record. On failure collect once, read the
   current pool again, and make exactly one more attempt. */
static int sprite_allocate(uint32_t frame) {
    g_eax=sprites_word(PC_SPRITE_POOL);
    SPRITES_INVOKE(frame,0x4370c3,FC_ENTRY(fc_guest_pooltake),g_eax);
    g_edi=g_eax;
    player_test(g_edi);
    if (g_edi) return 1;
    sprites_call(0x4370d1,FC_ENTRY(fc_guest_spritecollect),frame-4,0);
    g_ecx=sprites_word(PC_SPRITE_POOL);
    SPRITES_INVOKE(frame,0x4370dd,FC_ENTRY(fc_guest_pooltake),g_ecx);
    g_edi=g_eax;
    player_test(g_edi);
    return g_edi!=0;
}

static void sprite_initialize(uint32_t sp) {
    uint32_t node=g_edi,source=g_esi;
    sprites_store16(node+PC_SPRITE_KEY,g_ebx);
    if (fc_sprite_animated((int32_t)g_ebx)) {
        g_edx=sprite_clock();
        sprites_store(node+PC_SPRITE_STARTED,g_edx);
        sprites_store16(node+PC_SPRITE_INTERVAL,sprites_i16(source+PC_SPRITE_TEMPLATE_INTERVAL));
    }
    g_ecx=fc_frame_low8(g_ecx,sprites_byte(source+PC_SPRITE_TEMPLATE_RED));
    sprites_store8(node+PC_SPRITE_RED,g_ecx);
    g_edx=fc_frame_low8(g_edx,sprites_byte(source+PC_SPRITE_TEMPLATE_GREEN));
    sprites_store8(node+PC_SPRITE_GREEN,g_edx);
    sprites_store8(node+PC_SPRITE_BLUE,sprites_byte(source+PC_SPRITE_TEMPLATE_BLUE));
    int32_t lifetime=(int32_t)MEM32(sp+8);
    g_ecx=fc_frame_low8(g_ecx,sprites_byte(source+PC_SPRITE_TEMPLATE_FLAGS));
    sprites_store8(node+PC_SPRITE_FLAGS,g_ecx);
    g_eax=fc_sprite_deadline(lifetime,sprite_clock);
    sprites_store(node+PC_SPRITE_EXPIRY,g_eax);
}

static void sprite_floor(uint32_t frame) {
    g_eax=sprites_i8(g_esi+PC_SPRITE_TEMPLATE_FLOOR);
    FcSpriteFloor floor=fc_sprite_floor((int8_t)g_eax);
    if (!floor.query) {
        MEM32(frame+SPRITE_FLOOR_SLOT)=0;
        return;
    }
    if (!g_eax) player_test((uint32_t)floor.layer);
    else player_sub(g_eax,g_eax==1?1:2);
    g_eax=(uint32_t)floor.layer;
    g_edx=g_esi+PC_SPRITE_TEMPLATE_X;
    SPRITES_INVOKE(frame,0x437161,FC_ENTRY(fc_guest_floorshift),g_edx,g_eax);
    MEM32(frame+SPRITE_FLOOR_SLOT)=g_eax;
}

/* Read each signed axis only after the previous draw. The random call
   sees the unresolved angle in its own register. Even a billboard
   consumes draws for negative pitch and roll. */
static void sprite_angle(uint32_t frame,uint32_t offset,uint32_t site,uint32_t *axis) {
    *axis=sprites_i16(g_esi+offset);
    player_test(*axis);
    if ((int32_t)*axis<0) {
        sprites_call(site,FC_ENTRY(fc_guest_rng_draw_primary),frame-4,0);
        *axis=g_eax&FC_SPRITE_ANGLE_MASK;
    }
}

static void sprite_place(uint32_t frame) {
    sprites_store16(g_edi+PC_SPRITE_CELL,UINT16_MAX);
    sprite_angle(frame,PC_SPRITE_TEMPLATE_YAW,0x43717b,&g_ebx);
    sprite_angle(frame,PC_SPRITE_TEMPLATE_PITCH,0x437190,&g_ebp);
    sprite_angle(frame,PC_SPRITE_TEMPLATE_ROLL,0x4371a5,&g_eax);

    /* Scale template sizes and elevation by 16 for insertion. The
       nine pushes interleave with template reads. */
    uint32_t elevation=sprites_i16(g_esi+PC_SPRITE_TEMPLATE_ELEVATION)<<4;
    uint32_t width=sprites_i16(g_esi+PC_SPRITE_TEMPLATE_WIDTH)<<4;
    MEM32(frame-4)=g_eax;
    MEM32(frame-8)=g_ebp;
    MEM32(frame-12)=g_ebx;
    MEM32(frame-16)=sprites_i16(g_esi+PC_SPRITE_TEMPLATE_HEIGHT)<<4;
    uint32_t floor=MEM32(frame+SPRITE_FLOOR_SLOT);
    player_add(elevation,floor);
    g_edx=elevation+floor;
    g_eax=sprites_word(g_esi+PC_SPRITE_TEMPLATE_Z);
    MEM32(frame-20)=width;
    g_ecx=sprites_word(g_esi+PC_SPRITE_TEMPLATE_X);
    MEM32(frame-24)=g_edx;
    MEM32(frame-28)=g_eax;
    MEM32(frame-32)=g_ecx;
    MEM32(frame-36)=g_edi;
    sprites_call(0x4371d9,FC_ENTRY(fc_guest_spriteinsert),frame-40,9);
}

void fc_guest_spritecreate(void) {
    uint32_t sp=g_esp,frame=sp-16;
    fc_frame_save(sp);
    g_esi=MEM32(sp+4);
    /* Either signed dimension can qualify. A qualifying width skips
       the height read until after placement has resolved the angles. */
    int large=(int16_t)sprites_half(g_esi+PC_SPRITE_TEMPLATE_WIDTH)>=FC_SPRITE_MIN_SIZE ||
              (int16_t)sprites_half(g_esi+PC_SPRITE_TEMPLATE_HEIGHT)>=FC_SPRITE_MIN_SIZE;
    if (!large || !sprites_word(PC_SPRITE_GRID) || !sprite_resolve_key(g_esi)) {
        g_eax=0;
        player_test(0);
    } else if (sprite_allocate(frame)) {
        sprite_initialize(sp);
        sprite_floor(frame);
        sprite_place(frame);
        g_eax=g_edi;
    }
    fc_frame_return(sp);
}
