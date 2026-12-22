/* The factory consumes a partly initialized stack request. Preserve
 * every untouched byte, including the padding around packed fields. */
#include "native_field.h"
#include "native_projectile.h"
#include "rewrite_field_layout.h"
#include "rewrite_dispatch_layout.h"
#include "math/native_vector.h"
#include "gameplay/actors/rewrite_actor_frame.h"
#include "gameplay/actors/actor_callbacks.h"

static uint32_t field_request(uint32_t buffer,uint32_t source,unsigned kind,uint32_t flags) {
    uint32_t number=actor_half(source+PC_ACTOR_NUMBER);
    uint32_t type=actor_byte(source+PC_ACTOR_CLASS);
    MEM32(buffer)=pc_constructed_callback(kind);
    MEM32(buffer+4)=0;
    MEM32(buffer+8)=buffer+16;
    MEM32(buffer+12)=0;
    MEM32(buffer+16)=fc_projectile_number(number,type);
    MEM8(buffer+20)=kind;
    uint32_t owner;
    if (kind==FC_CLASS_SHOT) {
        MEM8(buffer+45)=actor_byte(source+PC_ACTOR_GROUP);
        owner=actor_word(source+PC_ACTOR_FLAGS);
        MEM8(buffer+44)=actor_byte(source+PC_ACTOR_TEAM);
    } else {
        if (kind==FC_CLASS_SPLIT) MEM8(buffer+44)=actor_byte(source+PC_ACTOR_TEAM);
        MEM8(buffer+45)=actor_byte(source+PC_ACTOR_GROUP);
        if (kind==FC_CLASS_MINE) MEM8(buffer+44)=actor_byte(source+PC_ACTOR_TEAM);
        owner=actor_word(source+PC_ACTOR_FLAGS);
    }
    MEM32(buffer+36)=fc_field_flags(flags,owner);
    MEM16(buffer+40)=kind==FC_CLASS_MINE?20000:40;
    MEM16(buffer+46)=0;
    MEM8(buffer+48)=0;
    MEM16(buffer+50)=0;
    return type;
}

static void field_publish(uint32_t sp,unsigned bytes,uint32_t site) {
    uint32_t p=sp-bytes;
    unsigned saved=bytes==96?16:12;
    MEM32(p-saved-4)=p;
    actor_call(site,FC_ENTRY(fc_guest_createactor),p-saved-8,1);
    g_edi=MEM32(p-saved);
    g_esi=MEM32(p-saved+4);
    if (saved==16) g_ebp=MEM32(p-8);
    g_ebx=MEM32(p-4);
    player_add(p,bytes);
    g_esp=sp+4;
}

void fc_guest_shotrequest(void) {
    uint32_t sp=g_esp,p=sp-108;
    MEM32(p-4)=g_ebx;
    MEM32(p-8)=g_esi;
    MEM32(p-12)=g_edi;
    uint32_t source=MEM32(sp+20);
    uint32_t type=field_request(p,source,FC_CLASS_SHOT,MEM32(sp+28));
    g_ebx=actor_al(g_ebx,type);
    MEM32(p+100)=MEM32(sp+48);
    MEM8(p+93)=MEM8(sp+32);
    MEM8(p+96)=MEM8(sp+36);
    MEM16(p+94)=MEM16(sp+40);
    MEM8(p+97)=MEM8(sp+44);
    uint32_t pos=MEM32(sp+12);
    for (unsigned i=0;i<12;i+=4) MEM32(p+24+i)=actor_word(pos+i);
    MEM32(p+56)=MEM32(sp+16);
    MEM32(p+52)=MEM32(sp+8);
    uint32_t spec=MEM32(sp+4);
    uint32_t acceleration=actor_half(pc_shot_field(spec,PC_SHOT_ACCELERATION));
    uint32_t rate=actor_i16(pc_shot_field(spec,PC_SHOT_PREDICTION_RATE));
    MEM16(p+88)=rate;
    MEM32(p+60)=fc_shot_initial_speed(rate,acceleration);
    MEM16(p+90)=acceleration;
    g_edi=acceleration?rate<<1:actor_lo(g_edi,rate);
    MEM32(p+72)=source;
    MEM16(p+42)=actor_half(spec);
    MEM32(p+76)=actor_i16(pc_shot_field(spec,PC_SHOT_REACH))<<4;
    MEM32(p+80)=actor_byte(pc_shot_field(spec,PC_SHOT_CHANNEL));
    MEM8(p+92)=actor_byte(pc_shot_field(spec,PC_SHOT_BANDS));
    MEM32(p+68)=g_esi=MEM32(sp+24);
    MEM32(p+64)=g_ecx=g_esi!=0;
    uint32_t value=actor_i16(pc_shot_field(spec,PC_SHOT_SPREAD));
    g_eax=p;
    MEM32(p+84)=g_edx=value<<4;
    player_shift(g_edx,(value>>28)&1);
    field_publish(sp,108,0x44d17d);
}

void fc_guest_splitrequest(void) {
    uint32_t sp=g_esp,p=sp-92;
    MEM32(p-4)=g_ebx;
    MEM32(p-8)=g_esi;
    MEM32(p-12)=g_edi;
    uint32_t source=MEM32(sp+20);
    field_request(p,source,FC_CLASS_SPLIT,MEM32(sp+32));
    MEM8(p+90)=MEM8(sp+36);
    MEM8(p+89)=MEM8(sp+4);
    uint32_t spec=MEM32(sp+8);
    MEM16(p+42)=actor_half(spec);
    uint32_t model=actor_word(MEM32(sp+12));
    MEM32(p+72)=actor_i16(pc_shot_field(spec,PC_SHOT_SPREAD))<<4;
    MEM32(p+68)=actor_i16(pc_shot_field(spec,PC_SHOT_REACH))<<4;
    MEM32(p+52)=actor_word(model);
    MEM32(p+84)=source;
    MEM32(p+76)=actor_byte(pc_shot_field(spec,PC_SHOT_CHANNEL));
    MEM8(p+88)=actor_byte(pc_shot_field(spec,PC_SHOT_BANDS));
    MEM32(p+80)=g_ebx=MEM32(sp+24);

    uint32_t points=actor_word(actor_word(model)+52);
    uint32_t position=MEM32(sp+16);
    uint32_t height=actor_word(position+4);
    height+=actor_i16(points+20)<<4;
    actor_store(position+4,height);
    MEM32(p+24)=actor_word(position);
    uint32_t speed=actor_i16(pc_shot_field(spec,PC_SHOT_PREDICTION_RATE));
    MEM32(p+28)=g_edi=actor_word(position+4);
    MEM32(p+32)=g_esi=actor_word(position+8);
    MEM32(p-16)=MEM32(p+68);
    MEM32(p-20)=g_ecx=MEM32(sp+28);
    MEM32(p-24)=position;
    MEM32(p-28)=g_edx=p+56;
    MEM32(p-32)=g_eax=speed<<4;
    player_shift(g_eax,(speed>>28)&1);
    actor_call(0x44d570,FC_ENTRY(fc_guest_higharc),p-36,5);
    g_ecx=p;
    field_publish(sp,92,0x44d57d);
}

void fc_guest_minerequest(void) {
    uint32_t sp=g_esp,p=sp-96;
    MEM32(p-4)=g_ebx;
    MEM32(p-8)=g_ebp;
    MEM32(p-12)=g_esi;
    MEM32(p-16)=g_edi;
    g_edi=MEM32(sp+16);
    g_ebx=0;
    field_request(p,g_edi,FC_CLASS_MINE,MEM32(sp+28));
    g_esi=MEM32(sp+4);
    MEM32(p+72)=actor_i16(pc_shot_field(g_esi,PC_SHOT_SPREAD))<<4;
    MEM16(p+42)=actor_half(g_esi);
    MEM32(p+68)=actor_i16(pc_shot_field(g_esi,PC_SHOT_REACH))<<4;
    uint32_t input=MEM32(sp+8);
    uint32_t model=actor_word(input);
    g_eax=actor_al(input,actor_byte(pc_shot_field(g_esi,PC_SHOT_CHANNEL)));
    g_ebp=actor_i16(pc_shot_field(g_esi,PC_SHOT_MINE_LIFETIME));
    MEM32(p+52)=g_edx=actor_word(model);
    g_edx=actor_al(g_edx,actor_byte(pc_shot_field(g_esi,PC_SHOT_BANDS)));
    MEM8(p+88)=g_edx;
    MEM32(p+76)=g_ecx=g_eax&255;
    MEM8(p+49)=g_eax;
    MEM16(p+90)=0;
    player_flags(FK_TEST,g_eax,255,0);
    actor_call(0x44d8a0,FC_ENTRY(fc_guest_rng_draw_primary),p-20,0);
    MEM32(p+84)=g_edi;
    MEM32(p+80)=fc_mine_initial_countdown(g_eax,g_ebp);

    uint32_t position=MEM32(sp+12);
    MEM32(p+24)=g_ecx=actor_word(position);
    g_ecx=actor_al(g_ecx,MEM8(sp+24));
    MEM32(p+28)=g_edx=actor_word(position+4);
    MEM32(p+32)=g_eax=actor_word(position+8);
    uint32_t use_vector=g_ecx&255;
    uint32_t speed=use_vector?0:actor_word(g_edi+132);
    if (speed) {
        g_edi+=120;
        player_shift(speed<<8,(speed>>24)&1);
        MEM32(p+56)=actor_word(g_edi);
        MEM32(p+60)=actor_word(g_edi+4);
        MEM32(p+64)=g_ecx=actor_word(g_edi+8);
        g_edx=p+56;
        g_eax=speed<<8;
    } else {
        uint32_t velocity=MEM32(sp+20);
        player_flags(FK_NARROW(FK_CMP,24),g_ecx<<24,0,0);
        MEM32(p+56)=actor_word(velocity);
        MEM32(p+60)=g_edx=actor_word(velocity+4);
        MEM32(p+64)=g_eax=actor_word(velocity+8);
        if (!use_vector) {
            g_edx=actor_i16(g_esi+6);
            g_ecx=p+56;
        }
    }
    if (!use_vector) {
        MEM32(p-20)=p+56;
        MEM32(p-24)=speed?g_eax:g_edx;
        actor_call(0x44d936,FC_ENTRY(fc_guest_scale_xyz),p-28,2);
    }
    g_eax=p;
    field_publish(sp,96,0x44d943);
}

#include "math/native_integer.h"

#define FIELD_INVOKE(...) FC_FRAME_INVOKE(actor_call,__VA_ARGS__)
enum FieldBody { FIELD_SHELL, FIELD_MINE };
enum {
    SHELL_LOCALS=12, SHELL_FRAME=SHELL_LOCALS+16,
    MINE_LOCALS=28, MINE_FRAME=MINE_LOCALS+16
};

/* The coarse advance takes a 16.16 time factor. Preserve the partial
   multiply and last shift carry seen by the child in each caller. */
static void field_advance(uint32_t frame,enum FieldBody body,uint32_t elapsed,
                          uint32_t position,uint32_t velocity,uint32_t out) {
    uint32_t partial=elapsed*(FC_FIELD_STEP/8);
    if (body==FIELD_SHELL) g_eax=partial;
    else g_edx=partial;
    uint32_t half=elapsed*(FC_FIELD_STEP/2);
    g_ecx=half<<1;
    player_shift(g_ecx,half>>31);
    FIELD_INVOKE(frame,body==FIELD_SHELL?0x423ec8:0x424708,FC_ENTRY(fc_guest_advance_coarse),
                 position,velocity,g_ecx,out);
}

/* Both entries publish speed from the unnormalized copy. The source
   can overlap the output. Read Z only after writing X. The shell saves
   its actor and direction in EBX/EDI, the mine in ESI/EBP. */
static void field_direction(uint32_t frame,enum FieldBody body,uint32_t velocity) {
    int mine=body==FIELD_MINE;
    g_ecx=actor_word(velocity);
    g_edx=actor_word(velocity+4);
    g_eax=(mine?g_esi:g_ebx)+PC_MOTION_DIRECTION;
    if (mine) g_ebp=g_eax;
    else g_edi=g_eax;
    actor_store(g_eax,g_ecx);
    g_ecx=actor_word(velocity+8);
    actor_store(g_eax+4,g_edx);
    actor_store(g_eax+8,g_ecx);
    FIELD_INVOKE(frame,mine?0x424622:0x423f23,FC_ENTRY(fc_guest_length),g_eax);
    g_ecx=g_eax;
    g_eax=g_ecx>>31;
    g_edx=fc_field_tick(g_ecx,1);
    player_add(g_edx-g_eax,g_eax);
    actor_store((mine?g_esi:g_ebx)+PC_MOTION_SPEED,g_edx);
    FIELD_INVOKE(frame,mine?0x424644:0x423f45,FC_ENTRY(fc_guest_normalize),mine?g_ebp:g_edi);
}

typedef struct { uint32_t sp,child; } SplitFrame;

/* Restore only the allocator's link and identity. The forward word
   copy deliberately observes earlier stores if the records overlap. */
static int field_clone(void *context) {
    SplitFrame *f=context;
    FIELD_INVOKE(f->sp-SHELL_FRAME,0x423f76,FC_ENTRY(fc_guest_allocactor),PC_SPLIT_BYTES);
    uint32_t child=f->child=g_ebp=g_eax;
    if (!child) return 0;
    player_test(child);
    uint32_t identity=actor_word(child+PC_ACTOR_ID);
    uint32_t link=actor_word(child+PC_ACTOR_NEXT);
    for (unsigned k=0;k<PC_SPLIT_BYTES;k+=4)
        actor_store(child+k,actor_word(g_ebx+k));
    actor_store(child+PC_ACTOR_ID,g_eax=identity);
    actor_store(child+PC_ACTOR_NEXT,g_edx=link);
    actor_store8(child+PC_SPLIT_SUBTYPE,FC_SPLIT_CHILD);
    actor_store8(child+PC_ACTOR_CHANNEL_HANDLE,UINT8_MAX);
    g_ecx=0;
    g_esi=g_ebx+PC_SPLIT_BYTES;
    g_edi=child+PC_SPLIT_BYTES;
    return 1;
}

static void field_scatter(void *context,enum FcFieldAxis axis) {
    SplitFrame *f=context;
    uint32_t child=f->child,sp=f->sp;
    static const uint32_t site[]={0x423faa,0x423fe2,0x424000};
    actor_call(site[axis],FC_ENTRY(fc_guest_rng_draw_primary),sp-SHELL_FRAME-4,0);
    if (axis==FC_FIELD_Y) {
        g_edi=MEM32(sp+8);
        g_edx=actor_word(child+PC_FIELD_VY);
        g_eax=fc_split_drop(g_edi,g_eax);
        player_sub(g_edx,g_eax);
        g_edx-=g_eax;
        actor_store(child+PC_FIELD_VY,g_edx);
        return;
    }
    if (axis==FC_FIELD_X) g_esi=MEM32(sp+4);
    FcSplitSide side=fc_split_side(axis,g_esi,g_eax);
    g_eax=side.sample;
    if (axis==FC_FIELD_X) g_edi=actor_word(child+PC_FIELD_VX);
    g_ecx=side.center;
    g_edx=side.delta;
    if (axis==FC_FIELD_X) {
        player_add(g_edi,g_edx);
        g_edi+=g_edx;
        actor_store(child+PC_FIELD_VX,g_edi);
    } else {
        g_esi=actor_word(child+PC_FIELD_VZ)+g_edx;
        actor_store(child+PC_FIELD_VZ,g_esi);
    }
}

/* The effect belongs to the parent. Fetch it after the Z store and
   preserve the high bytes of the last random sample in the argument. */
static void field_child_effect(void *context) {
    SplitFrame *f=context;
    uint32_t effect=actor_byte(g_ebx+PC_SPLIT_EFFECT);
    g_eax=actor_al(g_eax,effect);
    if (effect) {
        fc_frame_test_value8(effect);
        FIELD_INVOKE(f->sp-SHELL_FRAME,0x424046,FC_ENTRY(fc_guest_effectrequest),f->child,g_eax,0,1,0);
    }
}

static void field_next_child(void *context) {
    SplitFrame *f=context;
    g_eax=MEM32(f->sp+8)+FC_SPLIT_BAND;
    g_esi=MEM32(f->sp+4)+1;
    MEM32(f->sp+4)=g_esi;
    MEM32(f->sp+8)=g_eax;
    player_sub(g_eax,FC_SPLIT_ATTEMPTS*FC_SPLIT_BAND);
}

static void field_split(uint32_t sp) {
    /* Actor and elapsed argument slots become the lane and drop band.
       Do not derive either from the attempt count after a callback. */
    MEM32(sp+4)=0;
    MEM32(sp+8)=0;
    player_test(g_eax=0);
    SplitFrame frame={sp,0};
    const FcSplitBurst burst={&frame,field_clone,field_scatter,field_child_effect,field_next_child};
    fc_split_children(&burst);
}

void fc_guest_childspawn(void) {
    uint32_t sp=g_esp;
    actor_save(sp-SHELL_LOCALS);
    g_ebx=MEM32(sp+4);
    uint32_t source=actor_word(g_ebx+PC_SPLIT_SOURCE);
    if (source) {
        uint32_t identity=actor_word(source+PC_ACTOR_ID);
        if (identity!=actor_word(g_ebx+PC_SPLIT_SOURCE_ID))
            actor_store(g_ebx+PC_SPLIT_SOURCE,0);
    }
    uint32_t gravity=actor_word(g_ebx+PC_SPLIT_GRAVITY);
    g_edi=MEM32(sp+8);
    uint32_t vertical=actor_word(g_ebx+PC_FIELD_VY);
    FcSplitFall fall=fc_split_fall(vertical,gravity,g_edi);
    actor_store(g_ebx+PC_FIELD_VY,fall.vertical);
    MEM8(sp+4)=fall.crossed;

    /* Stage the proposed position on the stack. A blocked crossing
       marks the shell but still publishes direction and tests for a split. */
    g_edx=sp-12;
    g_esi=g_ebx+PC_FIELD_VX;
    g_ebp=g_ebx+PC_ACTOR_X;
    field_advance(sp-SHELL_FRAME,FIELD_SHELL,g_edi,g_ebp,g_esi,g_edx);
    g_edx=sp-12;
    FIELD_INVOKE(sp-SHELL_FRAME,0x423edc,FC_ENTRY(fc_guest_gridwalk),g_ebp,g_edx,0,0,1);
    if (g_eax) {
        uint32_t state=actor_byte(g_ebx+PC_FIELD_HIT_FLAGS)|FC_SPLIT_HIT;
        actor_store16(g_ebx+PC_ACTOR_HEALTH,UINT16_MAX);
        actor_store8(g_ebx+PC_FIELD_HIT_FLAGS,state);
        fc_frame_test_value8(state);
    } else {
        player_test(0);
        for (unsigned i=0;i<12;i+=4) actor_store(g_ebp+i,MEM32(sp-12+i));
    }
    field_direction(sp-SHELL_FRAME,FIELD_SHELL,g_esi);
    uint8_t subtype=actor_byte(g_ebx+PC_SPLIT_SUBTYPE);
    g_eax=actor_al(g_eax,subtype);
    if (subtype==FC_SPLIT_PARENT) {
        uint8_t crossed=MEM8(sp+4);
        g_eax=actor_al(g_eax,crossed);
        if (crossed) field_split(sp);
    }
    fc_frame_restore(sp-SHELL_LOCALS);
    player_add(sp-SHELL_LOCALS,SHELL_LOCALS);
    g_esp=sp+4;
}

/* Link the common actor header, then attach the model to its own
 * storage. Split and mine requests carry an inline position. */
static void field_bind(uint32_t sp,unsigned kind,uint32_t link,uint32_t model) {
    unsigned depth=kind==FC_CLASS_SPLIT?12:16;
    MEM32(sp-4)=g_ebx;
    if (depth==16) MEM32(sp-8)=g_ebp;
    MEM32(sp-depth+4)=g_esi;
    MEM32(sp-depth)=g_edi;
    g_esi=MEM32(sp+4);
    g_edi=MEM32(sp+8);
    uint32_t base=sp-depth;
    MEM32(base-4)=g_eax=MEM32(sp+12);
    MEM32(base-8)=g_edi;
    MEM32(base-12)=g_esi;
    MEM32(base-16)=2;
    actor_call(link,FC_ENTRY(fc_guest_common_actor_method),base-20,4);
    g_edi=actor_word(g_edi+8);
    if (kind==FC_CLASS_MINE) {
        player_test(g_ebx=0);
        g_ebp=g_esi+PC_ACTOR_MODEL;
    } else g_ebx=g_esi+PC_ACTOR_MODEL;
    if (kind==FC_CLASS_SHOT) {
        g_ecx=actor_word(g_edi+36);
        MEM32(base-8)=g_ecx;
    } else {
        actor_store8(g_esi+PC_ACTOR_BANDS,actor_byte(g_edi+72));
        actor_store(g_esi+PC_ACTOR_X,actor_word(g_edi+8));
        g_ecx=actor_word(g_edi+12);
        actor_store(g_esi+PC_ACTOR_Y,g_ecx);
        g_edx=actor_word(g_edi+16);
        actor_store(g_esi+PC_ACTOR_Z,g_edx);
        MEM32(base-8)=g_eax=actor_word(g_edi+36);
    }
    MEM32(base-4)=0;
    MEM32(base-12)=g_esi+PC_ACTOR_MODEL;
    actor_call(model,FC_ENTRY(fc_guest_framepose),base-16,3);
}

static void field_model(uint32_t sp,unsigned kind,uint32_t site) {
    unsigned depth=kind==FC_CLASS_SPLIT?12:16;
    uint32_t base=sp-depth;
    uint32_t pose=actor_i16(g_esi+PC_ACTOR_MODEL+PC_SHAPE_FRAME);
    if (kind==FC_CLASS_SPLIT) {
        g_ecx=(g_ecx&~8192u)|0x840002;
        actor_store(g_esi+PC_ACTOR_FLAGS,g_ecx);
    }
    uint32_t instance=actor_word(g_esi+PC_ACTOR_MODEL);
    uint32_t bounds=actor_word(instance+PC_FLIGHT_MODEL_BOUNDS);
    MEM32(base-4)=g_esi+PC_ACTOR_BOUND_CENTER;
    MEM32(base-8)=pose*PC_FLIGHT_BOUND_STRIDE+bounds+PC_FLIGHT_BOUND_POINT;
    MEM32(base-12)=g_esi+PC_ACTOR_BASIS;
    if (kind==FC_CLASS_SPLIT) {
        g_ecx=instance;
        g_edx=bounds;
        g_eax=MEM32(base-8);
        player_add(g_esi,PC_ACTOR_BASIS);
        g_esi+=PC_ACTOR_BASIS;
    } else {
        g_eax=instance;
        g_ecx=bounds;
        g_edx=MEM32(base-8);
        player_shift(pose<<4,(pose>>28)&1);
    }
    actor_call(site,FC_ENTRY(fc_guest_model_point),base-16,3);
    g_edi=MEM32(base);
    g_esi=MEM32(base+4);
    if (depth==16) g_ebp=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

static void field_owner(uint32_t actor,uint32_t owner) {
    if (!owner) return;
    uint32_t identity=actor_word(owner+PC_ACTOR_ID);
    actor_store(actor+PC_IMPACT_SOURCE_ID,identity);
    if ((int32_t)identity<=0) actor_store(actor+PC_IMPACT_SOURCE,0);
}

static void field_origin(uint32_t actor,uint32_t draw) {
    /* Range uses a quantized origin. Collision and the first motion
       step each keep a full-precision copy of the position. */
    uint32_t x=actor_word(actor+PC_ACTOR_X);
    actor_store16(actor+PC_FLIGHT_SPIN,draw&4095);
    uint32_t height=actor_word(actor+PC_ACTOR_Y);
    actor_store16(actor+PC_FLIGHT_SPAWN_X,x>>8);
    uint32_t depth=actor_word(actor+PC_ACTOR_Z);
    actor_store16(actor+PC_FLIGHT_SPAWN_Z,depth>>8);
    actor_store16(actor+PC_FLIGHT_SPAWN_Y,height>>8);
    for (unsigned j=0;j<12;j+=4)
        actor_store(actor+PC_FLIGHT_PREVIOUS+j,actor_word(actor+PC_ACTOR_X+j));
    actor_store(actor+PC_ACTOR_BOUND_CENTER,actor_word(actor+PC_ACTOR_X));
    uint32_t y=actor_word(actor+PC_ACTOR_Y);
    uint32_t z=actor_word(actor+PC_ACTOR_Z);
    actor_store(actor+PC_ACTOR_BOUND_CENTER+4,y);
    actor_store(actor+PC_ACTOR_BOUND_CENTER+8,z);
}

void fc_guest_shotsetup(void) {
    uint32_t sp=g_esp;
    field_bind(sp,FC_CLASS_SHOT,0x422fa5,0x422fba);
    uint32_t obj=g_esi,info=g_edi;
    actor_store8(obj+PC_FLIGHT_SUBTYPE,actor_byte(info+77));
    actor_store8(obj+PC_FLIGHT_SELECTOR,actor_byte(info+80));
    g_ecx=actor_lo(g_ecx,actor_half(info+78));
    actor_store16(obj+PC_FLIGHT_OPERAND,g_ecx);
    actor_store8(obj+PC_ACTOR_BANDS,actor_byte(info+76));
    g_edx=actor_word(obj+PC_ACTOR_FLAGS)|0x40000;
    actor_store(obj+PC_ACTOR_FLAGS,g_edx);
    g_eax=actor_word(g_ebx);
    if (g_eax) g_eax=actor_word(g_eax+16);
    player_test(g_eax);
    if (g_eax) {
        MEM32(sp-20)=0;
        MEM32(sp-24)=1;
        MEM32(sp-28)=g_ecx=obj+PC_FLIGHT_ANIM;
        MEM32(sp-32)=g_eax;
        actor_call(0x42300a,FC_ENTRY(fc_guest_clip_initialize),sp-36,4);
    }
    g_edx=actor_word(info+48);
    actor_store(obj+PC_FLIGHT_MODE,g_edx);
    g_eax=actor_al(g_eax,actor_byte(info+81));
    actor_store8(obj+PC_FLIGHT_CHILD_EFFECT,g_eax);
    actor_call(0x423021,FC_ENTRY(fc_guest_rng_draw_primary),sp-20,0);
    field_origin(obj,g_eax);

    actor_store(obj+PC_FLIGHT_SPEED,actor_word(info+44));
    uint32_t rate=actor_half(info+72);
    uint32_t type=actor_byte(obj+PC_FLIGHT_SUBTYPE);
    actor_store16(obj+PC_FLIGHT_NOMINAL,rate);
    actor_store16(obj+PC_FLIGHT_ACCELERATION,actor_half(info+74));
    actor_store(obj+PC_FLIGHT_BANK,0);
    actor_store(obj+PC_FLIGHT_BANK+4,65536);
    actor_store(obj+PC_FLIGHT_BANK+8,0);
    if (type==FC_PROJECTILE_FIELD) actor_store16(obj+PC_ACTOR_HEALTH,2*actor_half(info+26));
    actor_store16(obj+PC_ACTOR_CONTACT_DAMAGE,actor_half(info+26));
    actor_store8(obj+PC_ACTOR_CHANNEL,actor_byte(info+64));
    uint32_t target=actor_word(info+52);
    actor_store(obj+PC_FLIGHT_TARGET,target);
    actor_store(obj+PC_FLIGHT_OPTIONS,actor_word(info+84));
    if (target) {
        uint32_t id=actor_word(target+PC_ACTOR_ID);
        actor_store(obj+PC_FLIGHT_TARGET_ID,id);
        if ((int32_t)id<=0) actor_store(obj+PC_FLIGHT_TARGET,0);
    }
    if (actor_word(obj+PC_FLIGHT_TARGET) && type==19 && actor_word(obj+PC_FLIGHT_MODE)==FC_GUIDANCE_TRACK)
        actor_store(obj+PC_FLIGHT_MODE,FC_GUIDANCE_RISE);
    uint32_t owner=actor_word(info+56);
    actor_store(obj+PC_FLIGHT_SOURCE,owner);
    field_owner(obj,owner);
    actor_store16(obj+PC_FLIGHT_RANGE,actor_word(info+60)>>8);
    uint32_t vector=actor_word(info+40);
    g_eax=obj+PC_FLIGHT_DIRECTION;
    actor_store(g_eax,actor_word(vector));
    g_ebp=actor_word(vector+4);
    actor_store(g_eax+4,g_ebp);
    actor_store(g_eax+8,actor_word(vector+8));
    g_ecx=(actor_word(obj+PC_ACTOR_FLAGS)&~8192u)|0x800002;
    uint32_t blast=actor_word(info+68);
    g_edx=fc_shift_signed(blast,8);
    player_shift(g_edx,(blast>>7)&1);
    actor_store16(obj+PC_FLIGHT_BLAST,g_edx);
    actor_store16(obj+PC_FLIGHT_TIMER,FC_FLIGHT_GUIDANCE_TICKS);
    actor_store(obj+PC_ACTOR_FLAGS,g_ecx);
    MEM32(sp-20)=g_edi=obj+44;
    MEM32(sp-24)=g_eax;
    actor_call(0x42319b,FC_ENTRY(fc_guest_forward),sp-28,2);
    field_model(sp,FC_CLASS_SHOT,0x4231b9);
}

void fc_guest_splitsetup(void) {
    uint32_t sp=g_esp;
    field_bind(sp,FC_CLASS_SPLIT,0x423c54,0x423c85);
    uint32_t obj=g_esi,info=g_edi;
    actor_store8(obj+PC_SPLIT_EFFECT,actor_byte(info+74));
    uint32_t type=actor_byte(info+73);
    actor_store8(obj+PC_SPLIT_SUBTYPE,type);
    if (type==FC_SPLIT_PARENT) actor_store(obj+PC_ACTOR_FLAGS,actor_word(obj+PC_ACTOR_FLAGS)|0x200000);
    actor_store16(obj+PC_ACTOR_HEALTH,actor_half(info+24));
    g_edi+=40;
    actor_store16(obj+PC_ACTOR_CONTACT_DAMAGE,actor_half(info+26));
    actor_store(obj+PC_SPLIT_GRAVITY,actor_word(info+52));
    actor_store(obj+176,actor_word(info+56));
    actor_store8(obj+PC_ACTOR_CHANNEL,actor_byte(info+60));
    actor_store(obj+PC_SPLIT_TARGET,actor_word(info+64));
    uint32_t source=actor_word(info+68);
    actor_store(obj+PC_SPLIT_SOURCE,source);
    actor_store(obj+PC_SPLIT_SOURCE_ID,actor_word(source+PC_ACTOR_ID));
    for (unsigned i=0;i<12;i+=4) actor_store(obj+PC_SPLIT_SOURCE_CENTER+i,actor_word(source+PC_ACTOR_BOUND_CENTER+i));
    actor_store(obj+PC_FIELD_VX,actor_word(info+40));
    actor_store(obj+PC_FIELD_VY,actor_word(info+44));
    uint32_t target=actor_word(obj+PC_SPLIT_TARGET);
    actor_store(obj+PC_FIELD_VZ,actor_word(info+48));
    actor_store(obj+PC_SPLIT_TARGET_ID,target?actor_word(target+PC_ACTOR_ID):0);
    g_ecx=actor_word(obj+PC_ACTOR_FLAGS);
    field_model(sp,FC_CLASS_SPLIT,0x423d6a);
}

void fc_guest_minesetup(void) {
    uint32_t sp=g_esp;
    field_bind(sp,FC_CLASS_MINE,0x424225,0x424257);
    uint32_t obj=g_esi,info=g_edi;
    actor_store16(obj+PC_ACTOR_HEALTH,actor_half(info+24));
    actor_store16(obj+PC_ACTOR_CONTACT_DAMAGE,actor_half(info+26));
    /* Copy gravity, blast radius, the intervening word and the initial
       countdown in order. The proximity scan radius is separate. */
    for (unsigned i=0;i<16;i+=4) actor_store(obj+PC_MINE_GRAVITY+i,actor_word(info+52+i));
    uint32_t owner=actor_word(info+68);
    actor_store(obj+PC_MINE_OWNER,owner);
    actor_store8(obj+PC_ACTOR_CHANNEL,actor_byte(info+33));
    actor_store16(obj+PC_MINE_RADIUS,actor_half(info+74));
    field_owner(obj,owner);
    uint32_t flags=actor_word(obj+PC_ACTOR_FLAGS);
    actor_store8(obj+PC_MINE_STATE,0);
    actor_store(obj+PC_ACTOR_FLAGS,(flags&~8192u)|0x840002);
    for (unsigned i=0;i<12;i+=4) actor_store(obj+PC_FIELD_VX+i,actor_word(info+40+i));
    g_edi=obj+PC_MOTION_DIRECTION;
    g_edx=g_edi;
    for (unsigned i=0;i<8;i+=4) {
        g_ecx=actor_word(info+40+i);
        actor_store(g_edi+i,g_ecx);
    }
    actor_store(g_edi+8,actor_word(info+48));
    g_eax=actor_word(g_edi);
    uint32_t axis=g_eax;
    if (!axis) axis=actor_word(obj+PC_MOTION_DIRECTION+4);
    if (!axis) axis=actor_word(obj+PC_MOTION_DIRECTION+8);
    player_sub(axis,0);
    if (axis) {
        MEM32(sp-20)=g_edi;
        actor_call(0x42432b,FC_ENTRY(fc_guest_normalize),sp-24,1);
    } else actor_store(obj+PC_MOTION_DIRECTION+8,65536);
    MEM32(sp-20)=g_ebx=obj+PC_ACTOR_BASIS;
    MEM32(sp-24)=g_edi;
    actor_call(0x424338,FC_ENTRY(fc_guest_forward),sp-28,2);
    field_model(sp,FC_CLASS_MINE,0x424357);
}

static void mine_return(uint32_t sp) {
    fc_frame_restore(sp-MINE_LOCALS);
    player_add(sp-MINE_LOCALS,MINE_LOCALS);
    g_esp=sp+4;
}

/* EBX holds the comparison baseline. An ordinary entry sets it to
   zero. An interior entry inherits it from its saved PC frame. */
static void mine_expire(uint32_t sp) {
    g_ecx=MEM32(sp+8);
    uint32_t remaining=actor_word(g_esi+PC_MINE_REMAINING);
    FcMineTimer timer=fc_mine_countdown(remaining,g_ecx,g_ebx);
    g_eax=g_edx=timer.remaining;
    actor_store(g_esi+PC_MINE_REMAINING,g_edx);
    if (timer.expired) actor_store16(g_esi+PC_ACTOR_HEALTH,UINT16_MAX);
    mine_return(sp);
}

static void mine_direction(uint32_t sp) {
    field_direction(sp-MINE_FRAME,FIELD_MINE,g_edi);
    mine_expire(sp);
}

static void mine_integrate(uint32_t sp) {
    g_edi=g_esi+PC_FIELD_VX;
    for (unsigned j=0;j<12;j+=4)
        actor_store(g_esi+PC_MINE_PREVIOUS+j,actor_word(g_esi+PC_ACTOR_X+j));
    g_eax=g_esi+PC_ACTOR_X;
    field_advance(sp-MINE_FRAME,FIELD_MINE,g_ebp,g_eax,g_edi,g_eax);

    /* Unlike the shell's full return word, the mine uses only the low
       byte. On impact snap to the hit point and skip direction and age. */
    g_edx=sp-12;
    g_ebp=g_esi+PC_ACTOR_X;
    g_eax=g_esi+PC_MINE_PREVIOUS;
    FIELD_INVOKE(sp-MINE_FRAME,0x424722,FC_ENTRY(fc_guest_gridwalk),g_eax,g_ebp,g_edx,g_ebx,g_ebx);
    fc_frame_cmp8(g_eax,g_ebx);
    if ((uint8_t)g_eax==(uint8_t)g_ebx) {
        mine_direction(sp);
        return;
    }
    g_eax=MEM32(sp-12);
    g_ecx=MEM32(sp-8);
    g_edx=MEM32(sp-4);
    actor_store(g_ebp,g_eax);
    actor_store16(g_esi+PC_ACTOR_HEALTH,UINT16_MAX);
    actor_store(g_ebp+4,g_ecx);
    actor_store(g_ebp+8,g_edx);
    mine_return(sp);
}

/* 0042460c resumes with EDI pointing to the velocity to publish.
   004246d5 resumes with elapsed ticks in EBP before the position copy.
   Neither repeats the sensor scan, rotation or floor handling. */
void fc_guest_resume_mineupdate_0(void) { mine_direction(g_esp+MINE_FRAME); }
void fc_guest_resume_mineupdate_1(void) { mine_integrate(g_esp+MINE_FRAME); }

static void mine_trigger(uint32_t sp) {
    FcMineTrigger trigger=fc_mine_trigger(actor_byte(g_esi+PC_MINE_STATE));
    g_edx=actor_al(g_edx,trigger.state);
    fc_frame_test_value8(trigger.state);
    actor_store(g_esi+PC_MINE_REMAINING,trigger.remaining);
    actor_store8(g_esi+PC_MINE_STATE,trigger.state);
    actor_store16(g_esi+PC_MINE_RADIUS,0);
    actor_store(g_esi+PC_FIELD_VX,0);
    actor_store(g_esi+PC_FIELD_VY,trigger.vertical);
    actor_store(g_esi+PC_FIELD_VZ,0);
    actor_store(g_esi+PC_MINE_GRAVITY,trigger.gravity);
    actor_store8(g_esi+PC_MINE_ANGLE,0);
    FIELD_INVOKE(sp-MINE_FRAME,0x424505,FC_ENTRY(fc_guest_triggerstart),g_esi);
}

/* Keep failed gates lazy. A distant actor never supplies a radius. */
static void mine_nearby(uint32_t sp) {
    uint32_t candidate=g_edi,mine=g_esi;
    if ((int32_t)actor_word(candidate+PC_ACTOR_ID)<=0 ||
        actor_byte(candidate+PC_ACTOR_CLASS)==FC_MINE_LINKED_MODEL) return;
    uint8_t owner_team=MEM8(sp+4);
    g_ecx=actor_al(g_ecx,owner_team);
    uint8_t team=actor_byte(candidate+PC_ACTOR_TEAM);
    g_eax=actor_al(g_eax,team);
    if (team==owner_team || (actor_byte(candidate+PC_ACTOR_FLAGS)&FC_MINE_SKIP_CONTACT)) return;

    uint32_t center=candidate+PC_ACTOR_BOUND_CENTER;
    uint32_t x=actor_word(center);
    x-=actor_word(mine+PC_ACTOR_X);
    uint32_t z=actor_word(center+8);
    z-=actor_word(mine+PC_ACTOR_Z);
    uint32_t height=actor_word(mine+PC_ACTOR_Y);
    uint32_t y=actor_word(center+4)-height;
    g_eax=x;
    g_edx=z;
    g_ecx=y;
    const uint32_t delta[]={x,y,z};
    for (unsigned i=0;i<3;i++) {
        g_ebp=fc_magnitude32(delta[i]);
        if (!fc_field_small(delta[i],FC_MINE_AXIS_LIMIT)) return;
    }
    g_ebp=MEM32(sp-16);
    uint32_t diameter=MEM32(sp-20);
    uint32_t other=actor_i16(candidate+PC_FIELD_RADIUS);
    FcFieldRange range=fc_field_range(x,y,z,diameter,g_ebp,other);
    g_eax=range.xy;
    g_ecx=range.distance;
    g_edx=range.z;
    g_edi=range.limit;
    if (range.inside) mine_trigger(sp);
}

static void mine_scan(uint32_t sp) {
    g_eax=actor_word(g_esi+PC_MINE_OWNER);
    if (g_eax) {
        g_eax=actor_word(g_eax+PC_ACTOR_ID);
        g_ecx=actor_word(g_esi+PC_MINE_OWNER_ID);
        if (g_eax!=g_ecx) actor_store(g_esi+PC_MINE_OWNER,0);
    }
    g_eax=actor_lo(g_eax,actor_half(g_esi+PC_MINE_RADIUS));
    if (!(uint16_t)g_eax) return;

    /* Radius and team are retained for this pass even when a trigger
       clears the live radius. The active count is fresh after each visit. */
    FcMineSensor sensor=fc_mine_sensor((int16_t)g_eax);
    MEM32(sp-16)=sensor.square;
    MEM32(sp-20)=g_ecx=sensor.diameter;
    uint32_t owner=actor_word(g_esi+PC_MINE_OWNER);
    if (owner) {
        g_edx=actor_al(g_edx,actor_byte(owner+PC_ACTOR_TEAM));
        MEM8(sp+4)=g_edx;
    } else MEM8(sp+4)=FC_MINE_NO_TEAM;
    g_eax=actor_word(PC_ACTIVE_COUNT);
    MEM32(sp-24)=0;
    if ((int32_t)g_eax<=0) return;
    MEM32(sp-28)=PC_ACTIVE_SLOTS;
    do {
        g_eax=MEM32(sp-28);
        g_edi=actor_word(g_eax);
        mine_nearby(sp);
        g_eax=MEM32(sp-24)+1;
        g_edx=MEM32(sp-28)+4;
        g_ecx=actor_word(PC_ACTIVE_COUNT);
        MEM32(sp-24)=g_eax;
        MEM32(sp-28)=g_edx;
    } while ((int32_t)g_eax<(int32_t)g_ecx);
}

static uint32_t mine_velocity(void *context,enum FcFieldAxis axis) {
    uint32_t mine=*(const uint32_t *)context;
    return actor_word(mine+PC_FIELD_VX+4*axis);
}

static int mine_floor(uint32_t height) {
    uint32_t mine=g_esi;
    FcMineLanding landing=fc_mine_landing(&mine,mine_velocity);
    if (landing.settle) {
        g_edi=mine+PC_FIELD_VX;
        actor_store(mine+PC_ACTOR_Y,height);
        uint32_t stopped=actor_byte(mine+PC_MINE_STATE)|FC_MINE_SETTLED;
        fc_frame_test_value8(stopped);
        actor_store(g_edi,0);
        actor_store(mine+PC_FIELD_VY,0);
        actor_store(mine+PC_FIELD_VZ,0);
        actor_store8(mine+PC_MINE_STATE,stopped);
        actor_store16(mine+PC_ACTOR_HEALTH,UINT16_MAX);
        return 1;
    }
    actor_store(mine+PC_ACTOR_Y,height);
    if (landing.vertical)
        actor_store(mine+PC_FIELD_VY,fc_field_bounce(landing.vertical,1));
    for (unsigned j=PC_FIELD_VX;j<=PC_FIELD_VZ;j+=8) {
        uint32_t speed=actor_word(mine+j);
        if (speed) actor_store(mine+j,fc_field_bounce(speed,0));
    }
    return 0;
}

static void mine_spin(uint32_t sp) {
    /* The angle wraps in one byte before conversion to 4096 units/turn. */
    uint8_t elapsed=MEM8(sp+8);
    uint8_t angle=elapsed+actor_byte(g_esi+PC_MINE_ANGLE);
    actor_store8(g_esi+PC_MINE_ANGLE,angle);
    g_ecx=g_esi+PC_ACTOR_BASIS;
    g_eax=(uint32_t)angle<<4;
    player_shift(g_eax,0);
    FIELD_INVOKE(sp-MINE_FRAME,0x424568,FC_ENTRY(fc_guest_worldbasis),g_eax,0,0,g_ecx);
}

void fc_guest_mineupdate(void) {
    uint32_t sp=g_esp;
    actor_save(sp-MINE_LOCALS);
    g_esi=MEM32(sp+4);
    g_ebx=0;
    mine_scan(sp);
    uint8_t state=actor_byte(g_esi+PC_MINE_STATE);
    enum FcMineMotion motion=fc_mine_motion(state);
    if (motion==FC_MINE_WAIT) {
        mine_expire(sp);
        return;
    }
    fc_frame_test8(state,FC_MINE_TRIGGERED);
    if (motion==FC_MINE_SPIN) mine_spin(sp);

    g_eax=g_esi+PC_ACTOR_X;
    FIELD_INVOKE(sp-MINE_FRAME,0x424577,FC_ENTRY(fc_guest_floorquery),g_eax,0,0,0);
    uint32_t floor=g_eax+actor_word(g_esi+PC_FIELD_CLEARANCE);
    if ((int32_t)actor_word(g_esi+PC_ACTOR_Y)>(int32_t)floor) {
        uint32_t gravity=actor_word(g_esi+PC_MINE_GRAVITY);
        g_ebp=MEM32(sp+8);
        uint32_t vertical=actor_word(g_esi+PC_FIELD_VY);
        actor_store(g_esi+PC_FIELD_VY,fc_mine_fall(vertical,gravity,g_ebp));
    } else {
        /* Newly settled mines publish the stopped direction and still
           age once. Already settled mines above go straight to expiry. */
        if (mine_floor(floor)) {
            mine_direction(sp);
            return;
        }
        g_ebp=MEM32(sp+8);
    }
    mine_integrate(sp);
}
#undef FIELD_INVOKE
