/* The old actor model carries two separate action words and two
   animation instances. Keep callback boundaries visible while the
   surrounding actor update still runs on guest frames. */
#include "rewrite_player_frame.h"
#include "rewrite_form.h"
#include "rewrite_form_layout.h"
#include "native_form.h"

enum { CUTSCENE_ACTOR=0x511c08 };
typedef struct { uint32_t sp,actor,private_data,proxy; } FormFrame;

static uint32_t read_form(uint32_t p,unsigned width) {
    uint32_t v=width==4?MEM32(p):width==2?MEM16(p):MEM8(p);
    return v;
}
static uint32_t word(uint32_t p) { return read_form(p,4); }
static uint32_t byte(uint32_t p) { return read_form(p,1); }
static uint32_t short_value(uint32_t p) { return (read_form(p,2)^0x8000u)-0x8000u; }
static void put(uint32_t p,uint32_t value,unsigned width) {
    if (width==4) MEM32(p)=value;
    else if (width==2) {value&=65535; MEM16(p)=value;}
    else {value&=255; MEM8(p)=value;}
}
static uint32_t low(uint32_t v,uint32_t b) { return (v&~255u)|b; }
static void cmp_byte(uint32_t v,uint32_t b) {
    player_flags(FK_NARROW(FK_CMP,24),v<<24,b<<24,v<b);
}
static void invoke(FormFrame f,uint32_t resume,uint32_t pc,void (*child)(void),
                   unsigned count,uint32_t a,uint32_t b,uint32_t c,uint32_t d) {
    uint32_t parent=g_cur_func;
    uint32_t args=f.sp-16-4*count;
    MEM32(args)=a;
    if (count>=2) MEM32(args+4)=b;
    if (count==4) { MEM32(args+8)=c; MEM32(args+12)=d; }
    (void)resume; (void)pc;
    g_esp=args-4;
    MEM32(g_esp)=RECOMP_RETADDR;
    child();
    g_cur_func=parent;
    player_add(g_esp,4*count);
    g_esp+=4*count;
}

static void consume_displacement(FormFrame f) {
    uint32_t p=f.private_data,a=f.actor;
    g_eax=word(p+PC_PLAYER_DISPLACEMENT_X);
    if (!g_eax && !word(p+PC_PLAYER_DISPLACEMENT_Y) &&
        !word(p+PC_PLAYER_DISPLACEMENT_Z)) return;
    uint32_t x=word(a+PC_ACTOR_X);
    uint32_t y=word(a+PC_ACTOR_Y);
    uint32_t z=word(a+PC_ACTOR_Z);
    put(a+PC_ACTOR_X,x+g_eax,4);
    put(a+PC_ACTOR_Y,y+word(p+PC_PLAYER_DISPLACEMENT_Y),4);
    g_edx=word(p+PC_PLAYER_DISPLACEMENT_Z);
    g_eax=z+g_edx;
    put(a+PC_ACTOR_Z,g_eax,4);
    put(p+PC_PLAYER_DISPLACEMENT_Z,0,4);
    put(p+PC_PLAYER_DISPLACEMENT_Y,0,4);
    put(p+PC_PLAYER_DISPLACEMENT_X,0,4);
}

static void check_request(FormFrame f) {
    uint32_t p=f.private_data;
    uint32_t suppress=byte(p+PC_PLAYER_SUPPRESS_INPUT);
    g_eax=low(g_eax,suppress);
    g_ecx=word(p+PC_PLAYER_ACTIONS);
    MEM32(f.sp+4)=g_ecx;
    FcFormInput input=fc_form_input(g_ecx,suppress);
    g_ecx=input.local;
    if (suppress) MEM32(f.sp+4)=g_ecx;
    /* Each failed gate skips the following guest reads. Feedback leaves
       the pending form intact for start_change. */
    if (!input.toggle || byte(p+PC_PLAYER_FORM_DIRECTION) || word(CUTSCENE_ACTOR)) return;
    g_eax=word(f.actor+PC_ACTOR_PLAYER);
    if (byte(g_eax+PC_PLAYER_LOSS_MARKER)) return;
    uint32_t blocked=byte(g_eax+PC_PLAYER_FORM_BLOCKED);
    if (blocked) {
        cmp_byte(blocked,0);
        invoke(f,0x4421e1,0x433d00,FC_ENTRY(fc_guest_soundevent),2,42,f.actor,0,0);
        g_ecx=MEM32(f.sp+4);
    } else {
        g_edx=low(g_edx,byte(p+PC_PLAYER_FORM));
        put(p+PC_PLAYER_REQUESTED_FORM,1u-(g_edx&255),1);
    }
}

static void start_change(FormFrame f) {
    uint32_t p=f.private_data;
    uint32_t current=byte(p+PC_PLAYER_FORM);
    uint32_t wanted=byte(p+PC_PLAYER_REQUESTED_FORM);
    g_edx=low(g_edx,current);
    g_eax=low(g_eax,wanted);
    if (current==wanted) return;
    uint32_t blend=word(p+PC_PLAYER_FORM_BLEND);
    FcFormAnimation motion=fc_form_start(blend);
    int reverse=motion.direction==UINT32_MAX;
    player_sub(blend,0);
    uint32_t proxy=f.proxy+PC_PROXY_ANIMATION,body=f.actor+PC_MOTION_ANIMATION;
    if (reverse) g_edx=proxy;
    else g_eax=proxy;
    put(p+PC_PLAYER_FORM_DIRECTION,motion.direction,1);
    invoke(f,reverse?0x44226d:0x44222e,0x431140,FC_ENTRY(fc_guest_clip_select),4,proxy,motion.proxy,motion.direction,0);
    if (reverse) g_eax=body;
    else g_ecx=body;
    invoke(f,reverse?0x442281:0x442242,0x431140,FC_ENTRY(fc_guest_clip_select),4,body,motion.body,motion.direction,0);
    if (!reverse) {
        put(p+PC_PLAYER_FORM,FC_FORM_HOVER,1);
        put(p+PC_PLAYER_HOVER_TURN,0,2);
    }
    current=byte(p+PC_PLAYER_FORM);
    g_eax=MEM32(f.sp+16);
    put(p+PC_PLAYER_REQUESTED_FORM,current,1);
    put(g_eax,word(g_eax)|1,4);
    g_ecx=MEM32(f.sp+4);
}

static void finish_change(FormFrame f,FcFormStep step) {
    uint32_t p=f.private_data,a=f.actor;
    FcFormAnimation motion=fc_form_idle(step.reverse?FC_FORM_WALKER:FC_FORM_HOVER);
    g_eax=f.proxy+PC_PROXY_ANIMATION;
    put(p+PC_PLAYER_FORM_BLEND,step.end,4);
    put(p+PC_PLAYER_FORM_DIRECTION,0,1);
    invoke(f,step.reverse?0x4422f3:0x442377,0x431140,FC_ENTRY(fc_guest_clip_select),4,g_eax,motion.proxy,1,0);
    g_ecx=a+PC_MOTION_ANIMATION;
    /* Ending in walker mode resets both markers before the body call.
       Ending in hover mode leaves them visible to that call. */
    if (!step.reverse) invoke(f,0x44238b,0x431140,FC_ENTRY(fc_guest_clip_select),4,g_ecx,motion.body,1,0);
    put(a+PC_ACTOR_FORM_MARKER,0,2);
    put(p+PC_PLAYER_HOVER_IDLE,0,2);
    if (step.reverse) {
        invoke(f,0x442314,0x431140,FC_ENTRY(fc_guest_clip_select),4,g_ecx,motion.body,1,0);
        put(p+PC_PLAYER_FORM,FC_FORM_WALKER,1);
        put(p+PC_PLAYER_REQUESTED_FORM,FC_FORM_WALKER,1);
        invoke(f,0x44232e,0x4341d0,FC_ENTRY(fc_guest_soundfollow),2,255,a,0,0);
    }
}

static void change_shape(FormFrame f,uint32_t direction) {
    uint32_t p=f.private_data,a=f.actor;
    uint32_t old=word(p+PC_PLAYER_FORM_BLEND);
    FcFormStep step=fc_form_step(old,MEM32(f.sp+8),direction);
    g_edx=step.step;
    put(p+PC_PLAYER_FORM_BLEND,step.raw,4);
    if (step.reverse) player_add(old,step.step);
    else player_sub(step.raw,FC_FORM_UNIT);
    if (step.complete) finish_change(f,step);

    g_edx=word(p+PC_PLAYER_FORM_BLEND);
    g_ecx=p+PC_PLAYER_SUPPORT_HISTORY; g_eax=a+PC_ACTOR_MODEL;
    invoke(f,0x4423b4,0x441cf0,FC_ENTRY(fc_guest_player_footprint),4,g_eax,g_ecx,g_edx,a);
    uint32_t height=fc_form_height(word(p+PC_PLAYER_FORM_BLEND));
    uint32_t previous=short_value(a+PC_ACTOR_FORM_HEIGHT);
    put(a+PC_ACTOR_FORM_HEIGHT,height,2);
    g_ecx=height-previous;
    g_edx=word(a+PC_ACTOR_Y)+g_ecx;
    put(a+PC_ACTOR_Y,g_edx,4);
    direction=byte(p+PC_PLAYER_FORM_DIRECTION);
    if (direction) {
        cmp_byte(direction,0);
        g_edx=word(p+PC_PLAYER_FORM_BLEND); g_eax=f.proxy+PC_PROXY_ANIMATION;
        invoke(f,0x4423fc,0x431200,FC_ENTRY(fc_guest_clip_step),4,a,g_eax,g_edx,0);
        g_ecx=word(p+PC_PLAYER_FORM_BLEND); g_edx=a+PC_MOTION_ANIMATION;
        invoke(f,0x442414,0x431200,FC_ENTRY(fc_guest_clip_step),4,a,g_edx,g_ecx,0);
    }
    g_eax=short_value(f.proxy+PC_PROXY_FRAME);
    player_add(f.proxy,PC_ACTOR_MODEL);
    g_ebp=f.proxy+PC_ACTOR_MODEL;
    invoke(f,0x442428,0x4297e0,FC_ENTRY(fc_guest_frame_bounds),2,g_ebp,g_eax,0,0);
    g_ecx=short_value(a+PC_MOTION_FRAME); g_eax=a+PC_ACTOR_MODEL;
    invoke(f,0x44243c,0x4297e0,FC_ENTRY(fc_guest_frame_bounds),2,g_eax,g_ecx,0,0);
    uint32_t retained=word(p+PC_PLAYER_ACTIONS);
    uint32_t local=MEM32(f.sp+4);
    put(p+PC_PLAYER_ACTIONS,retained&FC_FORM_RETAIN,4);
    g_ecx=MEM32(f.sp+4)=local&FC_FORM_LIMITED;
}

static void restrict_input(FormFrame f) {
    uint32_t p=f.private_data;
    g_eax=word(CUTSCENE_ACTOR);
    if (!g_eax) {
        uint32_t delay=short_value(p+PC_PLAYER_EFFECT_TIME);
        if (!delay || delay>>31) {
            g_edx=word(f.actor+PC_ACTOR_PLAYER);
            if (!byte(g_edx+PC_PLAYER_LOSS_MARKER)) return;
        }
    } else {
        uint32_t actions=word(p+PC_PLAYER_ACTIONS);
        if (actions&FC_INPUT_MAP) {
            player_flags(FK_TEST,actions,FC_INPUT_MAP,0);
            invoke(f,0x44248d,0x43b170,FC_ENTRY(fc_guest_retireactor),1,g_eax,0,0,0);
            g_ecx=MEM32(f.sp+4);
            put(p+PC_PLAYER_MAP_STATE,3,4);
            put(CUTSCENE_ACTOR,0,4);
        }
    }
    g_edx=word(p+PC_PLAYER_ACTIONS)&FC_FORM_LIMITED;
    g_ecx&=FC_FORM_LIMITED;
    put(p+PC_PLAYER_ACTIONS,g_edx,4);
}

void fc_guest_player_form(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebx; MEM32(sp-8)=g_ebp;
    MEM32(sp-12)=g_esi; MEM32(sp-16)=g_edi;
    g_edi=MEM32(sp+4); g_ebx=0;
    put(MEM32(sp+16),0,4);
    g_esi=word(g_edi+PC_ACTOR_PLAYER); g_ebp=word(g_edi+PC_ACTOR_PROXY);
    FormFrame f={sp,g_edi,g_esi,g_ebp};
    consume_displacement(f);
    check_request(f);
    start_change(f);
    uint32_t direction=byte(g_esi+PC_PLAYER_FORM_DIRECTION);
    if (direction) change_shape(f,direction);
    restrict_input(f);
    uint32_t actions=fc_mover_actions(g_ecx);
    uint32_t form=byte(g_esi+PC_PLAYER_FORM);
    uint32_t delta=MEM32(sp+8),steps=MEM32(sp+12);
    cmp_byte(form,FC_FORM_HOVER);
    if (form==FC_FORM_HOVER) {
        g_eax=low(g_ecx&FC_FORM_OPPOSING,FC_FORM_HOVER);
        g_ecx=steps; g_edx=delta;
        invoke(f,0x4424e5,0x442510,FC_ENTRY(fc_guest_floatermove),4,f.actor,delta,steps,actions);
    } else {
        g_eax=steps; g_ecx=delta;
        invoke(f,0x4424fd,0x444100,FC_ENTRY(fc_guest_groundmotion),4,f.actor,delta,steps,actions);
    }
    g_edi=MEM32(sp-16); g_esi=MEM32(sp-12);
    g_ebp=MEM32(sp-8); g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}
