/* PC block copy. The three arguments are destination, source and
   byte count. Preserve the result of the last arithmetic operation, the
   guest transfer order and every return through the original 12-byte frame. */
#include "gameplay/player/rewrite_player_frame.h"
#include "rewrite_blockmove.h"

/* Only the destination of a word copy is necessarily aligned. Read the
   complete source before the write, even if the two dwords share bytes. */
typedef struct __attribute__((packed,may_alias)) { uint32_t value; } MoveWord;
#define FC_BLOCKMOVE_WORD(p) (((volatile MoveWord *)ADDR(p))->value)

static inline uint32_t move_read_word(uint32_t p) {
    uint32_t value=FC_BLOCKMOVE_WORD(p);
    return value;
}

static inline void move_word(uint32_t dst,uint32_t src) {
    uint32_t value=move_read_word(src);
    FC_BLOCKMOVE_WORD(dst)=value;
}

static inline void move_byte(uint32_t offset) {
    uint32_t src=g_esi+offset,dst=g_edi+offset;
    uint8_t value=MEM8(src);
    /* AL survives the alignment pass into the short backward handoff. */
    g_eax=(g_eax&0xffffff00u)|value;
    MEM8(dst)=value;
}

static void move_return(void) {
    uint32_t frame=g_ebp;
    g_esi=MEM32(g_esp);
    g_edi=MEM32(g_esp+4);
    g_ebp=MEM32(frame);
    g_esp=frame+8;
}

static void move_bytes(unsigned reverse,unsigned count) {
    for (unsigned i=0;i<count;i++) move_byte(reverse?3-i:i);
    g_eax=MEM32(g_ebp+8);
    move_return();
}

static void move_finish(unsigned reverse,unsigned count) {
    move_bytes(reverse,count);
}

/* A cut within the unrolled copy has fewer remaining words than the
   original count. ECX still carries the full signed displacement. */
static void move_unrolled(unsigned reverse,unsigned remaining) {
    uint32_t displacement=4*g_ecx;
    while (remaining) {
        uint32_t offset=reverse?displacement+4*remaining:displacement-4*remaining;
        move_word(g_edi+offset,g_esi+offset);
        --remaining;
    }
    player_add(g_edi,displacement);
    g_edi+=displacement;
    g_esi+=displacement;
    move_finish(reverse,g_edx);
}

static void move_short_forward(void) {
    /* Zero whole words must leave the preceding comparison flags live. */
    if (g_ecx) move_unrolled(0,g_ecx);
    else move_finish(0,g_edx);
}

static void move_short_backward(void) {
    uint32_t words=g_ecx;
    player_sub(0,g_ecx);
    g_ecx=0u-g_ecx;
    if (!words) {
        move_finish(1,g_edx);
        return;
    }
    /* The backward suffix owns the return on this same frame. Each
       extra word enters one 8-byte load/store pair earlier. Preserve
       that guest PC in the resolver, current function and call ring. */
    uint32_t target=0x478824u-8*(words-1);
    uint32_t _flag_k,_flag_a,_flag_b,_cf;
    RECOMP_FLAGS_IN();
    RECOMP_ITAIL(target);
    return;
}

static void move_aligned(unsigned reverse,unsigned leading) {
    g_edx=g_ecx&3u;
    for (unsigned i=0;i<leading;i++) move_byte(reverse?3-i:i);
    uint32_t delta=reverse?0u-leading:leading;
    g_esi+=delta;
    g_edi+=delta;
    g_ecx>>=2;
    player_sub(g_ecx,8);
    if (g_ecx<8) {
        if (reverse) move_short_backward();
        else move_short_forward();
        return;
    }
    /* REP MOVSD leaves its comparison flags live. Direction is local
       to this loop, just as STD is paired with CLD before every tail. */
    uint32_t step=reverse?0u-4u:4u;
    while (g_ecx) {
        move_word(g_edi,g_esi);
        g_edi+=step;
        g_esi+=step;
        --g_ecx;
    }
    move_finish(reverse,g_edx);
}

void fc_guest_blockmove(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebp;
    g_ebp=sp-4;
    MEM32(sp-8)=g_edi;
    MEM32(sp-12)=g_esi;
    g_esp=sp-12;
    g_esi=MEM32(sp+8);
    g_ecx=MEM32(sp+12);
    g_edi=MEM32(sp+4);
    g_eax=g_esi+g_ecx;
    g_edx=g_ecx;
    unsigned reverse=g_edi>g_esi && g_edi<g_eax;
    if (reverse) {
        g_esi+=g_ecx-4;
        g_edi+=g_ecx-4;
    }
    uint32_t residue=g_edi&3u;
    if (!residue) {
        move_aligned(reverse,0);
        return;
    }

    /* The two tiny paths leave different counters. Forward has already
       subtracted four when it reaches the final bytes. */
    g_eax=g_edi;
    g_edx=3;
    if (g_ecx<4) {
        player_sub(g_ecx,4);
        uint32_t count=g_ecx;
        if (!reverse) g_ecx-=4;
        move_finish(reverse,count);
        return;
    }
    g_eax=residue;
    unsigned leading=reverse?residue:4-residue;
    g_ecx-=leading;
    move_aligned(reverse,leading);
}

/* Sorted guest cuts. All 33 share the same 12-byte frame. At 4786d9
   the destination is already in EAX, so even the reload is omitted. */
void fc_guest_resume_blockmove_0(void)  { move_short_forward(); }
void fc_guest_resume_blockmove_1(void)  { move_aligned(0,3); }
void fc_guest_resume_blockmove_2(void)  { move_aligned(0,2); }
void fc_guest_resume_blockmove_3(void)  { move_aligned(0,1); }
void fc_guest_resume_blockmove_4(void)  { move_unrolled(0,7); }
void fc_guest_resume_blockmove_5(void)  { move_unrolled(0,6); }
void fc_guest_resume_blockmove_6(void)  { move_unrolled(0,5); }
void fc_guest_resume_blockmove_7(void)  { move_unrolled(0,4); }
void fc_guest_resume_blockmove_8(void)  { move_unrolled(0,3); }
void fc_guest_resume_blockmove_9(void)  { move_unrolled(0,2); }
void fc_guest_resume_blockmove_10(void) { move_unrolled(0,1); }
void fc_guest_resume_blockmove_11(void) { move_finish(0,g_edx); }
void fc_guest_resume_blockmove_12(void) { move_bytes(0,0); }
void fc_guest_resume_blockmove_13(void) { move_bytes(0,1); }
void fc_guest_resume_blockmove_14(void) { move_bytes(0,2); }
void fc_guest_resume_blockmove_15(void) { move_return(); }
void fc_guest_resume_blockmove_16(void) { move_bytes(0,3); }
void fc_guest_resume_blockmove_17(void) { move_short_backward(); }
void fc_guest_resume_blockmove_18(void) { move_aligned(1,1); }
void fc_guest_resume_blockmove_19(void) { move_aligned(1,2); }
void fc_guest_resume_blockmove_20(void) { move_aligned(1,3); }
void fc_guest_resume_blockmove_21(void) { move_unrolled(1,7); }
void fc_guest_resume_blockmove_22(void) { move_unrolled(1,6); }
void fc_guest_resume_blockmove_23(void) { move_unrolled(1,5); }
void fc_guest_resume_blockmove_24(void) { move_unrolled(1,4); }
void fc_guest_resume_blockmove_25(void) { move_unrolled(1,3); }
void fc_guest_resume_blockmove_26(void) { move_unrolled(1,2); }
void fc_guest_resume_blockmove_27(void) { move_unrolled(1,1); }
void fc_guest_resume_blockmove_28(void) { move_finish(1,g_edx); }
void fc_guest_resume_blockmove_29(void) { move_bytes(1,0); }
void fc_guest_resume_blockmove_30(void) { move_bytes(1,1); }
void fc_guest_resume_blockmove_31(void) { move_bytes(1,2); }
void fc_guest_resume_blockmove_32(void) { move_bytes(1,3); }
