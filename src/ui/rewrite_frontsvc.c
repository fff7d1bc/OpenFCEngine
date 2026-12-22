/* PC menu record adapters. Keep stack slots, observable field order
   and direct drawing callbacks outside the menu state rules. */
#include "gameplay/rewrite_session_layout.h"
#include "rewrite_menu_layout.h"
#include "native_frontsvc.h"
#include "rewrite_frontsvc_frame.h"
#include "rewrite_front_wait.h"

static inline void menu_save_pair(uint32_t sp) {
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
}

static inline void menu_end_pair(uint32_t sp) {
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

static inline void menu_dirty(uint32_t addr) {
    uint32_t value=frontsvc_word(addr)|FC_ROW_DIRTY;
    frontsvc_store(addr,value);
    player_test(value);
}

/* The selector and draw resolver consult the same signed row limit.
   The selector requests a repaint even if a valid slot has no graphic. */
static void menu_choice(uint32_t sp,int select) {
    menu_save_pair(sp);
    uint32_t index=MEM16(sp+12);
    if (select) g_edi=fc_frame_low16(g_edi,index);
    else g_esi=fc_frame_low16(g_esi,index);
    fc_frame_test_value16(index);
    if ((int16_t)index>=0) {
        uint32_t row=MEM32(sp+8);
        if (select) g_esi=row;
        else g_edi=row;
        uint32_t count=frontsvc_half(row+PC_MENU_CHOICE_COUNT);
        fc_frame_cmp16(index,count);
        if ((int16_t)index<(int16_t)count) {
            g_ecx=frontsvc_word(row+8);
            g_edx=frontsvc_word(g_ecx+4*index);
            g_eax=frontsvc_word(0x499aa4);
            FRONTSVC_INVOKE(sp-8,select?0x40a9d6:0x40aa66,FC_ENTRY(fc_guest_imageat),g_eax,g_edx);
            player_test(g_eax);
            if (g_eax) frontsvc_store16(row+PC_MENU_ROW_CHOICE,index);
            if (select) {
                g_eax=frontsvc_word(row+16);
                fc_frame_test8(g_eax,FC_ROW_HIDDEN);
                if (fc_row_visible(g_eax)) {
                    frontsvc_store(row+16,g_eax|FC_ROW_DIRTY);
                    g_eax=MEM32(sp+4);
                    menu_dirty(g_eax+16);
                }
            }
            menu_end_pair(sp);
            return;
        }
    }
    if (!select) menu_zero();
    menu_end_pair(sp);
}
void fc_guest_rowselect(void) { menu_choice(g_esp,1); }
void fc_guest_rowresolve(void) { menu_choice(g_esp,0); }

/* Each state has three graphic IDs. The lookup can change the record,
   so reread the index and table on fallback. */
static void menu_face_lookup(uint32_t sp,unsigned column,uint32_t site,unsigned lane) {
    uint32_t offset=frontsvc_i16(g_esi+22)*3;
    uint32_t table=frontsvc_word(g_esi+16);
    uint32_t graphic=frontsvc_word(table+offset*4+4*column);
    uint32_t archive=frontsvc_word(0x499aa4);
    switch (lane) {
    case 0:g_ecx=table; g_edx=graphic; g_eax=archive; break;
    case 1:g_edx=table; g_eax=graphic; g_ecx=archive; break;
    default:g_eax=table; g_ecx=graphic; g_edx=archive; break;
    }
    FRONTSVC_INVOKE(sp-4,site,FC_ENTRY(fc_guest_imageat),archive,graphic);
}

void fc_guest_buttonface(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+8);
    g_eax=frontsvc_word(g_esi+24);
    enum FcButtonFace face=fc_button_face(g_eax);
    fc_frame_test8(g_eax,face==FC_FACE_HELD?1:2);
    if (face!=FC_FACE_NORMAL) {
        int held=face==FC_FACE_HELD;
        menu_face_lookup(sp,face,held?0x40ab31:0x40ab76,held?0:2);
        player_test(g_eax);
        if (g_eax) { fc_frame_return_esi(sp); return; }
    }
    int hover=face==FC_FACE_HOVER;
    menu_face_lookup(sp,FC_FACE_NORMAL,hover?0x40ab96:0x40ab52,hover?0:1);
    fc_frame_return_esi(sp);
}

void fc_guest_buttonsize(void) {
    static const uint32_t sites[]={0x40b9a9,0x40b9cb,0x40b9ed};
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    for (unsigned face=0;face<3;face++) {
        menu_face_lookup(sp,face,sites[face],face);
        player_test(g_eax);
        if (g_eax) {
            g_edx=MEM32(sp+8);
            g_ecx=frontsvc_word(g_eax+24);
            frontsvc_store(g_edx,g_ecx);
            g_ecx=MEM32(sp+12);
            g_eax=frontsvc_word(g_eax+28);
            frontsvc_store(g_ecx,g_eax);
            g_eax=fc_frame_low8(g_eax,1);
            fc_frame_return_esi(sp);
            return;
        }
    }
    fc_frame_test8(0,0);
    fc_frame_return_esi(sp);
}

static void menu_state_bit(unsigned offset,unsigned mask,int set) {
    g_eax=MEM32(g_esp+4);
    uint32_t addr=g_eax+offset;
    uint32_t state=frontsvc_word(addr);
    uint32_t result=set?(state|mask):(state&~mask);
    frontsvc_store(addr,result);
    if (set) player_test(result);
    else fc_frame_test32(state,~mask);
    g_esp+=4;
}
void fc_guest_rowreveal(void) { menu_state_bit(16,FC_ROW_HIDDEN,0); }
void fc_guest_rowconceal(void) { menu_state_bit(16,FC_ROW_HIDDEN,1); }
void fc_guest_buttonenable(void) { menu_state_bit(24,4,0); }
void fc_guest_buttondisable(void) { menu_state_bit(24,4,1); }
void fc_guest_buttonhide(void) { menu_state_bit(24,8,1); }
void fc_guest_buttonrestore(void) {
    g_eax=MEM32(g_esp+4);
    g_ecx=frontsvc_word(g_eax+24);
    g_edx=frontsvc_word(g_eax+40);
    frontsvc_store(g_eax+24,g_ecx&~8u);
    g_ecx=1;
    g_edx|=1;
    frontsvc_store(g_eax+40,g_edx);
    g_eax=frontsvc_word(PC_PAGE_LAYOUT);
    menu_dirty(g_eax+16);
    g_esp+=4;
}

static int menu_unlock(int campaign,int row) {
    uint32_t progress,limit;
    if (campaign) {
        progress=frontsvc_byte(PC_SAVE_CW);
        limit=frontsvc_byte(PC_SAVE_UNLOCKED);
        if (row) {
            g_eax=fc_frame_low8(g_eax,progress);
            g_ecx=fc_frame_low8(g_ecx,limit);
        } else {
            g_ecx=fc_frame_low8(g_ecx,progress);
            g_eax=fc_frame_low8(g_eax,limit);
        }
    } else {
        uint32_t map=frontsvc_i8(PC_SAVE_PA);
        if (row) g_edx=map;
        else g_eax=map;
        progress=frontsvc_byte(PC_SAVE_RANK+map);
        limit=9;
    }
    player_flags(FK_NARROW(FK_CMP,24),progress<<24,limit<<24,progress<limit);
    return fc_menu_unlocked(campaign,(int8_t)progress,(int8_t)limit);
}

/* Also entered just after a previous button call with its argument
   still on the stack. The button callback may have changed the mode. */
void fc_guest_resume_menuvisibility_0(void) {
    uint32_t sp=g_esp+4;
    unsigned campaign=frontsvc_byte(PC_SAVE_MODE);
    g_eax=fc_frame_low8(g_eax,campaign);
    if (menu_unlock(campaign,1)) {
        FRONTSVC_INVOKE(sp,campaign?0x40b1b3:0x40b196,FC_ENTRY(fc_guest_rowreveal),pc_menu_sidebar(campaign));
    } else {
        FRONTSVC_INVOKE(sp,0x40b1bc,FC_ENTRY(fc_guest_rowconceal),pc_menu_sidebar(campaign));
    }
    g_esp=sp+4;
}

void fc_guest_menuvisibility(void) {
    uint32_t sp=g_esp;
    frontsvc_call(0x40b0c0,FC_ENTRY(fc_guest_sessionready),sp-4,0);
    fc_frame_test8(g_eax,g_eax);
    if ((uint8_t)g_eax) {
        FRONTSVC_INVOKE(sp,0x40b0ce,FC_ENTRY(fc_guest_buttonhide),PC_MENU_PA_MOVIE);
        FRONTSVC_INVOKE(sp,0x40b0db,FC_ENTRY(fc_guest_buttonhide),PC_MENU_CW_MOVIE);
    } else if (frontsvc_byte(PC_SAVE_MODE)) {
        if (menu_unlock(1,0)) {
            FRONTSVC_INVOKE(sp,0x40b15c,FC_ENTRY(fc_guest_buttonrestore),PC_MENU_CW_MOVIE);
        } else {
            FRONTSVC_INVOKE(sp,0x40b163,FC_ENTRY(fc_guest_buttonhide),PC_MENU_CW_MOVIE);
        }
        FRONTSVC_INVOKE(sp,0x40b170,FC_ENTRY(fc_guest_buttonrestore),0x487960);
    } else {
        if (menu_unlock(0,0)) {
            FRONTSVC_INVOKE(sp,0x40b103,FC_ENTRY(fc_guest_buttonrestore),PC_MENU_PA_MOVIE);
        } else {
            FRONTSVC_INVOKE(sp,0x40b10a,FC_ENTRY(fc_guest_buttonhide),PC_MENU_PA_MOVIE);
        }
        g_eax=fc_frame_low8(g_eax,frontsvc_byte(PC_SAVE_COMPLETE));
        fc_frame_test8(g_eax,g_eax);
        int enable=(uint8_t)g_eax!=0;
        if (enable) { FRONTSVC_INVOKE(sp,0x40b120,FC_ENTRY(fc_guest_buttonenable),PC_MENU_PA_LAST_MAP); }
        else { FRONTSVC_INVOKE(sp,0x40b134,FC_ENTRY(fc_guest_buttondisable),PC_MENU_PA_LAST_MAP); }
        FRONTSVC_INVOKE(sp,enable?0x40b12d:0x40b141,FC_ENTRY(fc_guest_buttonhide),0x487960);
    }
    g_esp=sp-4;
    fc_guest_resume_menuvisibility_0();
}

void fc_guest_menusides(void) {
    uint32_t sp=g_esp,f=sp-28;
    MEM32(f+8)=g_ebx;
    MEM32(f+4)=g_esi;
    MEM32(f)=g_edi;
    for (unsigned i=0;i<6;i++) {
        MEM8(f+12+i)=i;
        MEM8(f+20+i)=i;
    }
    unsigned second=MEM8(sp+4);
    int enable=MEM8(sp+8)!=0;
    g_edi=f+(second?20:12);
    g_ebx=second?PC_MENU_GEAR_P2:PC_MENU_GEAR_P1;
    g_esi=0;
    player_test(0);
    do {
        uint32_t index=frontsvc_i8(g_edi+g_esi);
        g_ecx=5*index;
        g_edx=11*index;
        g_eax=g_ebx+4*g_edx;
        if (enable) { FRONTSVC_INVOKE(f,0x40b756,FC_ENTRY(fc_guest_buttonenable),g_eax); }
        else { FRONTSVC_INVOKE(f,0x40b77b,FC_ENTRY(fc_guest_buttondisable),g_eax); }
        player_sub(++g_esi,6);
    } while ((int32_t)g_esi<6);
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_ebx=MEM32(f+8);
    player_add(sp-16,16);
    g_esp=sp+4;
}

void fc_guest_menuaux(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebx;
    g_ebx=fc_frame_low8(g_ebx,MEM8(sp+4));
    fc_frame_test8(g_ebx,g_ebx);
    if ((uint8_t)g_ebx) { FRONTSVC_INVOKE(sp-4,0x40b79e,FC_ENTRY(fc_guest_buttonenable),0x487934); }
    else { FRONTSVC_INVOKE(sp-4,0x40b7ae,FC_ENTRY(fc_guest_buttondisable),0x487934); }
    frontsvc_store8(0x4875e4,g_ebx);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_rowmask(void) {
    uint32_t sp=g_esp;
    unsigned mask=MEM8(sp+4);
    MEM32(sp-4)=g_esi;
    g_esi=frontsvc_word(0x487d20);
    g_ecx=FC_ROW_HIDDEN;
    g_edx=~g_ecx;
    g_esi=mask&1?(g_esi&g_edx):(g_esi|g_ecx);
    g_eax=frontsvc_word(0x487e00);
    frontsvc_store(0x487d20,g_esi);
    g_eax=mask&2?(g_eax&g_edx):(g_eax|g_ecx);
    frontsvc_store(0x487e00,g_eax);
    g_eax=fc_frame_low8(g_eax,MEM8(sp+8));
    fc_frame_test8(g_eax,g_eax);
    if ((uint8_t)g_eax) frontsvc_call(0x40c9b1,FC_ENTRY(fc_guest_redrawmenu),sp-8,0);
    fc_frame_return_esi(sp);
}

void fc_guest_panelfill(void) {
    uint32_t sp=g_esp;
    g_edx=MEM32(sp+4);
    g_eax=0;
    g_ecx=frontsvc_word(g_edx+16);
    player_test(g_ecx);
    if ((int32_t)g_ecx>0) {
        MEM32(sp-4)=g_edi;
        MEM32(sp-8)=g_esi;
        g_esi=MEM32(sp+8);
        g_ecx=0;
        do {
            g_edi=frontsvc_word(g_edx+12);
            ++g_eax;
            frontsvc_store(g_edi+g_ecx+PC_MENU_BUTTON_FLAGS,g_esi);
            g_edi=frontsvc_word(g_edx+16);
            g_ecx+=PC_MENU_BUTTON_BYTES;
            player_sub(g_eax,g_edi);
        } while ((int32_t)g_eax<(int32_t)g_edi);
        g_esi=MEM32(sp-8);
        g_edi=MEM32(sp-4);
    }
    g_esp=sp+4;
}

/* These four branch targets can be entered directly. A type-zero
   button reports success on release. Types one and four report it
   immediately. The selector advances only on a fresh press. */
void fc_guest_resume_buttonpress_0(void) {
    g_edx=frontsvc_word(g_ecx+24)|1;
    player_test(g_edx);
    frontsvc_store(g_ecx+24,g_edx);
    g_esp+=4;
}
void fc_guest_resume_buttonpress_1(void) {
    g_eax=frontsvc_word(g_ecx+24)|1;
    fc_frame_test8(g_eax,g_eax);
    frontsvc_store(g_ecx+24,g_eax);
    g_eax=fc_frame_low8(g_eax,1);
    g_esp+=4;
}
void fc_guest_resume_buttonpress_2(void) {
    g_edx=frontsvc_word(g_ecx+24);
    fc_frame_test8(g_edx,1);
    if (!(g_edx&1)) {
        uint32_t index=g_ecx+22;
        frontsvc_store16(index,frontsvc_half(index)+1);
        int16_t next=(int16_t)frontsvc_half(index);
        int16_t count=(int16_t)frontsvc_half(g_ecx+20);
        uint16_t resolved=fc_menu_cycle(next,count);
        if (next<0 || next>=count) frontsvc_store16(index,resolved);
        g_eax=fc_frame_low16(g_eax,next<0?resolved:(uint16_t)next);
        g_edx|=1;
        player_test(g_edx);
        g_eax=fc_frame_low8(g_eax,1);
        frontsvc_store(g_ecx+24,g_edx);
    }
    g_esp+=4;
}
void fc_guest_resume_buttonpress_3(void) { g_esp+=4; }

void fc_guest_buttonpress(void) {
    g_ecx=MEM32(g_esp+8);
    g_eax=fc_frame_low8(g_eax,0);
    g_edx=frontsvc_word(g_ecx+4);
    player_sub(g_edx,4);
    if (g_edx<=4) FC_SWITCH(0x40bab8+4*g_edx);
    switch (g_edx) {
    case 0:fc_guest_resume_buttonpress_0(); break;
    case 1:case 4:fc_guest_resume_buttonpress_1(); break;
    case 3:fc_guest_resume_buttonpress_2(); break;
    default:fc_guest_resume_buttonpress_3(); break;
    }
}

void fc_guest_buttonrelease(void) {
    g_edx=MEM32(g_esp+8);
    g_eax=fc_frame_low8(g_eax,0);
    g_ecx=frontsvc_word(g_edx+4);
    if (g_ecx==0 || g_ecx==3) {
        int report=g_ecx==0;
        g_ecx=frontsvc_word(g_edx+24);
        if (report && (g_ecx&1)) g_eax|=1;
        fc_frame_test32(g_ecx,~1u);
        frontsvc_store(g_edx+24,g_ecx&=~1u);
    } else player_sub(g_ecx,3);
    g_esp+=4;
}

static void menu_hover(int entered) {
    g_ecx=MEM32(g_esp+8);
    g_eax=frontsvc_word(g_ecx+4);
    if (fc_button_tracks_hover(g_eax)) {
        g_eax=frontsvc_word(g_ecx+24);
        g_eax=entered?(g_eax|2):(g_eax&~3u);
        frontsvc_store(g_ecx+24,g_eax);
    }
    g_eax=fc_frame_low8(g_eax,0);
    fc_frame_test8(0,0);
    g_esp+=4;
}
void fc_guest_buttonenter(void) { menu_hover(1); }
void fc_guest_buttonleave(void) { menu_hover(0); }

void fc_guest_rowdraw(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+8);
    unsigned state=frontsvc_byte(g_esi+16);
    fc_frame_test8(state,4);
    if (fc_row_visible(state)) {
        g_eax=fc_frame_low16(g_eax,frontsvc_half(g_esi+PC_MENU_ROW_CHOICE));
        g_ecx=MEM32(sp+4);
        FRONTSVC_INVOKE(sp-4,0x40aa16,FC_ENTRY(fc_guest_rowresolve),g_ecx,g_esi,g_eax);
        player_test(g_eax);
        if (g_eax) {
            g_edx=frontsvc_word(g_esi+4);
            g_ecx=frontsvc_word(g_esi);
            FRONTSVC_INVOKE(sp-4,0x40aa30,FC_ENTRY(fc_guest_blitimage),g_eax,0,g_ecx,g_edx,0,0);
        }
    }
    fc_frame_return_esi(sp);
}

static inline void menu_save_three(uint32_t f) {
    MEM32(f+8)=g_ebx;
    MEM32(f+4)=g_esi;
    MEM32(f)=g_edi;
}
static inline void menu_end_three(uint32_t f) {
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_ebx=MEM32(f+8);
    g_esp=f+16;
}

/* Draw an optional backing graphic before the button face. The backing
   index is one-based, with zero meaning no backing. */
static void menu_backing(uint32_t f) {
    g_ecx=fc_frame_low8(g_ecx,frontsvc_byte(g_edi+28));
    if (!(uint8_t)g_ecx) return;
    g_esi=MEM32(f+20);
    g_eax=frontsvc_word(g_esi+28);
    player_test(g_eax);
    if (!g_eax) return;
    g_ecx=(uint32_t)(int8_t)g_ecx;
    g_edx=frontsvc_word(g_eax+4*g_ecx-4);
    g_eax=frontsvc_word(0x499aa4);
    FRONTSVC_INVOKE(f,0x40aac1,FC_ENTRY(fc_guest_imageat),g_eax,g_edx);
    player_test(g_eax);
    if (g_eax) {
        g_ecx=frontsvc_word(g_esi+4);
        g_edx=frontsvc_word(g_esi);
        FRONTSVC_INVOKE(f,0x40aadb,FC_ENTRY(fc_guest_blitimage),g_eax,0,g_edx,g_ecx,0,0);
    }
}

void fc_guest_buttondraw(void) {
    uint32_t f=g_esp-12;
    menu_save_three(f);
    g_edi=MEM32(f+24);
    unsigned state=frontsvc_byte(g_edi+24);
    fc_frame_test8(state,8);
    if (!(state&8)) {
        g_eax=MEM32(f+16);
        FRONTSVC_INVOKE(f,0x40aa93,FC_ENTRY(fc_guest_buttonface),g_eax,g_edi);
        g_ebx=g_eax;
        player_test(g_ebx);
        if (g_ebx) {
            menu_backing(f);
            player_test(g_ebx);
            g_eax=frontsvc_word(g_edi+12);
            g_ecx=frontsvc_word(g_edi+8);
            FRONTSVC_INVOKE(f,0x40aaf6,FC_ENTRY(fc_guest_blitimage),g_ebx,0,g_ecx,g_eax,0,0);
        }
    }
    menu_end_three(f);
}

static void menu_next_row(void) {
    uint32_t carry=(g_esi+20)<g_esi;
    g_esi+=20;
    player_flags(FK_DEC,g_edi,1,carry);
    --g_edi;
}

void fc_guest_drawrows(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_edi;
    g_edi=MEM32(sp+12);
    player_test(g_edi);
    if ((int32_t)g_edi>0) {
        MEM32(sp-8)=g_esi;
        MEM32(sp-12)=g_ebx;
        g_esi=MEM32(sp+8);
        g_ebx=MEM32(sp+4);
        do {
            FRONTSVC_INVOKE(sp-12,0x40b375,FC_ENTRY(fc_guest_rowdraw),g_ebx,g_esi);
            menu_next_row();
        } while (g_edi);
        g_ebx=MEM32(sp-12);
        g_esi=MEM32(sp-8);
    }
    g_edi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_paneltick(void) {
    uint32_t f=g_esp-12;
    menu_save_three(f);
    g_esi=MEM32(f+24);
    g_edi=0;
    g_eax=frontsvc_word(g_esi+16);
    if ((int32_t)g_eax>0) {
        g_ebx=0;
        do {
            g_eax=frontsvc_word(g_esi+12);
            player_add(g_eax,g_ebx);
            g_eax+=g_ebx;
            FRONTSVC_INVOKE(f,0x40b499,FC_ENTRY(fc_guest_buttontick),g_esi,g_eax);
            g_eax=frontsvc_word(g_esi+16);
            ++g_edi;
            g_ebx+=PC_MENU_BUTTON_BYTES;
        } while ((int32_t)g_edi<(int32_t)g_eax);
    }
    g_eax=frontsvc_word(g_esi+20);
    player_test(g_eax);
    if (g_eax) {
        g_ecx=frontsvc_word(g_esi+24);
        g_edx=frontsvc_word(PC_PAGE_LAYOUT);
        uint32_t rows=g_eax;
        g_eax=MEM32(f+16);
        FRONTSVC_INVOKE(f,0x40b4c4,FC_ENTRY(fc_guest_rowtick),g_eax,g_edx,rows,g_ecx);
    }
    menu_end_three(f);
}

void fc_guest_rowtick(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_edi;
    g_edi=MEM32(sp+16);
    player_test(g_edi);
    if ((int32_t)g_edi>0) {
        MEM32(sp-8)=g_esi;
        MEM32(sp-12)=g_ebp;
        MEM32(sp-16)=g_ebx;
        g_esi=MEM32(sp+12);
        g_ebp=MEM32(sp+4);
        g_ebx=MEM32(sp+8);
        do {
            FRONTSVC_INVOKE(sp-16,0x40b4eb,FC_ENTRY(fc_guest_rowrefresh),g_ebp,g_ebx,g_esi);
            menu_next_row();
        } while (g_edi);
        g_ebx=MEM32(sp-16);
        g_ebp=MEM32(sp-12);
        g_esi=MEM32(sp-8);
    }
    g_edi=MEM32(sp-4);
    g_esp=sp+4;
}

enum { PC_ROW_ANIMATED=2 };
void fc_guest_rowrefresh(void) {
    uint32_t sp=g_esp;
    menu_save_pair(sp);
    g_esi=MEM32(sp+12);
    g_eax=frontsvc_word(g_esi+16);
    fc_frame_test8(g_eax,FC_ROW_HIDDEN);
    if (fc_row_visible(g_eax)) {
        g_edi=MEM32(sp+8);
        fc_frame_test8(g_eax,FC_ROW_DIRTY);
        if (fc_row_redraw(g_eax)) {
            FRONTSVC_INVOKE(sp-8,0x40b517,FC_ENTRY(fc_guest_rowdraw),g_edi,g_esi);
            g_eax=frontsvc_word(g_esi+16)&~1u;
            frontsvc_store(g_esi+16,g_eax);
        }
        unsigned state=frontsvc_byte(g_esi+16);
        fc_frame_test8(state,PC_ROW_ANIMATED);
        if (state&PC_ROW_ANIMATED) {
            g_eax=MEM32(sp+4);
            g_ecx=frontsvc_word(PC_ROW_REMAINING_MS);
            player_sub(g_ecx,g_eax);
            FcMenuAnimation step=fc_menu_animation(g_ecx,g_eax);
            g_ecx=step.remaining_ms;
            frontsvc_store(PC_ROW_REMAINING_MS,g_ecx);
            if (step.advance) {
                frontsvc_store(PC_ROW_REMAINING_MS,FC_MENU_ROW_PERIOD_MS);
                FRONTSVC_INVOKE(sp-8,0x40b54d,FC_ENTRY(fc_guest_choicenext),g_edi,g_esi);
            }
        }
    }
    menu_end_pair(sp);
}

void fc_guest_buttontick(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+8);
    unsigned dirty=frontsvc_byte(g_esi+40);
    fc_frame_test8(dirty,1);
    if (dirty&1) {
        g_eax=MEM32(sp+4);
        g_ecx=frontsvc_word(PC_PAGE_LAYOUT);
        FRONTSVC_INVOKE(sp-4,0x40b578,FC_ENTRY(fc_guest_buttondraw),g_ecx,g_eax,g_esi);
        g_eax=frontsvc_word(g_esi+40);
        fc_frame_test8(g_eax,254);
        g_eax&=~1u;
        frontsvc_store(g_esi+40,g_eax);
    }
    fc_frame_return_esi(sp);
}

/* Display the chosen player's difficulty. After the row callback the PC
   reads the session again and caches player 1's byte for either player. */
void fc_guest_optionswrite(void) {
    uint32_t sp=g_esp;
    unsigned second=MEM8(sp+4);
    fc_frame_test8(second,second);
    if (!second) {
        g_eax=frontsvc_word(PC_SESSION);
        g_edx=frontsvc_word(PC_PAGE_LAYOUT);
        g_ecx=fc_frame_low16(g_ecx,frontsvc_half(g_eax+PC_SESSION_OPTION_ONE));
        FRONTSVC_INVOKE(sp,0x40beee,FC_ENTRY(fc_guest_rowselect),g_edx,PC_MENU_DIFFICULTY_P1,g_ecx);
        g_eax=frontsvc_word(PC_SESSION);
        g_ecx=fc_frame_low8(g_ecx,frontsvc_byte(g_eax+PC_SESSION_OPTION_ONE));
        frontsvc_store8(PC_SAVE_OPTION,g_ecx);
    } else {
        g_edx=frontsvc_word(PC_SESSION);
        g_ecx=frontsvc_word(PC_PAGE_LAYOUT);
        g_eax=fc_frame_low16(g_eax,frontsvc_half(g_edx+PC_SESSION_OPTION_TWO));
        FRONTSVC_INVOKE(sp,0x40bf1f,FC_ENTRY(fc_guest_rowselect),g_ecx,PC_MENU_DIFFICULTY_P2,g_eax);
        g_edx=frontsvc_word(PC_SESSION);
        g_eax=fc_frame_low8(g_eax,frontsvc_byte(g_edx+PC_SESSION_OPTION_ONE));
        frontsvc_store8(PC_SAVE_OPTION+1,g_eax);
    }
    g_esp=sp+4;
}

/* A difficulty arrow commits only its own row. The PC sign-extends the
   low byte of the selection into that player's live session word. */
void fc_guest_optionsread(void) {
    uint32_t sp=g_esp;
    unsigned second=MEM8(sp+4);
    fc_frame_test8(second,second);
    if (!second) {
        g_eax=frontsvc_i8(PC_MENU_DIFFICULTY_P1+PC_MENU_ROW_CHOICE);
        g_ecx=frontsvc_word(PC_SESSION);
        frontsvc_store8(PC_SAVE_OPTION,g_eax);
        frontsvc_store(g_ecx+PC_SESSION_OPTION_ONE,g_eax);
    } else {
        g_edx=frontsvc_i8(PC_MENU_DIFFICULTY_P2+PC_MENU_ROW_CHOICE);
        frontsvc_store8(PC_SAVE_OPTION+1,g_edx);
        g_eax=frontsvc_word(PC_SESSION);
        frontsvc_store(g_eax+PC_SESSION_OPTION_TWO,g_edx);
    }
    g_esp=sp+4;
}

/* A pair of rows per choice. Fetch the session and selected ID again
   for each callback. The PC stores full words but passes a low half. */
void fc_guest_loadoutsync(void) {
    static const uint32_t sites[2][6]={
        {0x40c021,0x40c044,0x40c067,0x40c088,0x40c0ab,0x40c0ce},
        {0x40c0ee,0x40c111,0x40c134,0x40c155,0x40c178,0x40c19b}
    };
    uint32_t sp=g_esp,f=sp-72;
    unsigned player=MEM8(sp+4);
    for (unsigned group=0;group<FC_MENU_GROUPS;group++)
        for (unsigned id=0;id<FC_MENU_IDS;id++)
            MEM32(f+4*(group*FC_MENU_IDS+id))=(uint32_t)fc_menu_item_row[group][id];
    fc_frame_test8(player,player);
    player=!!player;
    g_edx=3;
    for (unsigned i=0;i<6;i++) {
        unsigned group=i/2;
        uint32_t session=frontsvc_word(PC_SESSION);
        uint32_t id=frontsvc_word(session+pc_session_weapon_offset(player,group));
        uint32_t panel=frontsvc_word(PC_PAGE_LAYOUT);
        uint32_t row=pc_menu_weapon_icon(player,group)+(i%2)*PC_MENU_CARD_OFFSET;
        uint32_t index=MEM16(f+4*(id-10*group));
        uint32_t argument;
        switch (i%3) {
        case 0:
            g_ecx=id; g_eax=panel;
            argument=g_edx=fc_frame_low16(g_edx,index); break;
        case 1:
            g_edx=id; g_ecx=panel;
            argument=g_eax=fc_frame_low16(g_eax,index); break;
        default:
            g_eax=id; g_edx=panel;
            argument=g_ecx=fc_frame_low16(g_ecx,index); break;
        }
        FRONTSVC_INVOKE(f,sites[player][i],FC_ENTRY(fc_guest_rowselect),panel,row,argument);
    }
    player_add(f,72);
    g_esp=sp+4;
}

/* This entry is also called directly when leaving custom selection. */
void fc_guest_gearcommit(void) {
    static const uint32_t sites[2][3]={
        {0x40c358,0x40c37a,0x40c39b},{0x40c3c1,0x40c3e3,0x40c404}
    };
    uint32_t sp=g_esp,f=sp-60;
    unsigned player=MEM8(sp+4);
    g_eax=fc_frame_low8(g_eax,player);
    fc_frame_test8(player,player);
    player=!!player;
    for (unsigned group=0;group<FC_MENU_GROUPS;group++)
        for (unsigned i=0;i<FC_MENU_CHOICES;i++)
            MEM32(f+4*(group*FC_MENU_CHOICES+i))=fc_menu_item_id[group][i];
    for (unsigned group=0;group<FC_MENU_GROUPS;group++) {
        uint32_t row=pc_menu_weapon_icon(player,group);
        FRONTSVC_INVOKE(f,sites[player][group],FC_ENTRY(fc_guest_choicevalue),row);
        uint32_t id=(uint32_t)(int8_t)MEM8(f+4*(5*group+g_eax));
        uint32_t cached=pc_saved_weapon(player,group);
        uint32_t offset=pc_session_weapon_offset(player,group);
        switch (group) {
        case 0:
            g_ecx=frontsvc_word(PC_SESSION);
            g_eax=id;
            frontsvc_store8(cached,id);
            frontsvc_store(g_ecx+offset,id);
            break;
        case 1:
            frontsvc_store8(cached,id);
            g_edx=id;
            g_eax=frontsvc_word(PC_SESSION);
            frontsvc_store(g_eax+offset,id);
            break;
        default:
            g_eax=fc_frame_low8(g_eax,id);
            g_edx=frontsvc_word(PC_SESSION);
            g_ecx=id;
            frontsvc_store8(cached,id);
            frontsvc_store(g_edx+offset,id);
            break;
        }
    }
    player_add(f,60);
    g_esp=sp+4;
}

void fc_guest_resetgear(void) {
    uint32_t f=g_esp-12;
    menu_save_three(f);
    g_eax=MEM32(f+16);
    g_ecx=pc_menu_weapon_slot(g_eax,0);
    g_ebx=PC_MENU_WEAPON_PENDING+g_ecx;
    g_edi=pc_menu_weapon_icon_pointer(g_ecx);
    g_esi=0;
    player_test(0);
    do {
        g_edx=frontsvc_word(g_edi);
        FRONTSVC_INVOKE(f,0x40c78d,FC_ENTRY(fc_guest_choicevalue),g_edx);
        /* Reset reads all three icons for one player, including rows
           whose pending byte was already clear. */
        frontsvc_store8(g_ebx+g_esi,0);
        ++g_esi;
        g_edi+=4;
        player_sub(g_esi,3);
    } while (g_esi<3);
    menu_end_three(f);
}

/* The caller chooses the highlighted map. The caption comes from
   the current selection in the session, even if those IDs differ. */
static void menu_map(int campaign) {
    uint32_t sp=g_esp;
    uint32_t panel=campaign?PC_MENU_CW_PANEL:PC_MENU_PA_PANEL;
    FRONTSVC_INVOKE(sp,campaign?0x40c627:0x40c6b7,FC_ENTRY(fc_guest_panelfill),panel,0);
    uint32_t highlight=MEM32(sp+4);
    g_ecx=5*highlight;
    g_edx=11*highlight;
    g_eax=frontsvc_i8(campaign?PC_SAVE_CW:PC_SAVE_PA);
    uint32_t buttons=campaign?PC_MENU_CW_BUTTONS:PC_MENU_PA_BUTTONS;
    frontsvc_store(buttons+PC_MENU_BUTTON_FLAGS+4*g_edx,1);
    g_edx=frontsvc_word(PC_PAGE_LAYOUT);
    g_eax*=3;
    g_ecx=fc_frame_low16(g_ecx,frontsvc_half((campaign?0x4882f4:0x488264)+8*g_eax));
    FRONTSVC_INVOKE(sp,campaign?0x40c663:0x40c6f3,FC_ENTRY(fc_guest_rowselect),g_edx,campaign?PC_MENU_CW_TITLE:PC_MENU_PA_TITLE,g_ecx);
    g_eax=fc_frame_low8(g_eax,MEM8(sp+8));
    fc_frame_test8(g_eax,g_eax);
    if ((uint8_t)g_eax) {
        g_eax=frontsvc_word(PC_PAGE_LAYOUT);
        FRONTSVC_INVOKE(sp,campaign?0x40c679:0x40c709,FC_ENTRY(fc_guest_repaintpanel),g_eax);
    }
    g_esp=sp+4;
}
void fc_guest_campaignmap(void) { menu_map(1); }
void fc_guest_assaultmap(void) { menu_map(0); }
