/* PC actor records and the call frames visible to animation, script,
   model and weapon services. The decisions and fixed math live in
   native_hinge. Keep field reads on their original sides of each call. */
#include "native_hinge.h"
#include "native_setupsvc.h"
#include "rewrite_actor_frame.h"
#include "rewrite_hinge_frame.h"

/* Start at the far endpoint. Each anchor component becomes visible
   before the next displacement is fetched. The caller's second argument
   doubles as scratch for the original Y displacement. */
static void deploy_reverse(uint32_t sp) {
    uint32_t dx=actor_word(g_eax);
    FcDeployAxis x=fc_deploy_from_far(actor_word(g_ebp),dx);
    uint32_t y_origin=actor_word(g_esi+PC_ACTOR_Y);
    actor_store(g_esi+PC_DEPLOY_ANCHOR,x.anchor);
    uint32_t dy=actor_word(g_esi+PC_MOTION_DIRECTION+4);
    MEM32(sp+8)=dy;
    uint32_t z_origin=actor_word(g_esi+PC_ACTOR_Z);
    FcDeployAxis y=fc_deploy_from_far(y_origin,dy);
    actor_store(g_esi+PC_DEPLOY_ANCHOR+4,y.anchor);
    FcDeployAxis z=fc_deploy_from_far(z_origin,actor_word(g_esi+PC_MOTION_DIRECTION+8));
    actor_store(g_esi+PC_DEPLOY_ANCHOR+8,z.anchor);

    actor_store(g_ebp,actor_word(g_esi+PC_DEPLOY_ANCHOR));
    uint32_t height=actor_word(g_esi+PC_DEPLOY_ANCHOR+4);
    actor_store(g_eax,x.travel);
    actor_store(g_ebp+4,height);
    actor_store(g_ebp+8,actor_word(g_esi+PC_DEPLOY_ANCHOR+8));
    actor_store(g_esi+PC_MOTION_DIRECTION+4,y.travel);
    actor_store(g_esi+PC_MOTION_DIRECTION+8,z.travel);
    player_test(0);
}

/* Yaw affects the basis only. The authored travel vector stays in world
   axes and is saved separately before the length lookup. */
static void deploy_path(uint32_t sp) {
    g_eax=g_esi+PC_MOTION_DIRECTION;
    actor_store(g_eax,fc_hinge_world(actor_i16(g_edi+PC_DEPLOY_DEF_X)));
    actor_store(g_eax+4,fc_hinge_world(actor_i16(g_edi+PC_DEPLOY_DEF_Y)));
    uint32_t flags=actor_byte(g_esi+PC_DEPLOY_FLAGS);
    actor_store(g_eax+8,fc_hinge_world(actor_i16(g_edi+PC_DEPLOY_DEF_Z)));
    fc_frame_test8(flags,FC_DEPLOY_START_FAR);
    if (flags&FC_DEPLOY_START_FAR) deploy_reverse(sp);
    else {
        for (unsigned j=0;j<12;j+=4)
            actor_store(g_esi+PC_DEPLOY_ANCHOR+j,actor_word(g_ebp+j));
    }
    g_ecx=g_esi+PC_DEPLOY_PATH;
    actor_store(g_esi+PC_DEPLOY_PROGRESS,0);
    actor_store(g_ecx,actor_word(g_eax));
    g_ebp=actor_word(g_eax+4);
    actor_store(g_ecx+4,g_ebp);
    g_edx=actor_word(g_eax+8);
    actor_store(g_ecx+8,g_edx);
    MEM32(sp-20)=g_eax;
    actor_call(0x41d490,FC_ENTRY(fc_guest_length),sp-24,1);
    actor_store(g_esi+PC_DEPLOY_LENGTH,g_eax);
}

static void deploy_timing(void) {
    uint32_t rate=fc_deploy_rate(actor_i16(g_edi+PC_DEPLOY_DEF_SPEED));
    actor_store(g_esi+PC_DEPLOY_RATE,rate);
    if (fc_deploy_needs_minimum(actor_half(g_edi+PC_DEPLOY_DEF_SPEED),rate))
        actor_store(g_esi+PC_DEPLOY_RATE,1);
    actor_store(g_esi+PC_MOTION_SPEED,0);
    actor_store8(g_esi+PC_DEPLOY_FLAGS,actor_byte(g_edi+PC_DEPLOY_DEF_FLAGS));
    uint32_t period=fc_deploy_period(actor_i16(g_edi+PC_DEPLOY_DEF_PERIOD));
    actor_store16(g_esi+PC_DEPLOY_PERIOD,period);
    actor_store16(g_esi+PC_DEPLOY_TIMER,period);
    actor_store16(g_esi+PC_DEPLOY_SECOND_PERIOD,
                  fc_deploy_period(actor_i16(g_edi+PC_DEPLOY_DEF_SECOND_PERIOD)));
    actor_store8(g_esi+PC_DEPLOY_FLAGS,actor_byte(g_edi+PC_DEPLOY_DEF_FLAGS));
    actor_store8(g_esi+PC_DEPLOY_ANIM_RATE,0);
    for (unsigned j=0;j<FC_DEPLOY_CLIPS;j++)
        actor_store8(g_esi+PC_DEPLOY_CLIPS+j,fc_deploy_clip(j,actor_byte(g_edi+PC_DEPLOY_DEF_CLIPS+j)));
}

void fc_guest_deployinit(void) {
    uint32_t sp=g_esp;
    actor_save(sp);
    g_edi=actor_word(MEM32(sp+8)+PC_HINGE_DEFINITION);
    g_ebx=0;
    actor_layer(actor_i8(g_edi+PC_DEPLOY_DEF_LAYER));
    g_esi=MEM32(sp+4);
    MEM32(sp-20)=g_eax;
    MEM32(sp-24)=g_ebp=g_esi+PC_ACTOR_X;
    actor_call(0x41d2b2,FC_ENTRY(fc_guest_floorshift),sp-28,2);
    actor_store(g_esi+PC_ACTOR_Y,fc_hinge_world(actor_i16(g_edi+PC_DEPLOY_DEF_HEIGHT))+g_eax);
    g_edx=actor_lo(g_edx,actor_half(g_edi+PC_DEPLOY_DEF_YAW));
    actor_store16(g_esi+PC_DEPLOY_YAW,g_edx);
    MEM32(sp-20)=g_eax=g_esi+PC_ACTOR_BASIS;
    MEM32(sp-24)=0;
    MEM32(sp-28)=0;
    MEM32(sp-32)=g_ecx=actor_i16(g_edi+PC_DEPLOY_DEF_YAW);
    actor_call(0x41d2dc,FC_ENTRY(fc_guest_worldbasis),sp-36,4);

    deploy_timing();
    deploy_path(sp);

    uint32_t control=actor_byte(g_esi+PC_DEPLOY_FLAGS);
    actor_store8(g_esi+PC_DEPLOY_STATE,0);
    if (control&2) actor_store(g_esi+PC_ACTOR_FLAGS,actor_word(g_esi+PC_ACTOR_FLAGS)|128);
    uint32_t model=actor_word(g_esi+PC_ACTOR_MODEL);
    g_eax=actor_word(model+PC_MODEL_ANIMATIONS);
    player_sub(g_eax,0);
    if (g_eax) {
        MEM32(sp-20)=0;
        MEM32(sp-24)=1;
        MEM32(sp-28)=g_ecx=g_esi+PC_MOTION_ANIMATION;
        MEM32(sp-32)=g_eax;
        actor_call(0x41d4cb,FC_ENTRY(fc_guest_clip_initialize),sp-36,4);
    }
    player_add(g_edi,PC_DEPLOY_DEF_WEAPON);
    g_edi+=PC_DEPLOY_DEF_WEAPON;
    MEM32(sp-20)=g_edx=g_esi+PC_DEPLOY_WEAPON;
    MEM32(sp-24)=g_edi;
    actor_call(0x41d4de,FC_ENTRY(fc_guest_cadenceinit),sp-28,2);
    if (actor_byte(g_esi+PC_DEPLOY_FLAGS)&FC_DEPLOY_SAVE_CHANNEL) {
        uint32_t channel=actor_byte(g_esi+PC_ACTOR_CHANNEL);
        actor_store8(g_esi+PC_ACTOR_CHANNEL,0);
        actor_store8(g_esi+PC_DEPLOY_CHANNEL,channel);
    }
    player_test(g_eax=0);
    actor_return(sp);
}

static void trigger_header(uint32_t sp,int secondary) {
    actor_save(sp);
    g_esi=MEM32(sp+4);
    uint32_t info=MEM32(sp+8);
    if (secondary) g_ebx=info;
    else g_edi=info;
    MEM32(sp-20)=g_eax=MEM32(sp+12);
    MEM32(sp-24)=info;
    MEM32(sp-28)=g_esi;
    MEM32(sp-32)=2;
    actor_call(secondary?0x41ed15:0x41f615,FC_ENTRY(fc_guest_common_actor_method),sp-36,4);
    g_edi=actor_word(info+PC_HINGE_DEFINITION);
}

/* Class 38 follows a carrier. Point zero maps to -1, the carrier
   position. Resolve the authored number later on the first update. */
static void trigger_box(uint32_t sp) {
    actor_store(g_esi+PC_TRIGGER_CARRIER,0);
    actor_store(g_esi+PC_TRIGGER_CARRIER_NUMBER,actor_i16(g_edi+PC_TRIGGER_DEF_CARRIER));
    uint32_t point=actor_byte(g_edi+PC_TRIGGER_DEF_POINT);
    actor_store8(g_esi+PC_TRIGGER_PENDING,1);
    actor_store8(g_esi+PC_TRIGGER_POINT,fc_trigger_point(point));

    actor_store16(g_esi+PC_TRIGGER_HALF_X,fc_trigger_half(actor_i16(g_edi+PC_TRIGGER_DEF_X)));
    actor_store16(g_esi+PC_TRIGGER_HALF_Y,fc_trigger_half(actor_i16(g_edi+PC_TRIGGER_DEF_Y)));
    g_edx=fc_trigger_half(actor_i16(g_edi+PC_TRIGGER_DEF_Z));
    uint32_t x=actor_i16(g_esi+PC_TRIGGER_HALF_X);
    uint32_t y=actor_i16(g_esi+PC_TRIGGER_HALF_Y);
    actor_store16(g_esi+PC_TRIGGER_HALF_Z,g_edx);

    /* Contact uses a planar radius and height. The full radius has a
       separate root and retains its four low world bits. */
    FcTriggerBounds bounds=fc_trigger_bounds(x,y,g_edx);
    g_ecx=bounds.z_squared;
    g_eax=bounds.planar;
    g_ebx=bounds.vertical;
    player_add(g_ebx,g_eax);
    g_ebx=bounds.volume;
    MEM32(sp-20)=g_eax;
    actor_call(0x41f6e2,FC_ENTRY(fc_guest_sqrt_q16),sp-24,1);
    g_ebp=g_eax;
    MEM32(sp-20)=g_ebx;
    actor_call(0x41f6ed,FC_ENTRY(fc_guest_sqrt_q16),sp-24,1);
    g_ebp=fc_shift_signed(g_ebp,4);
    actor_store(g_esi+PC_ACTOR_VOLUME_RADIUS,g_eax);
    actor_store16(g_esi+PC_ACTOR_RADIUS,g_ebp);
    uint32_t extent=actor_i16(g_edi+PC_TRIGGER_DEF_Y);
    g_edx=0u-(extent>>31);
    actor_store16(g_esi+PC_ACTOR_HEIGHT,fc_trigger_half(extent));
}

void fc_guest_triggerinit(void) {
    uint32_t sp=g_esp;
    trigger_header(sp,0);
    g_ecx=fc_hinge_world(actor_i16(g_edi+PC_TRIGGER_DEF_RADIUS));
    actor_store(g_esi+PC_ACTOR_VOLUME_RADIUS,g_ecx);
    uint32_t width=actor_half(g_edi+PC_TRIGGER_DEF_RADIUS);
    actor_store16(g_esi+PC_ACTOR_HEIGHT,width);
    actor_store16(g_esi+PC_ACTOR_RADIUS,width);
    g_edx=actor_al(g_edx,actor_byte(g_edi+PC_TRIGGER_DEF_FILTER));
    actor_store8(g_esi+PC_TRIGGER_FILTER,g_edx);
    actor_store16(g_esi+PC_TRIGGER_VALUE,actor_half(g_edi+PC_TRIGGER_DEF_VALUE));
    actor_store8(g_esi+PC_TRIGGER_FLAGS,actor_byte(g_edi+PC_TRIGGER_DEF_FLAGS));
    g_ecx=actor_al(g_ecx,actor_byte(g_esi+PC_ACTOR_CLASS));
    actor_store(g_esi+PC_TRIGGER_LAST_TIME,0);
    if ((uint8_t)g_ecx==FC_TRIGGER_ATTACHED) trigger_box(sp);
    if (actor_word(g_esi+PC_ACTOR_FLAGS)&0x80000)
        actor_store8(g_esi+PC_TRIGGER_MODEL_FLAGS,actor_byte(g_esi+PC_TRIGGER_MODEL_FLAGS)&0xef);

    actor_layer(actor_i16(g_edi+PC_TRIGGER_DEF_LAYER));
    MEM32(sp-20)=g_eax;
    MEM32(sp-24)=g_edx=g_esi+PC_ACTOR_X;
    actor_call(0x41f73a,FC_ENTRY(fc_guest_floorshift),sp-28,2);
    g_ecx=actor_word(g_esi+PC_ACTOR_FLAGS)|0xa00011;
    actor_store(g_esi+PC_ACTOR_CENTER_Y,g_eax);
    actor_store(g_esi+PC_ACTOR_Y,g_eax);
    uint32_t flags=actor_byte(g_esi+PC_TRIGGER_FLAGS);
    actor_store(g_esi+PC_ACTOR_FLAGS,g_ecx);
    if (flags&FC_TRIGGER_OVERRIDE_FILTER)
        actor_store8(g_esi+PC_TRIGGER_FILTER,FC_TRIGGER_FORCED_FILTER);
    player_test(g_eax=0);
    actor_return(sp);
}

/* Initialize the base clip even without a clip table. The item model
   has its own optional animation and is mounted at the base's socket 0. */
static void grant_models(uint32_t sp) {
    uint32_t pose=actor_i16(g_esi+PC_ACTOR_FRAME);
    g_edi=g_esi+PC_ACTOR_MODEL;
    g_eax=actor_word(g_edi);
    g_ecx=actor_word(g_eax+PC_MODEL_CONTACT_BOXES);
    g_edx=pc_contact_boxes(g_ecx,pose);
    player_shift(pose<<PC_BOX_POSE_SHIFT,(pose>>28)&1);
    MEM32(sp-20)=g_esi+PC_ACTOR_BOUND_CENTER;
    MEM32(sp-24)=g_edx;
    MEM32(sp-28)=g_ebp;
    actor_call(0x41ede4,FC_ENTRY(fc_guest_model_point),sp-32,3);

    g_ecx=actor_word(g_edi);
    MEM32(sp-20)=0;
    MEM32(sp-24)=1;
    MEM32(sp-28)=g_eax=g_esi+PC_GRANT_CLIP;
    MEM32(sp-32)=g_edx=actor_word(g_ecx+PC_MODEL_ANIMATIONS);
    actor_call(0x41edfd,FC_ENTRY(fc_guest_clip_initialize),sp-36,4);
    uint32_t bundle=actor_word(g_ebx+PC_HINGE_BUNDLE);
    g_eax=actor_word(bundle+PC_GRANT_ITEM_LINK);
    player_test(g_eax);
    if (g_eax) g_eax=actor_word(g_eax);
    MEM32(sp-20)=0;
    MEM32(sp-24)=g_eax;
    MEM32(sp-28)=g_ebx=g_esi+PC_GRANT_ITEM_MODEL;
    actor_call(0x41ee1f,FC_ENTRY(fc_guest_framepose),sp-32,3);
    g_ecx=actor_word(g_ebx);
    g_eax=actor_word(g_ecx+PC_MODEL_ANIMATIONS);
    player_test(g_eax);
    if (g_eax) {
        MEM32(sp-20)=0;
        MEM32(sp-24)=1;
        MEM32(sp-28)=g_edx=g_esi+PC_GRANT_ITEM_CLIP;
        MEM32(sp-32)=g_eax;
        actor_call(0x41ee3c,FC_ENTRY(fc_guest_clip_initialize),sp-36,4);
    }
    MEM32(sp-20)=g_eax=g_esi+PC_GRANT_ITEM_POSITION;
    MEM32(sp-24)=0;
    MEM32(sp-28)=g_edi;
    actor_call(0x41ee4e,FC_ENTRY(fc_guest_frame_socket),sp-32,3);
}

void fc_guest_triggerbind(void) {
    uint32_t sp=g_esp;
    trigger_header(sp,1);
    actor_store16(g_esi+PC_GRANT_TRIGGER,actor_half(g_edi+PC_GRANT_DEF_TRIGGER));
    g_edx=actor_al(g_edx,actor_byte(g_edi+PC_GRANT_DEF_FILTER));
    actor_store8(g_esi+PC_GRANT_FILTER,g_edx);
    actor_store16(g_esi+PC_GRANT_VALUE,actor_half(g_edi+PC_GRANT_DEF_VALUE));
    actor_store(g_esi+PC_GRANT_PAYLOAD,actor_word(g_edi+PC_GRANT_DEF_PAYLOAD)|FC_PICKUP_IMMEDIATE);
    g_edx=actor_lo(g_edx,actor_half(g_edi+PC_GRANT_DEF_AMOUNT));
    actor_store16(g_esi+PC_GRANT_AMOUNT,g_edx);
    actor_store16(g_esi+PC_GRANT_DELAY,actor_half(g_edi+PC_GRANT_DEF_DELAY));
    actor_store8(g_esi+PC_GRANT_MODE,FC_GRANT_IDLE);
    actor_store16(g_esi+PC_GRANT_TIMER,0);

    actor_layer(actor_i8(g_edi+PC_GRANT_DEF_LAYER));
    MEM32(sp-20)=g_eax;
    MEM32(sp-24)=g_ecx=g_esi+PC_ACTOR_X;
    actor_call(0x41ed95,FC_ENTRY(fc_guest_floorshift),sp-28,2);
    actor_store(g_esi+PC_ACTOR_Y,g_eax+fc_hinge_world(actor_i16(g_edi+PC_GRANT_DEF_HEIGHT)));
    g_edx=actor_word(g_esi+PC_ACTOR_FLAGS)|0x800001;
    player_test(g_edx);
    actor_store(g_esi+PC_ACTOR_FLAGS,g_edx);

    MEM32(sp-20)=g_ebp=g_esi+PC_ACTOR_BASIS;
    MEM32(sp-24)=0;
    MEM32(sp-28)=0;
    MEM32(sp-32)=g_eax=actor_i16(g_edi+PC_GRANT_DEF_YAW);
    actor_call(0x41edc2,FC_ENTRY(fc_guest_worldbasis),sp-36,4);
    grant_models(sp);
    actor_store16(g_esi+PC_GRANT_YAW,0);
    actor_return(sp);
}

/* The animation opens the pad, contact saves a raw recipient pointer,
   and the next update grants. The script runs after the award but before
   the player test. It can change the recipient's class or private data. */
static void trigger_grant(uint32_t sp) {
    fc_frame_cmp16(FC_GRANT_START_TICKS,FC_GRANT_START_TICKS);
    g_eax=actor_i16(g_esi+PC_GRANT_AMOUNT);
    g_ecx=actor_word(g_esi+PC_GRANT_PAYLOAD);
    g_edi=actor_word(g_esi+PC_GRANT_ACTOR);
    MEM32(sp-96)=0;
    MEM32(sp-100)=0;
    MEM32(sp-104)=g_eax;
    MEM32(sp-108)=g_ecx;
    MEM32(sp-112)=g_edi;
    actor_call(0x41f015,FC_ENTRY(fc_guest_itemaward),sp-116,5);

    g_eax=actor_word(g_esi+PC_GRANT_SCRIPT);
    if (g_eax && actor_byte(g_eax) && !(actor_word(g_esi+PC_ACTOR_FLAGS)&FC_GRANT_NO_SCRIPT)) {
        uint32_t id=actor_lo(g_edx,actor_half(g_edi+PC_ACTOR_NUMBER));
        fc_frame_test32(id,FC_GRANT_NUMBER_MASK);
        MEM32(sp-96)=g_esi;
        MEM32(sp-100)=g_edx=id&FC_GRANT_NUMBER_MASK;
        MEM32(sp-104)=0;
        MEM32(sp-108)=g_eax;
        actor_call(0x41f044,FC_ENTRY(fc_guest_mission_expression),sp-112,4);
    }

    if (actor_byte(g_edi+PC_ACTOR_CLASS)!=FC_CLASS_PLAYER) return;
    uint32_t player=actor_word(g_edi+PC_ACTOR_PLAYER);
    actor_store16(player+PC_PLAYER_GRANT_LATCH,1);
    g_eax=actor_word(g_edi+PC_ACTOR_PROXY);
    if (!g_eax) return;
    /* Only the proxy model pointer and context byte are set here.
       Leave all other bytes of the 76-byte effect request untouched. */
    MEM32(sp-96)=0;
    MEM32(sp-100)=1;
    MEM32(sp-104)=g_ecx=sp-76;
    MEM32(sp-108)=200;
    MEM32(sp-112)=g_edi;
    player_add(g_eax,PC_ACTOR_MODEL);
    g_eax+=PC_ACTOR_MODEL;
    MEM8(sp-3)=64;
    MEM32(sp-8)=g_eax;
    actor_call(0x41f086,FC_ENTRY(fc_guest_effectrequest),sp-116,5);
}

static void trigger_timer(uint32_t sp) {
    if (fc_grant_due(actor_half(g_esi+PC_GRANT_TIMER))) trigger_grant(sp);
    /* Use the live timer after all grant work. Expiration only closes
       the pad if the current recipient is a player. */
    uint16_t remaining=fc_grant_countdown(actor_half(g_esi+PC_GRANT_TIMER),g_ebx);
    actor_store16(g_esi+PC_GRANT_TIMER,remaining);
    if ((int16_t)actor_half(g_esi+PC_GRANT_TIMER)>0) return;
    g_eax=actor_word(g_esi+PC_GRANT_ACTOR);
    if (!g_eax || actor_byte(g_eax+PC_ACTOR_CLASS)!=FC_CLASS_PLAYER) return;
    g_edx=actor_word(g_eax+PC_ACTOR_PLAYER);
    fc_frame_cmp8(FC_CLASS_PLAYER,FC_CLASS_PLAYER);
    MEM32(sp-96)=1;
    MEM32(sp-100)=1;
    MEM32(sp-104)=3;
    MEM32(sp-108)=g_eax=g_esi+PC_GRANT_CLIP;
    actor_store16(g_edx+PC_PLAYER_GRANT_LATCH,0);
    actor_call(0x41f0cb,FC_ENTRY(fc_guest_clip_select),sp-112,4);
    actor_store8(g_esi+PC_GRANT_MODE,FC_GRANT_CLOSING);
}

static void trigger_item(uint32_t sp) {
    g_edi=g_esi+PC_GRANT_ITEM_MODEL;
    g_ecx=actor_word(g_edi);
    g_eax=actor_word(g_ecx+PC_MODEL_ANIMATIONS);
    if (g_eax) {
        player_test(g_eax);
        MEM32(sp-96)=0;
        MEM32(sp-100)=g_ebx;
        MEM32(sp-104)=g_edx=g_esi+PC_GRANT_ITEM_CLIP;
        MEM32(sp-108)=0;
        actor_call(0x41f10b,FC_ENTRY(fc_guest_clip_step),sp-112,4);
        MEM32(sp-96)=g_eax=actor_i16(g_esi+PC_GRANT_ITEM_CLIP+PC_ANIM_FRAME);
        MEM32(sp-100)=g_edi;
        actor_call(0x41f11c,FC_ENTRY(fc_guest_frame_bounds),sp-104,2);
    }

    /* Alternate ammunition spins backwards. The two paths add to
       different low halfwords, preserving different upper bits. */
    FcGrantSpin spin=fc_grant_spin(actor_byte(g_esi+PC_GRANT_PAYLOAD),g_ebx);
    if (spin.reverse) {
        g_edx=actor_lo(g_edx,actor_half(g_esi+PC_GRANT_YAW)+spin.step);
        fc_frame_test32(g_edx,FC_HINGE_TURN_MASK);
        actor_store16(g_esi+PC_GRANT_YAW,g_edx&FC_HINGE_TURN_MASK);
    } else {
        g_eax=spin.step;
        g_eax=actor_lo(g_eax,g_eax+actor_half(g_esi+PC_GRANT_YAW));
        fc_frame_test32(g_eax,FC_HINGE_TURN_MASK);
        g_eax&=FC_HINGE_TURN_MASK;
        actor_store16(g_esi+PC_GRANT_YAW,g_eax);
    }
    MEM32(sp-96)=g_ecx=g_esi+PC_GRANT_ITEM_BASIS;
    MEM32(sp-100)=0;
    MEM32(sp-104)=0;
    MEM32(sp-108)=g_edx=actor_i16(g_esi+PC_GRANT_YAW);
    actor_call(0x41f178,FC_ENTRY(fc_guest_worldbasis),sp-112,4);
}

static void trigger_animation(uint32_t sp) {
    MEM32(sp-96)=0;
    MEM32(sp-100)=g_ebx;
    MEM32(sp-104)=g_ebp=g_esi+PC_GRANT_CLIP;
    MEM32(sp-108)=g_esi;
    actor_call(0x41f18b,FC_ENTRY(fc_guest_clip_step),sp-112,4);
    g_edi=g_eax;
    MEM32(sp-96)=g_eax=actor_i16(g_esi+PC_GRANT_CLIP+PC_ANIM_FRAME);
    MEM32(sp-100)=g_ecx=g_esi+PC_ACTOR_MODEL;
    actor_call(0x41f1a1,FC_ENTRY(fc_guest_frame_bounds),sp-104,2);

    FcGrantEvent event=fc_grant_event(g_edi);
    g_edi=event.payload;
    g_ecx=actor_al(g_ecx,FC_GRANT_WAITING);
    if (event.change) {
        FcGrantDelay delay={0};
        if (event.mode==FC_GRANT_WAITING) delay=fc_grant_delay(actor_i16(g_esi+PC_GRANT_DELAY));
        actor_store8(g_esi+PC_GRANT_MODE,event.mode);
        if (delay.enabled) {
            g_edx=delay.ticks;
            actor_store(g_esi+PC_GRANT_REMAINING,g_edx);
        }
    }
    /* Preserve the final event comparison's scratch for clip selection. */
    g_edi=event.payload==1?0:g_edi-2;
}

/* Subtract this tick even from a newly scheduled delay. A negative
   authored delay leaves the pad waiting without consuming its counter. */
static void trigger_rearm(uint32_t sp) {
    if (actor_byte(g_esi+PC_GRANT_MODE)!=FC_GRANT_WAITING ||
        (int16_t)actor_half(g_esi+PC_GRANT_DELAY)<0) return;
    FcGrantRearm next=fc_grant_rearm(actor_word(g_esi+PC_GRANT_REMAINING),g_ebx);
    g_ecx=next.remaining;
    actor_store(g_esi+PC_GRANT_REMAINING,g_ecx);
    if (!next.reset) return;
    player_test(g_eax=g_ecx);
    MEM32(sp-96)=0;
    MEM32(sp-100)=1;
    MEM32(sp-104)=0;
    MEM32(sp-108)=g_ebp;
    actor_call(0x41f213,FC_ENTRY(fc_guest_clip_select),sp-112,4);
    actor_store8(g_esi+PC_GRANT_MODE,FC_GRANT_IDLE);
}

void fc_guest_triggerstep(void) {
    uint32_t sp=g_esp;
    actor_save(sp-76);
    g_ebx=MEM32(sp+8);
    g_esi=MEM32(sp+4);
    if (actor_byte(g_esi+PC_GRANT_MODE)==FC_GRANT_ACTIVE) trigger_timer(sp);

    uint32_t mode=actor_byte(g_esi+PC_GRANT_MODE);
    g_eax=actor_al(g_eax,mode);
    fc_frame_cmp8(mode,mode==FC_GRANT_READY?FC_GRANT_READY:FC_GRANT_ACTIVE);
    if (fc_grant_show_item(mode)) trigger_item(sp);
    trigger_animation(sp);
    trigger_rearm(sp);
    g_eax=0;
    actor_return(sp-76);
    player_add(sp-76,76);
    g_esp=sp+4;
}

/* Class 21. EBX identifies the component throughout the pose update.
   The socket updates position first. Aiming still uses the two cached
   centers from before this update. */
static void hinge_return(uint32_t sp) {
    g_edi=MEM32(sp-40);
    g_esi=MEM32(sp-36);
    g_ebx=MEM32(sp-32);
    g_ebp=MEM32(sp-4);
    g_esp=sp+4;
}

typedef struct {
    uint32_t part,parent,elapsed;
    uint16_t flags;
} HingeWeaponTick;

/* fc_guest_cadenceupdate probes for a staged shot or tries to fire
   immediately. Its final argument changes only the low byte. */
static void hinge_probe(uint32_t sp,HingeWeaponTick tick) {
    uint32_t node=tick.part;
    uint32_t staged=fc_hinge_staged(tick.flags);
    fc_frame_test8(~staged,1);
    MEM32(sp-44)=g_eax=actor_al(g_eax,!staged);
    MEM32(sp-48)=tick.parent;
    MEM32(sp-52)=node;
    MEM32(sp-56)=tick.elapsed;
    MEM32(sp-60)=g_edx=node+PC_HINGE_WEAPON;
    actor_call(0x425ea6,FC_ENTRY(fc_guest_cadenceupdate),sp-64,5);

    /* A successful probe can change the staging flag. Recheck it
       before latching a shot and starting animation 1. */
    fc_frame_test_value8(g_eax);
    if (!(uint8_t)g_eax) return;
    uint32_t flags=actor_byte(node+PC_HINGE_FLAGS);
    fc_frame_test8(flags,FC_HINGE_STAGED);
    if (!fc_hinge_staged(flags)) return;
    actor_store8(node+PC_HINGE_LATCH,FC_HINGE_PENDING);
    MEM32(sp-44)=MEM32(sp-48)=MEM32(sp-52)=1;
    player_add(node,PC_MOTION_ANIMATION);
    MEM32(sp-56)=g_ebx=node+PC_MOTION_ANIMATION;
    actor_call(0x425ecf,FC_ENTRY(fc_guest_clip_select),sp-60,4);
}

static void hinge_component_weapon(uint32_t sp,HingeWeaponTick tick) {
    uint32_t node=tick.part;
    uint32_t latch=actor_byte(node+PC_HINGE_LATCH);
    g_ecx=actor_al(g_ecx,latch);
    switch (fc_hinge_fire(tick.flags,latch)) {
    case FC_HINGE_PROBE:
        hinge_probe(sp,tick);
        break;
    case FC_HINGE_BLOCKED:
        fc_frame_test8(g_eax>>8,FC_HINGE_HOLD_YAW>>8);
        break;
    case FC_HINGE_WAIT:
        fc_frame_cmp8(latch,FC_HINGE_READY);
        break;
    case FC_HINGE_COMMIT:
        fc_frame_cmp8(latch,FC_HINGE_READY);
        MEM32(sp-44)=1;
        MEM32(sp-48)=tick.parent;
        actor_store8(node+PC_HINGE_LATCH,FC_HINGE_IDLE);
        MEM32(sp-52)=node;
        player_add(node,PC_HINGE_WEAPON);
        MEM32(sp-56)=g_ebx=node+PC_HINGE_WEAPON;
        actor_call(0x425ef5,FC_ENTRY(fc_guest_actordispatch),sp-60,4);
        break;
    }
}

/* The part has already turned and updated its animation. It can use
   the parent as the origin or search from its own socket. */
static void hinge_service(uint32_t sp) {
    HingeWeaponTick tick={.part=g_ebx,.parent=g_esi,.elapsed=g_edi};
    tick.flags=actor_half(tick.part+PC_HINGE_FLAGS);
    g_eax=actor_lo(g_eax,tick.flags);
    switch (fc_hinge_weapon(tick.flags)) {
    case FC_HINGE_DISABLED:
        fc_frame_test8(g_eax,FC_HINGE_NO_WEAPON);
        break;
    case FC_HINGE_PARENT:
        MEM32(sp-44)=1;
        MEM32(sp-48)=0;
        MEM32(sp-52)=tick.parent;
        player_add(tick.part,PC_HINGE_WEAPON);
        MEM32(sp-56)=tick.elapsed;
        MEM32(sp-60)=g_ebx=tick.part+PC_HINGE_WEAPON;
        actor_call(0x425e76,FC_ENTRY(fc_guest_cadenceupdate),sp-64,5);
        break;
    case FC_HINGE_COMPONENT:
        hinge_component_weapon(sp,tick);
        break;
    }
    hinge_return(sp);
}

/* Setting hold touches the high byte. Releasing it uses the full
   halfword and the mask carried in EDX at the continuation. */
static void hinge_event(void) {
    FcHingeEvent event=fc_hinge_event(g_eax);
    if (event.yaw==FC_HINGE_RELEASE)
        actor_store16(g_ebx+PC_HINGE_FLAGS,actor_half(g_ebx+PC_HINGE_FLAGS)&g_edx);
    if (event.yaw==FC_HINGE_FREEZE)
        actor_store8(g_ebx+PC_HINGE_FLAGS_HIGH,
                     actor_byte(g_ebx+PC_HINGE_FLAGS_HIGH)|(FC_HINGE_HOLD_YAW>>8));
    if (event.advance && actor_byte(g_ebx+PC_HINGE_LATCH)==FC_HINGE_PENDING)
        actor_store8(g_ebx+PC_HINGE_LATCH,FC_HINGE_READY);
}

static void hinge_packet(uint32_t sp,bool already_consumed) {
    while (already_consumed || g_eax) {
        if (!already_consumed) hinge_event();
        already_consumed=false;
        uint32_t carry=(g_eax>>(FC_EVENT_BITS-1))&1;
        g_eax=fc_shift_signed(g_eax,FC_EVENT_BITS);
        player_shift(g_eax,carry);
    }
    MEM32(sp-44)=g_ecx=actor_i16(g_ebx+PC_MOTION_FRAME);
    MEM32(sp-48)=g_eax=g_ebx+PC_ACTOR_MODEL;
    actor_call(0x425e49,FC_ENTRY(fc_guest_frame_bounds),sp-52,2);
    hinge_service(sp);
}

/* Transform the old frame's center once. Animation can publish a new
   frame and radius during this update without moving the center again. */
static void hinge_center(uint32_t sp) {
    uint32_t frame=actor_i16(g_ebx+PC_ACTOR_FRAME);
    g_ecx=actor_word(g_ebx+PC_ACTOR_MODEL);
    MEM32(sp-44)=g_ebx+PC_ACTOR_BOUND_CENTER;
    g_edx=actor_word(g_ecx+PC_MODEL_CONTACT_BOXES);
    player_shift(frame<<PC_BOX_POSE_SHIFT,(frame>>28)&1);
    MEM32(sp-48)=pc_contact_boxes(g_edx,frame);
    MEM32(sp-52)=g_eax=g_ebx+PC_ACTOR_BASIS;
    actor_call(0x425dc3,FC_ENTRY(fc_guest_model_point),sp-56,3);
    for (unsigned j=0;j<12;j+=4)
        actor_store(g_ebx+PC_MOTION_DIRECTION+j,g_ecx=actor_word(g_ebx+PC_ACTOR_FORWARD+j));

    g_edx=actor_word(g_ebx+PC_ACTOR_MODEL);
    player_test(g_eax=actor_word(g_edx+PC_MODEL_ANIMATIONS));
    g_edi=MEM32(sp+8);
    if (!g_eax) {
        hinge_service(sp);
        return;
    }
    MEM32(sp-44)=0;
    MEM32(sp-48)=g_edi;
    MEM32(sp-52)=g_eax=g_ebx+PC_MOTION_ANIMATION;
    MEM32(sp-56)=g_ebx;
    actor_call(0x425df9,FC_ENTRY(fc_guest_clip_step),sp-60,4);
    uint32_t carry=g_eax&1;
    g_eax=fc_shift_signed(g_eax,1);
    player_shift(g_eax,carry);
    if (g_eax) g_edx=UINT16_MAX^FC_HINGE_HOLD_YAW;
    hinge_packet(sp,false);
}

/* The sine/cosine child reuses the saved parent argument for cosine.
   The lateral column stays fixed. Preserve the row-specific scratch
   order even though only the rotated pair is published on the actor. */
static void hinge_rotate_parent(uint32_t sp,uint32_t pitch) {
    fc_frame_test_value16(pitch);
    MEM32(sp-44)=g_ecx=sp+4;
    MEM32(sp-48)=g_edx=sp-8;
    MEM32(sp-52)=g_eax=pitch;
    actor_call(0x425c7d,FC_ENTRY(fc_guest_sincos),sp-56,3);
    for (unsigned j=0;j<12;j+=4)
        actor_store(g_ebx+PC_ACTOR_BASIS+j,actor_word(g_esi+PC_ACTOR_BASIS+j));
    for (unsigned j=0;j<12;j+=4) {
        uint32_t up=actor_word(g_esi+PC_ACTOR_UP+j);
        uint32_t forward=actor_word(g_esi+PC_ACTOR_FORWARD+j);
        MEM32(sp-12)=j?up:forward;
        MEM32(sp-16)=j?forward:up;
        uint32_t sine=MEM32(sp-8),cosine=MEM32(sp+4);
        FcHingeAxes rotated=fc_hinge_rotate(up,forward,sine,cosine);
        actor_store(g_ebx+PC_ACTOR_UP+j,rotated.up);
        actor_store(g_ebx+PC_ACTOR_FORWARD+j,rotated.forward);
    }
}

static void hinge_speed(uint32_t sp) {
    uint32_t limit=actor_i16(g_esi+PC_PARENT_BASE_SPEED);
    uint32_t speed=actor_word(g_esi+PC_MOTION_SPEED);
    FcHingeSpeed target=fc_hinge_speed(limit,speed);
    g_edi=target.upper;
    g_eax=target.pitch;
    g_ecx=actor_i16(g_ebx+PC_HINGE_PITCH);
    if (g_ecx!=g_eax) {
        g_edi=fc_hinge_distance(g_eax,g_ecx);
        uint32_t move=fc_hinge_motion(g_edi,actor_word(g_ebx+PC_HINGE_RATE),MEM32(sp+8));
        g_eax=actor_lo(0u-(g_edi>>31),actor_half(g_ebx+PC_HINGE_PITCH));
        actor_store16(g_ebx+PC_HINGE_PITCH,fc_hinge_angle(g_eax,move));
    }
    uint32_t pitch=actor_i16(g_ebx+PC_HINGE_PITCH);
    if (pitch) hinge_rotate_parent(sp,pitch);
    else {
        for (unsigned j=0;j<36;j+=4)
            actor_store(g_ebx+PC_ACTOR_BASIS+j,actor_word(g_esi+PC_ACTOR_BASIS+j));
        g_esi=MEM32(sp+4);
        g_edi=g_ebx+PC_ACTOR_X;
    }
    hinge_center(sp);
}

static void hinge_basis(uint32_t sp) {
    g_eax=actor_i16(g_ebx+PC_HINGE_PITCH);
    g_ecx=actor_i16(g_ebx+PC_HINGE_YAW);
    MEM32(sp-44)=g_edi=g_ebx+PC_ACTOR_BASIS;
    MEM32(sp-48)=0;
    MEM32(sp-52)=g_eax;
    MEM32(sp-56)=g_ecx;
    actor_call(0x425b8e,FC_ENTRY(fc_guest_worldbasis),sp-60,4);
    g_edx=actor_word(g_ebx+PC_HINGE_PARENT);
    g_eax=actor_word(g_edx+PC_PARENT_FLAGS);
    if (!(g_eax&FC_HINGE_PARENT_WORLD)) {
        fc_frame_test8(g_eax>>8,FC_HINGE_PARENT_WORLD>>8);
        MEM32(sp-44)=3;
        MEM32(sp-48)=g_edi;
        MEM32(sp-52)=g_edi;
        MEM32(sp-56)=g_eax=g_esi+PC_ACTOR_BASIS;
        actor_call(0x425bb3,FC_ENTRY(fc_guest_transform_many),sp-60,4);
    }
    hinge_center(sp);
}

/* The yaw limit can bring the request back to the current angle.
   Recheck equality before reading the rate or writing the heading. */
static void hinge_yaw(uint32_t sp) {
    player_sub(g_edx,g_esi);
    if (g_edx!=g_esi) {
        uint32_t difference=fc_hinge_distance(g_esi,g_edx);
        uint32_t move=fc_hinge_motion(difference,actor_word(g_ebx+PC_HINGE_RATE),MEM32(sp+8));
        g_edx=0u-(difference>>31);
        fc_frame_test32(move+g_edi,FC_HINGE_TURN_MASK);
        actor_store16(g_ebx+PC_HINGE_YAW,fc_hinge_angle(g_edi,move));
    }
    g_esi=MEM32(sp+4);
    hinge_basis(sp);
}

/* EDI and ESI start as requested pitch and yaw. Even a held yaw lets
   pitch return toward level. Only a changed yaw consults the limit. */
static void hinge_turn(uint32_t sp) {
    uint32_t pitch=actor_i16(g_ebx+PC_HINGE_PITCH);
    if (pitch!=g_edi) {
        g_edi=fc_hinge_distance(g_edi,pitch);
        uint32_t move=fc_hinge_motion(g_edi,actor_word(g_ebx+PC_HINGE_RATE),MEM32(sp+8));
        actor_store16(g_ebx+PC_HINGE_PITCH,fc_hinge_angle(actor_half(g_ebx+PC_HINGE_PITCH),move));
    }
    g_edi=actor_lo(g_edi,actor_half(g_ebx+PC_HINGE_YAW));
    g_edx=fc_frame_signed16(g_edi);
    if (g_edx!=g_esi && (actor_byte(g_ebx+PC_HINGE_FLAGS_HIGH)&(FC_HINGE_LIMIT_YAW>>8))) {
        uint32_t home=actor_i16(g_ebx+PC_HINGE_HOME);
        g_esi=fc_hinge_limit_yaw(g_esi,home);
    }
    hinge_yaw(sp);
}

static void hinge_track(uint32_t sp,uint32_t target) {
    uint32_t tx=actor_word(target+PC_ACTOR_BOUND_CENTER);
    uint32_t x=actor_word(g_ebx+PC_ACTOR_BOUND_CENTER);
    uint32_t y=actor_word(g_ebx+PC_ACTOR_CENTER_Y);
    uint32_t ty=actor_word(target+PC_ACTOR_CENTER_Y);
    uint32_t tz=actor_word(target+PC_ACTOR_CENTER_Z);
    g_esi=actor_word(g_ebx+PC_ACTOR_CENTER_Z);
    player_sub(tz,g_esi);
    MEM32(sp-28)=MEM32(sp-44)=g_eax=tx-x;
    MEM32(sp-24)=g_edx=ty-y;
    MEM32(sp-20)=MEM32(sp-48)=g_ecx=tz-g_esi;
    actor_call(0x4259a2,FC_ENTRY(fc_guest_heading),sp-52,2);
    uint32_t parent=actor_word(g_ebx+PC_HINGE_PARENT);
    g_esi=(g_eax>>12)&FC_HINGE_TURN_MASK;
    if (!(actor_word(parent+PC_PARENT_FLAGS)&FC_HINGE_PARENT_WORLD))
        g_esi=fc_hinge_angle(g_esi,0u-actor_half(MEM32(sp+4)+PC_PARENT_YAW));

    if (actor_byte(g_ebx+PC_HINGE_FLAGS)&FC_HINGE_TRACK_PITCH) {
        uint32_t dx=MEM32(sp-28),dz=MEM32(sp-20);
        FcHingeRange range=fc_hinge_range(dx,dz);
        if (range.diagonal) g_edi=range.weighted;
        g_eax=range.parts.minor;
        g_ecx=range.parts.major;
        player_add(range.parts.correction,range.parts.major);
        MEM32(sp-44)=MEM32(sp-24);
        MEM32(sp-48)=g_edx=range.parts.major+range.parts.correction;
        actor_call(0x425a39,FC_ENTRY(fc_guest_heading),sp-52,2);
        g_edi=fc_hinge_elevation(g_eax);
    }
}

static void hinge_aim(uint32_t sp) {
    g_edi=0;
    uint32_t selector=actor_byte(g_ebx+PC_HINGE_SELECTOR);
    if (selector) g_edx=actor_i16(g_ebx+PC_HINGE_HOME);
    enum FcHingeAim aim=fc_hinge_aim(selector,g_edx,g_eax);
    if (aim==FC_HINGE_SPIN) {
        g_esi=fc_hinge_angle(actor_half(g_ebx+PC_HINGE_YAW),FC_HINGE_HALF_TURN);
    } else {
        /* Held yaw still reads the pointer. Tracking falls back to
           home unless the pointed record retains the entire identity. */
        uint32_t target=actor_word(g_ebx+PC_HINGE_TARGET);
        if (aim==FC_HINGE_HOLD) g_esi=actor_i16(g_ebx+PC_HINGE_YAW);
        else {
            g_esi=g_edx;
            if (target) {
                uint32_t identity=actor_word(target+PC_ACTOR_ID);
                if (identity==actor_word(g_ebx+PC_HINGE_TARGET_ID)) hinge_track(sp,target);
            }
        }
    }
    hinge_turn(sp);
}

void fc_guest_hingestep(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebp;
    g_ebp=sp-4;
    MEM32(sp-32)=g_ebx;
    MEM32(sp-36)=g_esi;
    MEM32(sp-40)=g_edi;
    uint32_t part=g_ebx=MEM32(sp+4);
    uint32_t parent=g_esi=actor_word(part+PC_HINGE_PARENT);
    MEM32(sp+4)=parent;
    player_test(g_eax=actor_word(parent+PC_ACTOR_ID));
    if ((int32_t)g_eax<=0) {
        hinge_return(sp);
        return;
    }
    player_test(0);
    MEM32(sp-44)=g_eax=part+PC_ACTOR_X;
    MEM32(sp-48)=g_ecx=actor_byte(part+PC_HINGE_SOCKET);
    MEM32(sp-52)=g_edx=parent+PC_ACTOR_MODEL;
    actor_call(0x425901,FC_ENTRY(fc_guest_frame_socket),sp-56,3);

    /* Choose pose before hinge_service updates the weapon. Even a
       fixed-yaw mount can acquire a target and fire from this socket. */
    uint16_t flags=actor_half(part+PC_HINGE_FLAGS);
    g_eax=actor_lo(g_eax,flags);
    switch (fc_hinge_pose(flags)) {
    case FC_HINGE_SPEED:
        hinge_speed(sp);
        break;
    case FC_HINGE_FIXED:
        fc_frame_test8(g_eax,FC_HINGE_FIXED_YAW);
        actor_store16(part+PC_HINGE_YAW,actor_half(part+PC_HINGE_HOME));
        hinge_basis(sp);
        break;
    case FC_HINGE_AIM:
        hinge_aim(sp);
        break;
    }
}

/* All seven arrivals have the same 40-byte saved frame. Packet entry 5
   resumes after the current event's effects but before the shift. */
void fc_guest_resume_hingestep_0(void) { hinge_turn(g_esp+40); }
void fc_guest_resume_hingestep_1(void) { g_esi&=FC_HINGE_TURN_MASK; hinge_yaw(g_esp+40); }
void fc_guest_resume_hingestep_2(void) { hinge_basis(g_esp+40); }
void fc_guest_resume_hingestep_3(void) { hinge_center(g_esp+40); }
void fc_guest_resume_hingestep_4(void) { hinge_packet(g_esp+40,false); }
void fc_guest_resume_hingestep_5(void) { hinge_packet(g_esp+40,true); }
void fc_guest_resume_hingestep_6(void) { hinge_service(g_esp+40); }
