/* Advance one actor's animation. The two words in the caller's frame
   become the packet cursor and the packet. They must survive a change
   to another descriptor during the same update. */
#include "rewrite_anim_layout.h"
#include "rewrite_anim_frame.h"

static uint32_t sign_byte(uint32_t v) {return (v^128u)-128u;}
static uint32_t sign_short(uint32_t v) {return ((v&65535u)^32768u)-32768u;}
static uint32_t draw_choice(uint32_t sp,uint32_t control,uint32_t mask) {
    fc_frame_test8(control,mask);
    /* Both RNG sites take no arguments. The second runs only when the
       direction is nonzero and consumes its own draw. */
    player_call(FC_ENTRY(fc_guest_rng_draw_primary),sp-20,0,0,0,0,0);
    return g_eax;
}
static void send_frame_event(uint32_t sp) {
    g_edx=sp+4;
    player_flags(FK_TEST,g_eax,65535,0);
    g_eax&=65535;
    g_ecx=sign_short(g_ecx);
    player_call(FC_ENTRY(fc_guest_clip_event),sp-36,4,g_eax,g_ecx,sp+4,sp+8);
}

static void initial_event(uint32_t sp) {
    uint32_t flags=get_byte(g_esi+PC_ANIM_FLAGS);
    g_eax=byte_low(g_eax,flags);
    if (!(flags&FC_FRAME_INITIAL)) return;
    set_byte(g_esi+PC_ANIM_FLAGS,flags&~FC_FRAME_INITIAL);
    uint32_t event=get_short(g_edi+PC_CLIP_EVENT);
    g_eax=short_low(g_eax,event);
    if (event) {
        g_ecx=signed_short(g_esi+PC_ANIM_FRAME);
        send_frame_event(sp);
    }
}
static void static_frame(uint32_t sp) {
    uint32_t event=get_short(g_edi+PC_CLIP_EVENT);
    g_edi=short_low(g_edi,event);
    fc_frame_test_value16(event);
    if (event) {
        g_eax=signed_short(g_esi+PC_ANIM_FRAME);
        g_ecx=sp+8; g_edx=sp+4;
        player_flags(FK_TEST,g_edi,65535,0);
        g_edi=event;
        player_call(FC_ENTRY(fc_guest_clip_event),sp-36,4,event,g_eax,sp+4,sp+8);
    }
}
static void sample_frame(uint32_t sp) {
    uint32_t from=get_short(g_edi+PC_CLIP_FIRST);
    uint32_t to=signed_short(g_edi+PC_CLIP_LAST);
    g_ecx=short_low(g_ecx,from);
    g_edx=sign_short(from);
    uint32_t part=fc_clip_sample(g_edx,to,MEM32(sp+12));
    player_add(part,g_ecx);
    set_short(g_esi+PC_ANIM_FRAME,part+g_ecx);
}
static void finish_frame(uint32_t sp) {
    uint32_t end=get_short(g_esi+PC_ANIM_END);
    uint32_t direction=sign_byte(get_byte(g_esi+PC_ANIM_DIRECTION));
    g_ecx=sign_short(end); g_ebx=g_ecx+direction;
    g_edx=signed_short(g_esi+PC_ANIM_FRAME);
    if (!fc_clip_past_end((int16_t)g_edx,(int16_t)end,(int8_t)direction)) return;
    set_short(g_esi+PC_ANIM_FRAME,end);
    g_eax=get_short(g_edi+PC_CLIP_EVENT);
    if (g_eax) send_frame_event(sp);
    MEM32(sp+8)|=1;
}
static uint32_t other_end(uint32_t base) {
    uint32_t last=get_short(g_edi+PC_CLIP_LAST);
    uint32_t first=get_short(g_edi+PC_CLIP_FIRST);
    return short_low(base,fc_clip_end_sum(first,last));
}
static void bounce(void) {
    uint32_t end=get_short(g_esi+PC_ANIM_END);
    if (get_short(g_esi+PC_ANIM_FRAME)!=end) return;
    uint32_t reverse=fc_clip_reverse(get_byte(g_esi+PC_ANIM_DIRECTION));
    g_ecx=byte_low(g_ecx,reverse);
    set_byte(g_esi+PC_ANIM_DIRECTION,reverse);
    g_edx=other_end(g_edx)-end;
    set_short(g_esi+PC_ANIM_END,g_edx);
}
static int select_successor(uint32_t sp) {
    g_edx=get_byte(g_esi+PC_ANIM_INDEX);
    if (g_eax!=g_edx) {
        player_sub(g_edx,g_eax);
        player_call(FC_ENTRY(fc_guest_clip_select),sp-36,4,g_esi,g_eax,FC_CLIP_CARRY,FC_FRAME_INITIAL);
        g_edi=g_eax;
        return 1;
    }
    g_eax=other_end(g_eax)-g_ecx;
    set_short(g_esi+PC_ANIM_FRAME,g_eax);
    uint32_t event=get_short(g_edi+PC_CLIP_EVENT);
    g_ecx=short_low(g_ecx,event);
    if (event) {
        g_edx=sp+4;
        player_flags(FK_TEST,g_ecx,65535,0);
        g_ecx=event;
        g_eax=sign_short(g_eax);
        player_call(FC_ENTRY(fc_guest_clip_event),sp-36,4,event,g_eax,sp+4,sp+8);
    }
    return 0;
}
/* A clock has both a normal start and dispatchable points inside a
   suspended invocation. They share the same frame and phase operations.
   At ADVANCE the period has already been tested. At SUCCESSOR the next
   index is known. Returning never recomputes comparison flags. */
typedef enum {
    CLIP_DESCRIPTOR, CLIP_DIRECTION, CLIP_ACCUMULATE, CLIP_ADVANCE,
    CLIP_SUCCESSOR, CLIP_RECHECK, CLIP_STILL, CLIP_ABSOLUTE, CLIP_RETURN
} ClockPhase;

static ClockPhase descriptor(uint32_t sp) {
    initial_event(sp);
    uint32_t kind=get_byte(g_edi+PC_CLIP_KIND);
    g_eax=byte_low(g_eax,kind);
    enum FcClipMode mode=fc_clip_mode(kind);
    if (mode==FC_CLIP_STILL) return CLIP_STILL;
    if (mode==FC_CLIP_ABSOLUTE) return CLIP_ABSOLUTE;
    uint32_t options=get_byte(g_edi+PC_CLIP_OPTIONS);
    if (options&FC_CLIP_RANDOM_NEXT) {
        uint32_t draw=draw_choice(sp,options,FC_CLIP_RANDOM_NEXT);
        g_eax=draw&63;
        g_ebp=fc_clip_choice(draw);
        if (g_ebp<2) g_edx=g_ebp;
    }
    return CLIP_DIRECTION;
}
static ClockPhase delta(uint32_t sp) {
    uint32_t direction=get_byte(g_esi+PC_ANIM_DIRECTION);
    g_eax=byte_low(g_eax,direction);
    if (!direction) {fc_frame_test8(0,0);return CLIP_RETURN;}
    uint32_t options=get_byte(g_edi+PC_CLIP_OPTIONS);
    if (options&FC_CLIP_JITTER) {
        uint32_t draw=draw_choice(sp,options,FC_CLIP_JITTER);
        g_ecx=fc_clip_jitter(MEM32(sp+12),draw);
    } else g_ecx=MEM32(sp+12);
    return CLIP_ACCUMULATE;
}
static ClockPhase due(uint32_t budget) {
    g_ecx=get_word(g_edi+PC_CLIP_PERIOD);
    g_eax=budget;
    if (fc_clip_due(budget,g_ecx)) return CLIP_ADVANCE;
    player_sub(budget,g_ecx);
    return CLIP_RETURN;
}
static ClockPhase advance_frame(uint32_t sp) {
    int8_t movement=(int8_t)get_byte(g_esi+PC_ANIM_DIRECTION);
    g_edx=short_low(g_edx,(uint16_t)movement);
    FcClipAdvance step=fc_clip_advance(g_eax,g_ecx,get_short(g_esi+PC_ANIM_FRAME),movement);
    set_short(g_esi+PC_ANIM_FRAME,step.frame);
    g_ecx=short_low(g_ecx,get_short(g_esi+PC_ANIM_FRAME));
    set_word(g_esi+PC_ANIM_BUDGET,step.remainder);
    uint32_t event=get_short(g_edi+PC_CLIP_EVENT);
    g_eax=short_low(step.remainder,event);
    if (event) send_frame_event(sp);
    /* The event may replace the frame, direction, or endpoint. */
    switch (fc_clip_end(get_byte(g_edi+PC_CLIP_END_MODE))) {
    case FC_CLIP_FOLLOW:
        g_ecx=short_low(g_ecx,get_short(g_esi+PC_ANIM_END));
        movement=(int8_t)get_byte(g_esi+PC_ANIM_DIRECTION);
        g_edx=signed_short(g_esi+PC_ANIM_FRAME);
        if (fc_clip_past_end((int16_t)g_edx,(int16_t)g_ecx,movement)) {
            MEM32(sp+8)|=1;
            g_eax=get_byte(g_edi+pc_clip_successor(g_ebp));
            return CLIP_SUCCESSOR;
        }
        break;
    case FC_CLIP_BOUNCE:bounce();break;
    case FC_CLIP_FINISH:finish_frame(sp);break;
    case FC_CLIP_CONTINUE:break;
    }
    return CLIP_RECHECK;
}

static uint32_t play_clock(uint32_t sp,ClockPhase phase) {
    for (;;) {
        switch (phase) {
        case CLIP_DESCRIPTOR:phase=descriptor(sp);break;
        case CLIP_DIRECTION:phase=delta(sp);break;
        case CLIP_ACCUMULATE:
            /* A successor inherits the remainder, never a second full delta. */
            g_ebx=get_word(g_esi+PC_ANIM_BUDGET);
            MEM32(sp+12)=0;
            g_ebx+=g_ecx;
            set_word(g_esi+PC_ANIM_BUDGET,g_ebx);
            phase=due(g_ebx);
            break;
        case CLIP_ADVANCE:phase=advance_frame(sp);break;
        case CLIP_SUCCESSOR:phase=select_successor(sp)?CLIP_DESCRIPTOR:CLIP_RECHECK;break;
        case CLIP_RECHECK:phase=due(get_word(g_esi+PC_ANIM_BUDGET));break;
        case CLIP_STILL:static_frame(sp);return MEM32(sp+8);
        case CLIP_ABSOLUTE:sample_frame(sp);return MEM32(sp+8);
        case CLIP_RETURN:return MEM32(sp+8);
        }
    }
}
static uint32_t step_sequence(uint32_t sp) {
    if (!get_word(g_esi)) {player_test(0);return 0;}
    g_eax=MEM32(sp+4);
    if (g_eax) {
        player_test(g_eax);
        player_call(FC_ENTRY(fc_guest_clip_queue),sp-28,2,g_eax,g_esi,0,0);
    }
    if (get_byte(g_esi+PC_ANIM_FLAGS)&FC_FRAME_HOLD) {player_test(0);return 0;}
    g_edi=get_word(g_esi+PC_ANIM_CLIP); g_ebp=MEM32(sp+16);
    MEM32(sp+8)=0; MEM32(sp+4)=1;
    return play_clock(sp,CLIP_DESCRIPTOR);
}
static void leave_clock(uint32_t sp) {
    g_edi=MEM32(sp-16); g_esi=MEM32(sp-12);
    g_ebp=MEM32(sp-8); g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}
void fc_guest_clip_step(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebx; MEM32(sp-8)=g_ebp;
    MEM32(sp-12)=g_esi; MEM32(sp-16)=g_edi;
    g_esi=MEM32(sp+8);
    g_eax=step_sequence(sp);
    leave_clock(sp);
}

static void resume_clock(ClockPhase phase) {
    uint32_t sp=g_esp+16;
    g_eax=play_clock(sp,phase);
    leave_clock(sp);
}
void fc_guest_resume_clip_descriptor(void) { resume_clock(CLIP_DESCRIPTOR); }
void fc_guest_resume_clip_direction(void) { resume_clock(CLIP_DIRECTION); }
void fc_guest_resume_clip_accumulate(void) { resume_clock(CLIP_ACCUMULATE); }
void fc_guest_resume_clip_advance(void) { resume_clock(CLIP_ADVANCE); }
void fc_guest_resume_clip_successor(void) { resume_clock(CLIP_SUCCESSOR); }
void fc_guest_resume_clip_recheck(void) { resume_clock(CLIP_RECHECK); }
void fc_guest_resume_clip_still(void) { resume_clock(CLIP_STILL); }
void fc_guest_resume_clip_absolute(void) { resume_clock(CLIP_ABSOLUTE); }
void fc_guest_resume_clip_return(void) { resume_clock(CLIP_RETURN); }
