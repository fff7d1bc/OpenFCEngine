/* Player update boundary. Addresses stay private to the guest adapters.
   Read sources at use time because force and velocity can overlap. */
#include "rewrite_player_frame.h"
#include "native_locomotion.h"
#include "rewrite_form_layout.h"
#include "native_movement.h"
#include "gameplay/rewrite_session_layout.h"

void fc_guest_player_distance(void) {
    uint32_t sp=g_esp;
    g_eax=player_word(PC_PLAYER_COUNT);
    if (g_eax==2) {
        g_eax=player_word(PC_SESSION);
        g_ecx=player_word(g_eax+PC_SESSION_MODE);
        if (!g_ecx) {
            uint32_t actor=MEM32(sp+4);
            MEM32(sp-12)=g_esi;
            uint32_t state=player_word(actor+PC_ACTOR_PLAYER);
            g_esi=player_word(actor+PC_ACTOR_X);
            uint32_t slot=player_signed_byte(state+PC_PLAYER_INDEX);
            uint32_t other=player_word(PC_PLAYER_ACTORS+4*fc_other_slot(slot));
            MEM32(sp-8)=player_word(other+PC_ACTOR_X)-g_esi;
            uint32_t z=player_word(other+PC_ACTOR_Z);
            uint32_t here=player_word(actor+PC_ACTOR_Z);
            MEM32(sp-4)=z-here;
            g_eax=actor;
            g_ecx=z-here;
            g_edx=sp-8;
            player_sub(z,here);
            player_call(FC_ENTRY(fc_guest_distance2),sp-20,1,sp-8,0,0,0);
            player_store(0x50e368,g_eax);
            g_esi=MEM32(sp-12);
        }
    }
    player_add(sp-8,8);
    g_esp=sp+4;
}

static void requested_force(uint32_t sp,uint32_t actor,uint32_t dst,int walk) {
    uint32_t speed=MEM32(sp+8);
    g_eax=0;
    if (speed) {
        uint32_t x=player_word(actor+PC_MOTION_FACING_X);
        uint32_t z=player_word(actor+PC_MOTION_FACING_Z);
        uint32_t strafe=MEM32(sp+12);
        uint32_t diagonal=strafe?0:MEM32(sp+20);
        FcMotionRequest r=fc_motion_request(x,z,speed,strafe,diagonal);
        MEM32(sp+8)=r.x;
        MEM32(walk?sp-8:sp+4)=r.z;
        uint32_t saved=walk?sp-12:sp-8;
        MEM32(saved)=r.amount;
        MEM32(saved-4)=r.amount;
        if (walk) g_edi=strafe?z:r.z;
        g_eax=r.force_z;
        g_edx=r.force_z&0xffff0000u;
        player_store(dst,r.force_x);
    } else player_store(dst,0);
    player_store(dst+8,g_eax);
    player_test(g_eax);
}

void fc_guest_hover_request(void) {
    uint32_t sp=g_esp,actor=MEM32(sp+4),dst=MEM32(sp+16);
    MEM32(sp-4)=g_ebp;
    MEM32(sp-16)=g_ebx;
    g_ebp=sp-4;
    g_ebx=actor;
    requested_force(sp,actor,dst,0);
    g_ecx=dst;
    player_call(FC_ENTRY(fc_guest_player_distance),sp-28,2,actor,dst,0,0);
    g_ebx=MEM32(sp-16);
    g_ebp=MEM32(sp-4);
    g_esp=sp+4;
}

static void surface_force(uint32_t actor,uint32_t dst) {
    g_ecx=player_word(actor+PC_ACTOR_PLAYER);
    uint32_t response=player_signed_byte(g_ecx+PC_PLAYER_SURFACE_FACTOR);
    g_eax=response;
    if (!response) {
        player_test(0);
        return;
    }
    g_ecx=response*5u;
    player_store(dst,fc_surface_request(player_word(dst),response));
    uint32_t z=player_word(dst+8);
    uint32_t scaled=z*g_ecx;
    g_edx=scaled>>31?127u:0;
    g_eax=fc_surface_request(z,response);
    player_shift(g_eax,((scaled+g_edx)>>6)&1);
    player_store(dst+8,g_eax);
}

static uint32_t air_force(uint32_t sp,uint32_t state,uint32_t dst) {
    uint32_t vx=player_word(state+PC_PLAYER_VELOCITY_X);
    player_store(dst,player_word(dst)-fc_fixed_product(vx,0x666));
    uint32_t vz=player_word(state+PC_PLAYER_VELOCITY_Z);
    MEM32(sp+4)=vz;
    uint32_t drag=fc_fixed_product(vz,0x666);
    g_edx=drag&0xffff0000u;
    g_ecx=player_word(dst+8)-drag;
    uint32_t y=player_word(dst+4);
    player_store(dst+8,g_ecx);
    return y;
}

static uint32_t ground_force(uint32_t sp,uint32_t actor,uint32_t state,uint32_t dst,uint32_t action) {
    /* The X/Z normal is normalized in the caller's local pair. Keep the
       child entry points so each stage can be selected independently. */
    uint32_t ny=player_word(state+PC_PLAYER_NORMAL_Y);
    uint32_t nx=player_word(state+PC_PLAYER_NORMAL_X);
    uint32_t nz=player_word(state+PC_PLAYER_NORMAL_Z);
    MEM32(sp+20)=ny;
    MEM32(sp-20)=nx;
    MEM32(sp-16)=nz;
    g_ebx=(actor&0xffffff00u)|action;
    g_edi=state+PC_PLAYER_SUPPORT_HISTORY;
    g_eax=nx; g_ecx=nz; g_edx=sp-20;
    player_flags(FK_NARROW(FK_CMP,24),action<<24,16u<<24,action<16);
    player_call(FC_ENTRY(fc_guest_planar),sp-40,1,sp-20,0,0,0);
    uint32_t root=g_eax;
    g_eax=fc_slope_strength(root);
    g_ecx=sp-20;
    if (root<0x4ccc || root>>31) player_test(0);
    else {
        uint32_t d=root-0x4ccc;
        uint32_t cube=fc_fixed_product(fc_fixed_product(d,d),d);
        g_edx=cube&0xffff0000u;
        player_shift(g_eax,(5u*cube>>29)&1);
    }
    player_call(FC_ENTRY(fc_guest_scale_xy),sp-44,2,g_eax,sp-20,0,0);
    uint32_t now=player_word(actor+PC_ACTOR_PLAYER);
    uint32_t response=player_signed_byte(now+PC_PLAYER_SURFACE_FACTOR);
    FcSupport force=fc_slope_support(MEM32(sp-20),ny,MEM32(sp-16),response);
    MEM32(sp+8)=force.x;
    MEM32(sp+12)=force.z;
    MEM32(sp+16)=force.support;
    MEM32(sp+20)=force.y;
    player_store(dst,player_word(dst)+fc_fixed_product(force.support,force.x));
    player_store(dst+4,player_word(dst+4)+fc_fixed_product(force.support,force.y));
    uint32_t z=player_word(dst+8)+fc_fixed_product(force.support,force.z);
    player_store(dst+8,z);
    g_ecx=force.drag;
    uint32_t vx=player_word(state+PC_PLAYER_VELOCITY_X);
    player_store(dst,player_word(dst)+fc_horizontal_drag(vx,force.drag));
    g_edx=fc_vertical_drag(player_word(state+PC_PLAYER_VELOCITY_Y));
    player_store(dst+4,player_word(dst+4)+g_edx);
    uint32_t vz=player_word(state+PC_PLAYER_VELOCITY_Z);
    player_store(dst+8,z+fc_horizontal_drag(vz,force.drag));
    return player_word(dst+4);
}

void fc_guest_walk_request(void) {
    uint32_t sp=g_esp,actor=MEM32(sp+4),dst=MEM32(sp+16);
    MEM32(sp-4)=g_ebp; MEM32(sp-24)=g_ebx;
    MEM32(sp-28)=g_esi; MEM32(sp-32)=g_edi;
    g_ebp=sp-4; g_ebx=actor; g_esi=dst;
    requested_force(sp,actor,dst,1);
    surface_force(actor,dst);
    player_call(FC_ENTRY(fc_guest_player_distance),sp-44,2,actor,dst,0,0);
    uint32_t state=player_word(actor+PC_ACTOR_PLAYER);
    int airborne=player_byte(actor+PC_MOTION_FLAGS)&FC_WALK_AIRBORNE;
    uint32_t action=airborne?0:player_byte(actor+PC_MOTION_MODE);
    uint32_t y=(airborne || fc_unsupported_action(action))?air_force(sp,state,dst):
               ground_force(sp,actor,state,dst,action);
    g_eax=y-0x9800u;
    player_store(dst+4,g_eax);
    player_add(y,0u-0x9800u);
    g_edi=MEM32(sp-32); g_esi=MEM32(sp-28);
    g_ebx=MEM32(sp-24); g_ebp=MEM32(sp-4);
    g_esp=sp+4;
}

static const FcGeometry impulse_vectors={player_word,player_store};

/* Both walk_drive and hover_velocity add queued contact force even
   with zero requested speed. A nonzero result suppresses idle braking. */
void fc_guest_pending_impulse(void) {
    uint32_t sp=g_esp,actor=MEM32(sp+4);
    MEM32(sp-4)=g_ebp;
    MEM32(sp-8)=g_esi;
    MEM32(sp-12)=g_edi;

    /* The original player record owns both vectors for this entire
       call. A zero push returns before sampling any motion flags. */
    uint32_t state=player_word(actor+PC_ACTOR_PLAYER);
    uint32_t pending=state+PC_PLAYER_PUSH_X;
    uint32_t velocity=state+PC_PLAYER_VELOCITY_X;
    uint32_t x=player_word(pending);
    if (!x && !player_word(pending+4) && !player_word(pending+8)) {
        g_eax=g_edx=0;
        g_ecx=actor;
        player_test(0);
        g_esp=sp+4;
        return;
    }
    if (player_byte(actor+PC_MOTION_FLAGS)&FC_WALK_AIRBORNE)
        fc_impulse_airborne(&impulse_vectors,pending,x);

    /* A push store may alias the player link. Only the reduction gate
       uses the fresh record. A nonzero form skips the surface read. */
    uint32_t live=player_word(actor+PC_ACTOR_PLAYER);
    int reduced=player_byte(live+PC_PLAYER_FORM) || player_byte(live+PC_PLAYER_SURFACE_FACTOR);
    uint32_t force=MEM32(sp+8);
    g_ebp=pending;
    g_esi=state+PC_PLAYER_SUPPORT_HISTORY;
    g_eax=force;
    g_ecx=reduced;
    for (unsigned offset=0;offset<12;offset+=4) {
        FcImpulseForce axis=fc_impulse_force(&impulse_vectors,pending+offset,force+offset,reduced);
        if (offset==4) g_edi=axis.sum;
        if (offset==8) {
            g_edx=axis.contribution;
            player_add(axis.before,axis.contribution);
        }
        player_store(force+offset,axis.sum);
    }

    /* Normalize the live push, project velocity onto it and subtract
       that component in place. Each child observes the previous stores. */
    player_call(FC_ENTRY(fc_guest_normalize),sp-20,1,pending,0,0,0);
    g_edi=velocity;
    player_call(FC_ENTRY(fc_guest_dot),sp-24,2,pending,velocity,0,0);
    player_sub(0,g_eax);
    g_eax=0u-g_eax;
    player_call(FC_ENTRY(fc_guest_advance),sp-32,4,velocity,pending,g_eax,velocity);

    FcImpulseZ z=fc_impulse_damp(&impulse_vectors,pending,velocity);
    g_ecx=z.remaining;
    player_store(velocity+8,g_ecx);
    g_edx=z.before>>31?7:0;
    player_sub(z.before,z.loss);
    g_eax=1;
    g_edi=MEM32(sp-12);
    g_esi=MEM32(sp-8);
    g_ebp=MEM32(sp-4);
    g_esp=sp+4;
}
