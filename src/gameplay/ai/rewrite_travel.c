/* Actor travel, capture and route following. Only the boundary uses
 * fixed PC addresses. Keep intermediate poses live across model calls. */
#include "native_travel.h"
#include "native_capture_policy.h"
#include "rewrite_capture_layout.h"
#include "rewrite_aircraft_layout.h"
#include "native_route_policy.h"
#include "rewrite_route_layout.h"
#include "math/native_vector.h"
#include "gameplay/actors/rewrite_actor_frame.h"

void fc_guest_modelrequest(void) {
    uint32_t sp=g_esp;
    g_edx=MEM32(sp+8);
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    g_eax=actor_byte(g_esi+0x15e);
    player_sub(g_eax,g_edx);
    if (g_eax!=g_edx) {
        g_ecx=actor_byte(g_esi+0x164);
        actor_store8(g_esi+0x15e,g_edx);
        g_eax=g_edx==g_ecx;
        actor_store8(g_esi+0x162,g_eax);
        if (g_edx==58) {
            player_sub(g_edx,58);
            actor_call(0x41b435,FC_ENTRY(fc_guest_rng_draw_primary),sp-8,0);
            g_ecx=10;
            g_edx=fc_travel_clip(g_eax);
            g_eax/=10;
            if (fc_travel_clear(g_edx)) actor_store(g_esi+0x74,0);
        }
        player_add(g_esi,200);
        g_esi+=200;
        MEM32(sp-8)=1;
        MEM32(sp-12)=1;
        MEM32(sp-16)=g_edx;
        MEM32(sp-20)=g_esi;
        actor_call(0x41b477,FC_ENTRY(fc_guest_clip_select),sp-24,4);
    }
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

static void travel_pose(uint32_t sp,uint32_t yaw) {
    g_edi=g_esi+44;
    g_eax=yaw&4095;
    player_flags(FK_TEST,yaw,4095,0);
    MEM32(sp-20)=g_edi;
    MEM32(sp-24)=0;
    MEM32(sp-28)=0;
    MEM32(sp-32)=g_eax;
    actor_store16(g_esi+348,g_eax);
    actor_call(0x41b83a,FC_ENTRY(fc_guest_worldbasis),sp-36,4);

    uint32_t phase=actor_i16(g_esi+112);
    g_edx=actor_word(g_esi+40);
    g_ebx=g_esi+40;
    player_shift(phase<<4,(phase>>28)&1);
    MEM32(sp-20)=g_esi+92;
    g_eax=actor_word(g_edx+52);
    g_ecx=(phase<<4)+g_eax+8;
    MEM32(sp-24)=g_ecx;
    MEM32(sp-28)=g_edi;
    actor_call(0x41b85c,FC_ENTRY(fc_guest_model_point),sp-32,3);

    g_eax=g_esi+120;
    for (unsigned i=0;i<3;i++) {
        uint32_t value=actor_word(g_esi+68+i*4);
        actor_store(g_eax+i*4,value);
        if (i<2) g_ecx=value;
        else g_edx=value;
    }
}

static void travel_animation(uint32_t sp) {
    g_eax=actor_byte(g_esi+359);
    player_test(0);
    MEM32(sp-20)=g_eax;
    MEM32(sp-24)=g_esi;
    actor_call(0x41b88e,FC_ENTRY(fc_guest_modelrequest),sp-28,2);
    g_ecx=g_esi+200;
    MEM32(sp-20)=0;
    MEM32(sp-24)=g_ebp;
    MEM32(sp-28)=g_ecx;
    MEM32(sp-32)=g_esi;
    actor_call(0x41b8a1,FC_ENTRY(fc_guest_clip_step),sp-36,4);
    g_edx=actor_i16(g_esi+212);
    MEM32(sp-20)=g_edx;
    MEM32(sp-24)=g_ebx;
    actor_call(0x41b8b2,FC_ENTRY(fc_guest_frame_bounds),sp-28,2);
}

void fc_guest_turnstep(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_ebp;
    MEM32(sp-12)=g_esi;
    MEM32(sp-16)=g_edi;
    g_esi=MEM32(sp+4);
    g_ebx=actor_i16(g_esi+348);
    g_ebp=MEM32(sp+12);
    FcTravelTurn turn=fc_travel_turn(g_ebx,MEM32(sp+8),g_ebp);
    g_ecx=turn.difference;
    g_eax=turn.distance;
    g_edx=0u-(turn.difference>>31);
    player_sub(turn.distance,64);
    if ((int32_t)turn.distance>64) {
        g_ecx=turn.difference&4095;
        if (g_ecx>2048) g_ecx-=4096;
        g_edx=(int32_t)g_ecx<0?0u-g_ecx:g_ecx;
        travel_pose(sp,turn.raw);
        uint32_t frozen=actor_byte(g_esi+354);
        g_eax=actor_al(g_eax,frozen);
        player_flags(FK_NARROW(FK_TEST,24),frozen<<24,frozen<<24,0);
        if (!frozen) travel_animation(sp);
    }
    g_edi=MEM32(sp-16);
    g_esi=MEM32(sp-12);
    g_ebp=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

static void travel_compact(uint32_t sp,uint32_t site) {
    g_ecx=MEM32(sp+8);
    MEM32(sp-20)=g_ebx;
    MEM32(sp-24)=g_ecx;
    actor_call(site,FC_ENTRY(fc_guest_remove_pair),sp-28,2);
}

/* The two mode ranges share a command but leave different slots in EDX. */
static unsigned travel_slot(FcRouteCommand command,uint32_t code) {
    switch (command) {
    case FC_ROUTE_MODE: return code>=10;
    case FC_ROUTE_HOLD: return 2;
    case FC_ROUTE_GATE: return 3;
    case FC_ROUTE_SPEED: return 4;
    default: return 5;
    }
}

/* Consumed commands shift the next pair into the same slot.
 * Unknown commands survive and advance the queue cursor. */
static void travel_queue(uint32_t sp,FcRouteCommand cmd) {
    for (;;) {
        if (cmd==FC_ROUTE_COMMAND) {
            g_edi=g_ecx-1;
            g_eax=actor_byte(g_ebp+1);
            cmd=fc_route_command(g_ecx);
            if (g_edi<22) {
                g_edx=travel_slot(cmd,g_ecx);
                FC_SWITCH(0x44026c+4*g_edx);
            }
        }
        switch (cmd) {
        case FC_ROUTE_MODE:
            g_edx=actor_word(g_esi+PC_ROUTE_FLAGS);
            g_edx=fc_route_set_mode(g_edx,g_ecx-1);
            player_test(g_edx);
            actor_store(g_esi+PC_ROUTE_FLAGS,g_edx);
            actor_store16(g_esi+PC_ROUTE_SELECTOR,g_eax);
            travel_compact(sp,0x440180);
            break;
        case FC_ROUTE_HOLD:
            if (!g_eax) {
                g_eax=actor_word(g_esi+PC_ROUTE_FLAGS)|FC_ROUTE_STOP;
                player_flags(FK_NARROW(FK_TEST,24),g_eax<<24,g_eax<<24,0);
                actor_store(g_esi+PC_ROUTE_FLAGS,g_eax);
                g_eax=MEM32(sp+8);
                actor_store(g_eax+PC_VEHICLE_SPEED,0);
                travel_compact(sp,0x4401ab);
            } else {
                g_eax=actor_word(g_esi+PC_ROUTE_FLAGS);
                uint32_t speed=actor_half(g_esi+PC_ROUTE_SPEED);
                player_flags(FK_NARROW(FK_TEST,24),g_eax<<24,0xbf000000,0);
                g_eax&=~(uint32_t)FC_ROUTE_STOP;
                actor_store16(g_esi+PC_ROUTE_TARGET_SPEED,speed);
                actor_store(g_esi+PC_ROUTE_FLAGS,g_eax);
                travel_compact(sp,0x4401cb);
            }
            break;
        case FC_ROUTE_GATE: {
            unsigned close=g_ecx==21;
            uint32_t graph=actor_word(g_esi+PC_ROUTE_GRAPH);
            g_edx=close?3*g_eax:graph;
            g_eax=pc_route_node(graph,g_eax)+PC_NODE_LINKS;
            uint32_t flags=actor_byte(g_eax);
            if (close) {
                flags|=FC_NODE_CLOSED;
                player_flags(FK_NARROW(FK_TEST,24),flags<<24,flags<<24,0);
            } else {
                player_flags(FK_NARROW(FK_TEST,24),flags<<24,0xfd000000,0);
                flags&=~(uint32_t)FC_NODE_CLOSED;
            }
            actor_store8(g_eax,flags);
            travel_compact(sp,close?0x4401f2:0x440214);
            break;
        }
        case FC_ROUTE_SPEED: {
            uint32_t rate=fc_route_rate(g_eax);
            g_edx=rate>>4;
            g_eax=0;
            player_shift(g_edx,(rate>>3)&1);
            actor_store16(g_esi+PC_ROUTE_SPEED,g_edx);
            travel_compact(sp,0x440245);
            break;
        }
        case FC_ROUTE_SKIP:
            ++g_ebx;
            g_ebp+=2;
            break;
        default:break;
        }
        player_sub(g_ebx,4);
        if ((int32_t)g_ebx>=4) break;
        g_ecx=actor_byte(g_ebp);
        player_test(g_ecx);
        if (!g_ecx) break;
        cmd=FC_ROUTE_COMMAND;
    }
    g_edi=MEM32(sp-16);
    g_esi=MEM32(sp-12);
    g_ebp=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_routecommand(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+8)+PC_ACTOR_INBOX;
    g_ecx=actor_byte(g_eax);
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_ebp;
    MEM32(sp-12)=g_esi;
    MEM32(sp-16)=g_edi;
    player_test(g_ecx);
    if (!g_ecx) { g_esp=sp+4;return; }
    g_esi=MEM32(sp+4);
    g_ebp=g_eax;
    g_ebx=0;
    travel_queue(sp,FC_ROUTE_COMMAND);
}

void fc_guest_resume_routecommand_0(void) { travel_queue(g_esp+16,FC_ROUTE_COMMAND); }
void fc_guest_resume_routecommand_1(void) { travel_queue(g_esp+16,FC_ROUTE_MODE); }
void fc_guest_resume_routecommand_2(void) { travel_queue(g_esp+16,FC_ROUTE_HOLD); }
void fc_guest_resume_routecommand_3(void) { travel_queue(g_esp+16,FC_ROUTE_GATE); }
void fc_guest_resume_routecommand_4(void) { travel_queue(g_esp+16,FC_ROUTE_SPEED); }
void fc_guest_resume_routecommand_5(void) { travel_queue(g_esp+16,FC_ROUTE_SKIP); }
void fc_guest_resume_routecommand_6(void) { travel_queue(g_esp+16,FC_ROUTE_NEXT); }

/* At a shared node the nearer actor takes the impulse. At a junction
 * the direction of the link decides which vehicle is in front. */
static void travel_exchange(void) {
    g_edi=actor_lo(g_edi,actor_half(g_edx+288));
    g_ecx=actor_lo(g_ecx,actor_half(g_eax+288));
    int swap;
    if ((uint16_t)g_edi==(uint16_t)g_ecx) {
        uint32_t other=actor_i16(g_edx+252)<<8;
        other-=actor_word(g_edx+248);
        g_ebp=actor_i16(g_eax+252)<<8;
        g_ebp-=actor_word(g_eax+248);
        swap=(int32_t)other<(int32_t)g_ebp;
    } else swap=actor_half(g_edx+292)==(uint16_t)g_ecx;
    if (swap) {
        g_esi=g_eax;
        g_eax=g_edx;
    }
    g_ecx=actor_lo(g_ecx,actor_half(g_esi+288));
    g_edi=actor_lo(g_edi,actor_half(g_eax+288));
    if ((uint16_t)g_ecx!=(uint16_t)g_edi && actor_half(g_eax+292)!=(uint16_t)g_ecx) return;

    uint32_t impulse=actor_word(g_esi+132);
    g_edi=actor_word(g_eax+132);
    g_ecx=g_edi+fc_shift_signed(impulse,1);
    actor_store(g_eax+132,g_ecx);
    g_edi=actor_i16(g_eax+268)<<1;
    if ((int32_t)g_ecx>(int32_t)g_edi) {
        g_ecx=actor_i16(g_eax+268)<<1;
        actor_store(g_eax+132,g_ecx);
    }
    actor_store16(g_eax+284,0u-300);
    /* The other vehicle may alias the first. Read its current impulse. */
    g_ecx=fc_shift_signed(actor_word(g_esi+132),1);
    actor_store(g_esi+132,g_ecx);
    actor_store16(g_esi+284,300);
}

void fc_guest_encounter(void) {
    uint32_t sp=g_esp;
    actor_save(sp);
    g_eax=MEM32(sp+8);
    g_ebx=actor_word(g_eax+280);
    MEM32(sp+8)=g_ebx;
    g_ecx=g_ebx&0xc0000000u;
    if (g_ecx==0x40000000u) {
        actor_store16(g_eax+28,65535);
        actor_store(g_eax+280,g_ebx|0xc0000000u);
    }
    g_esi=g_edx=MEM32(sp+12);
    player_flags(FK_NARROW(FK_TEST,24),g_ebx<<24,8u<<24,0);
    int forward=(g_ebx&8)!=0;
    if (!forward) {
        uint32_t flags=actor_word(g_edx+36);
        player_flags(FK_TEST,flags,0x80000000u,0);
        forward=!(flags>>31);
    }
    if (!forward) {
        if (!(g_ebx&64) && (int32_t)actor_i16(g_edx+284)>=0) travel_exchange();
        player_flags(FK_NARROW(FK_TEST,24),g_ebx<<24,128u<<24,0);
        forward=(g_ebx&128)!=0;
    }
    if (forward) {
        MEM32(sp-20)=g_ecx=MEM32(sp+16);
        MEM32(sp-24)=g_edx;
        MEM32(sp-28)=g_eax;
        MEM32(sp-32)=g_edx=MEM32(sp+4);
        actor_call(0x4248de,FC_ENTRY(fc_guest_common_actor_method),sp-36,4);
    }
    actor_return(sp);
}

/* The pad router has already tested eligibility. The boundary also
 * accepts direct calls and rechecks the live mode before any geometry. */
static void grant_touch(uint32_t sp,unsigned mode,FcGrant grant) {
    g_esi=MEM32(sp+8);
    uint32_t x=actor_word(g_edi+PC_CAPTURE_X);
    uint32_t z=actor_word(g_edi+PC_CAPTURE_Z);
    x-=actor_word(g_esi+PC_CAPTURE_X);
    z-=actor_word(g_esi+PC_CAPTURE_Z);
    FcApproximation planar=fc_distance2(x,z);
    g_edx=planar.major+planar.correction;
    if (grant.action==FC_GRANT_OPEN) {
        g_ecx=fc_capture_radius(actor_i16(g_edi+PC_GRANT_TRIGGER),0);
        g_eax=actor_word(g_esi+PC_CAPTURE_RADIUS);
    } else {
        g_ecx=actor_word(g_esi+PC_CAPTURE_RADIUS);
        g_eax=actor_word(g_edi+PC_CAPTURE_RADIUS);
    }
    g_ecx+=g_eax;
    player_sub(g_edx,g_ecx);
    if (!fc_capture_limit(FC_CAPTURE_PAD,g_edx,g_ecx).inside) return;
    uint32_t y=actor_word(g_edi+PC_CAPTURE_Y);
    y-=actor_word(g_esi+PC_CAPTURE_Y);
    FcApproximation gap=fc_distance2(g_edx,y);
    g_ebp=gap.minor;
    g_edx=gap.major;
    g_eax=gap.major+gap.correction;
    player_sub(g_eax,g_ecx);
    if (!fc_capture_limit(FC_CAPTURE_PAD,g_eax,g_ecx).inside) return;

    g_ebx=mode;
    if (grant.action==FC_GRANT_START_TIMER) {
        g_eax=0;
        actor_store8(g_edi+PC_GRANT_MODE,grant.next);
        actor_store16(g_edi+PC_GRANT_TIMER,grant.timer);
        uint32_t type=actor_byte(g_esi+PC_ACTOR_CLASS);
        player_flags(FK_NARROW(FK_CMP,24),type<<24,FC_CLASS_PLAYER_PROXY<<24,
                     type<FC_CLASS_PLAYER_PROXY);
        /* A null proxy owner is stored, unlike capturepoint admission. */
        if (type==FC_CLASS_PLAYER_PROXY) g_esi=actor_word(g_esi+PC_PROXY_OWNER);
        actor_store(g_edi+PC_GRANT_ACTOR,g_esi);
    } else {
        player_sub(0,0);
        g_eax=g_edi+PC_GRANT_CLIP;
        MEM32(sp-20)=1;
        MEM32(sp-24)=1;
        MEM32(sp-28)=1;
        MEM32(sp-32)=g_eax;
        actor_call(0x41efba,FC_ENTRY(fc_guest_clip_select),sp-36,4);
        actor_store8(g_edi+PC_GRANT_MODE,grant.next);
    }
}

void fc_guest_capturegrant(void) {
    uint32_t sp=g_esp;
    actor_save(sp);
    g_edi=MEM32(sp+4);
    g_ebx=actor_al(g_ebx,actor_byte(g_edi+PC_GRANT_MODE));
    MEM8(sp+4)=(uint8_t)g_ebx;
    unsigned mode=(uint8_t)g_ebx;
    FcGrant grant=fc_grant_contact(mode);
    if (grant.action==FC_GRANT_IGNORE)
        player_flags(FK_NARROW(FK_CMP,24),mode<<24,FC_GRANT_READY<<24,mode<FC_GRANT_READY);
    else grant_touch(sp,mode,grant);
    actor_return(sp);
}

/* Same-route contacts compare remaining progress. On unrelated links,
 * leave the short retry timer instead of copying the other speed. */
static void follow_vehicle(void) {
    g_edx=actor_word(g_ebx+220);
    g_eax=actor_word(g_esi+220);
    if (g_edx==g_eax) {
        g_ecx=actor_lo(g_ecx,actor_half(g_ebx+288));
        g_eax=actor_lo(g_eax,actor_half(g_esi+288));
        if ((uint16_t)g_ecx==(uint16_t)g_eax) {
            g_eax=actor_i16(g_ebx+252)<<8;
            g_ecx=actor_i16(g_esi+252)<<8;
            g_eax-=actor_word(g_ebx+248);
            g_ecx-=actor_word(g_esi+248);
            player_sub(g_eax,g_ecx);
            if ((int32_t)g_eax>=(int32_t)g_ecx) return;
        } else if ((uint16_t)g_eax!=actor_half(g_ebx+292)) {
            uint32_t previous=actor_half(g_esi+290);
            if (previous!=(uint16_t)g_ecx) {
                fc_frame_cmp16(previous,g_ecx);
                actor_store16(g_esi+284,1);
                return;
            }
        }
    }
    g_eax=fc_shift_signed(actor_word(g_ebx+132),1);
    g_ecx=actor_lo(g_ecx,actor_half(g_esi+268));
    actor_store16(g_esi+270,g_eax);
    if ((int16_t)g_eax>(int16_t)g_ecx) actor_store16(g_esi+270,g_ecx);
    actor_store16(g_esi+284,300);
    uint32_t delay=actor_half(g_ebx+284);
    fc_frame_cmp16(delay,0);
    if ((int16_t)delay>0) actor_store16(g_ebx+284,1);
}

static void follow_block(void) {
    if ((int32_t)g_eax>=0xf600 && (int32_t)g_ecx<0x4000) {
        uint32_t kind=actor_byte(g_esi+22);
        if (kind==26) {
            uint32_t limit=actor_i16(g_esi+268);
            actor_store16(g_esi+284,300);
            g_edx=actor_lo(g_edx,fc_shift_signed(limit,2));
            /* Align sign and zero to the 16-bit result. PF uses DL. */
            player_shift(g_edx<<16,(limit>>1)&1);
            g_flag_a=(g_flag_a&~4u)|(recomp_parity8((uint8_t)g_edx)<<2);
            actor_store16(g_esi+270,g_edx);
        } else {
            actor_store16(g_esi+270,0);
            actor_store16(g_esi+284,300);
            player_flags(FK_NARROW(FK_CMP,24),kind<<24,26u<<24,kind<26);
        }
        return;
    }
    g_eax=fc_shift_signed(actor_word(g_esi+132),1);
    g_ecx=actor_lo(g_ecx,fc_shift_signed(actor_i16(g_esi+268),2));
    player_add(g_eax,g_ecx);
    g_eax+=g_ecx;
    actor_store16(g_esi+284,300);
    actor_store16(g_esi+270,g_eax);
}

static void follow_decision(void) {
    if ((int32_t)g_eax<=0xf600) {
        uint32_t separation=actor_half(g_esi+144);
        fc_frame_cmp16(separation,0x2000);
        if ((int16_t)separation>=0x2000) return;
        player_sub(g_eax,0x8000);
        if ((int32_t)g_eax<=0x8000) return;
    }
    if (actor_word(g_ebx+36)>>31) follow_vehicle();
    else follow_block();
}

static void follow_project(uint32_t sp) {
    g_ebx=actor_word(g_esi+136);
    uint32_t x=actor_word(g_esi+92);
    g_edi=actor_word(g_esi+96);
    uint32_t z=actor_word(g_esi+100);
    MEM32(sp-24)=actor_word(g_ebx+92)-x;
    MEM32(sp-12)=g_ebx;
    uint32_t y=actor_word(g_ebx+96)-g_edi;
    MEM32(sp-20)=y;
    MEM32(sp-16)=actor_word(g_ebx+100)-z;
    g_edx=actor_i16(g_esi+108)<<4;
    g_ecx=actor_i16(g_ebx+108)<<4;
    g_eax=(y>>31?0u-y:y)+g_edx-g_ecx;
    player_sub(g_eax,0x1400);
    if ((int32_t)g_eax>0x1400) return;
    MEM32(sp-40)=g_edx=sp-24;
    MEM32(sp-44)=g_eax=g_esi+120;
    actor_call(0x424981,FC_ENTRY(fc_guest_dot),sp-48,2);
    MEM32(sp-40)=g_ecx=sp-24;
    MEM32(sp+8)=g_edi=g_eax;
    actor_call(0x424992,FC_ENTRY(fc_guest_length),sp-44,1);
    g_ecx=g_eax;

    FcFollowAlignment aim=fc_follow_alignment(g_edi,g_ecx);
    g_eax=aim.projection;
    if ((int32_t)g_ecx>=16) {
        g_edx=aim.product&0xffff0000u;
        if ((int32_t)g_edi>0) {
            g_edi=g_ecx>>1;
            MEM32(sp-8)=aim.denominator;
        } else {
            MEM32(sp-8)=g_edi=aim.scaled;
            MEM32(sp+8)=aim.denominator;
            g_ebx=MEM32(sp-12);
        }
    }
    follow_decision();
}

static void follow_return(uint32_t sp) {
    g_edi=MEM32(sp-36);
    g_esi=MEM32(sp-32);
    g_ebx=MEM32(sp-28);
    g_ebp=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_resume_followcontact_0(void) {
    follow_decision();
    follow_return(g_esp+36);
}

void fc_guest_followcontact(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebp;
    g_ebp=sp-4;
    MEM32(sp-28)=g_ebx;
    MEM32(sp-32)=g_esi;
    MEM32(sp-36)=g_edi;
    g_esi=MEM32(sp+8);
    uint32_t separation=actor_half(g_esi+144);
    g_eax=actor_word(g_esi+280);
    fc_frame_cmp16(separation,0x4000);
    if ((int16_t)separation<0x4000) {
        player_flags(FK_NARROW(FK_TEST,24),g_eax<<24,0x48000000,0);
        if (!(g_eax&0x48)) {
            g_eax&=0xc0000000u;
            player_sub(g_eax,0x40000000);
            if (g_eax!=0x40000000) follow_project(sp);
        }
    }
    follow_return(sp);
}

static int capture_actor(uint32_t sp) {
    uint32_t busy=actor_byte(g_esi+PC_CAPTURE_SIDE);
    g_eax=actor_al(g_eax,busy);
    player_flags(FK_NARROW(FK_TEST,24),busy<<24,busy<<24,0);
    if (busy) return 0;
    g_ebp=MEM32(sp+8);
    uint32_t first=actor_byte(g_esi+PC_CAPTURE_TEAMS);
    g_ebx=actor_al(g_ebx,first);
    MEM8(sp+4)=(uint8_t)first;
    uint32_t team=actor_byte(g_ebp+PC_ACTOR_TEAM);
    g_eax=actor_al(g_eax,team);
    if (team!=first) {
        uint32_t second=actor_byte(g_esi+PC_CAPTURE_TEAMS+1);
        player_flags(FK_NARROW(FK_CMP,24),team<<24,second<<24,team<second);
        if (team!=second) return 0;
    }
    uint32_t kind=actor_byte(g_ebp+PC_ACTOR_CLASS);
    g_eax=actor_al(g_eax,kind);
    enum FcCaptureAdmission path=fc_capture_admission(kind);
    if (path==FC_CAPTURE_DIRECT || path==FC_CAPTURE_FLAT) return 1;
    if (path==FC_CAPTURE_CHECK_OWNER) {
        g_ebp=actor_word(g_ebp+PC_PROXY_OWNER);
        MEM32(sp+8)=g_ebp;
        player_test(g_ebp);
        if (!g_ebp) return 0;
    } else if (path==FC_CAPTURE_REJECT) {
        player_flags(FK_NARROW(FK_CMP,24),kind<<24,FC_CLASS_CAPTAIN<<24,
                     kind<FC_CLASS_CAPTAIN);
        return 0;
    }

    /* Both player paths need an unblocked live slot. The two slots
     * end immediately before the captain pointer. */
    for (g_ecx=PC_PLAYER_ACTORS;g_ecx<PC_CAPTAIN_ACTOR;g_ecx+=4) {
        g_eax=actor_word(g_ecx);
        if (!g_eax) continue;
        g_edx=actor_lo(g_edx,actor_half(g_ebp+PC_ACTOR_NUMBER));
        if (fc_capture_number(g_edx).slot!=actor_half(g_eax+PC_ACTOR_NUMBER)) continue;
        g_eax=actor_word(g_eax+PC_ACTOR_PLAYER);
        g_edx=actor_word(g_eax+PC_CAPTURE_PLAYER_BLOCK);
        if (!g_edx) return 1;
    }
    player_sub(g_ecx,PC_CAPTAIN_ACTOR);
    return 0;
}

static int capture_inside(void) {
    uint32_t x=actor_word(g_esi+PC_CAPTURE_X);
    x-=actor_word(g_ebp+PC_CAPTURE_X);
    uint32_t z=actor_word(g_ebp+PC_CAPTURE_Z);
    z=actor_word(g_esi+PC_CAPTURE_Z)-z;
    FcApproximation flat=fc_distance2(x,z);
    g_ecx=flat.major+flat.correction;
    uint32_t reach=actor_word(g_ebp+PC_CAPTURE_RADIUS);
    g_edx=fc_capture_radius(actor_i16(g_esi+PC_CAPTURE_TRIGGER),0);
    g_edi=reach+g_edx;
    player_sub(g_ecx,g_edi);
    FcCaptureLimit limit=fc_capture_limit(FC_CAPTURE_POINT,g_ecx,g_edi);
    g_eax=limit.difference;
    if (!limit.inside) return 0;
    /* Check the resolved actor's class again. Class 37 ignores altitude. */
    if (fc_capture_admission(actor_byte(g_ebp+PC_ACTOR_CLASS))!=FC_CAPTURE_FLAT) {
        uint32_t y=actor_word(g_esi+PC_CAPTURE_Y);
        y-=actor_word(g_ebp+PC_CAPTURE_Y);
        FcApproximation full=fc_distance2(y,g_ecx);
        g_edx=full.minor;
        g_ecx=full.major;
        uint32_t distance=full.major+full.correction;
        player_sub(distance,g_edi);
        limit=fc_capture_limit(FC_CAPTURE_POINT,distance,g_edi);
        g_eax=limit.difference;
    }
    return limit.inside;
}

static void capture_colors(void) {
    uint32_t a=g_esi;
    uint32_t pair=actor_word(a+PC_CAPTURE_PAIR);
    g_edx=actor_byte(g_ebp+PC_ACTOR_TEAM);
    FcCaptureOwner owner=fc_capture_owner((uint8_t)g_ebx,g_edx);
    actor_store8(a+PC_ACTOR_TEAM,g_edx);
    actor_store8(a+PC_CAPTURE_SIDE,owner.side);
    actor_store8(pair+PC_ACTOR_TEAM,g_edx);
    actor_store8(a+PC_CAPTURE_SELECTOR_A,4);
    actor_store8(a+PC_CAPTURE_SELECTOR_B,4);
    uint32_t other=actor_byte(a+PC_CAPTURE_TEAMS+owner.opponent);
    actor_store16(a+PC_CAPTURE_OPPONENT_A,other);
    actor_store16(a+PC_CAPTURE_OPPONENT_B,other);
    actor_store8(a+PC_ACTOR_BYTE_35,actor_byte(a+PC_CAPTURE_BYTE35+owner.index));
    for (unsigned j=0;j<2;j++) {
        uint32_t step=actor_byte(a+PC_CAPTURE_ROUTE_STEPS+j);
        uint32_t value=actor_byte(a+PC_ACTOR_ROUTE_FIRST+j);
        pair=actor_word(a+PC_CAPTURE_PAIR);
        if (!j) g_edi=pair;
        g_ebx=fc_capture_route(owner,value,step);
        actor_store8(a+PC_ACTOR_ROUTE_FIRST+j,g_ebx);
        actor_store8(pair+PC_ACTOR_ROUTE_FIRST+j,g_ebx);
    }
    actor_store(a+PC_ACTOR_FLAGS,actor_word(a+PC_ACTOR_FLAGS)&~1u);
}

static void capture_cpu(unsigned points) {
    uint32_t scores=actor_word(PC_SESSION);
    uint32_t counter=pc_capture_counter(scores,PC_SESSION_POINTS,1);
    g_edi=actor_word(counter)+points;
    actor_store(counter,g_edi);
    scores=actor_word(PC_SESSION);
    counter=pc_capture_counter(scores,PC_CAPTURE_TOTALS,1);
    actor_store(counter,actor_word(counter)+points);
    g_edx=actor_word(PC_CAPTAIN_ACTOR);
    uint32_t stats=actor_word(g_edx+PC_ACTOR_CAPTAIN_STATE);
    actor_store16(stats+PC_CPU_CAPTURE_COUNT,actor_half(stats+PC_CPU_CAPTURE_COUNT)+1);
    g_ecx=actor_word(actor_word(PC_CAPTAIN_ACTOR)+PC_ACTOR_CAPTAIN_STATE);
    actor_store16(g_ecx+PC_CAPTAIN_COUNTDOWN,0);
    if (!g_ebp) return;
    g_edx=fc_capture_number(actor_half(g_ebp+PC_ACTOR_NUMBER)).captain;
    uint32_t cpu=actor_word(PC_CAPTAIN_ACTOR);
    if (g_edx==actor_half(cpu+PC_ACTOR_NUMBER)) {
        /* Sky Captain took the point in person. Script global 56 holds
           one pending event, so another writer can replace it before a
           mission check. Event 6 can lead to EX_SPEECH in the PA scripts. */
        g_ecx=actor_word(PC_SESSION);
        actor_store(g_ecx+PC_SESSION_EVENT,FC_CAPTURE_PERSONAL_EVENT);
    }
}

/* Only player slots load the actor into EDI and team into ECX.
 * A missing player still clears EDI. */
static int capture_team(void *context,enum FcCaptureRecipient recipient) {
    uint32_t slot=((const uint32_t *)context)[recipient];
    uint32_t actor=actor_word(slot);
    if (recipient==FC_CAPTURE_CAPTAIN)
        return actor?(int)actor_byte(actor+PC_ACTOR_TEAM):FC_CAPTURE_NO_TEAM;
    g_edi=actor;
    if (!g_edi) return FC_CAPTURE_NO_TEAM;
    g_ecx=actor_byte(g_edi+PC_ACTOR_TEAM);
    return (int)g_ecx;
}

static void capture_credit(void *context,enum FcCaptureRecipient recipient,unsigned points) {
    if (recipient==FC_CAPTURE_CAPTAIN) {
        capture_cpu(points);
        return;
    }
    uint32_t slot=((const uint32_t *)context)[recipient];
    uint32_t data=actor_word(g_edi+PC_ACTOR_PLAYER);
    uint32_t scores=actor_word(PC_SESSION);
    uint32_t counter=pc_capture_counter(scores,PC_SESSION_POINTS,actor_i8(data+PC_PLAYER_INDEX));
    g_edi=actor_word(counter)+points;
    actor_store(counter,g_edi);
    uint32_t actor=actor_word(slot);
    g_edi=actor_word(PC_SESSION);
    data=actor_word(actor+PC_ACTOR_PLAYER);
    counter=pc_capture_counter(g_edi,PC_CAPTURE_TOTALS,actor_i8(data+PC_PLAYER_INDEX));
    g_ebx=actor_word(counter)+points;
    actor_store(counter,g_ebx);
    g_ecx=actor_word(actor_word(slot)+PC_ACTOR_PLAYER);
    actor_store16(g_ecx+PC_PLAYER_CAPTURE_COUNT,actor_half(g_ecx+PC_PLAYER_CAPTURE_COUNT)+1);
}

static void capture_script(uint32_t sp) {
    g_eax=actor_word(g_esi+PC_CAPTURE_SCRIPT);
    player_test(g_eax);
    if (!g_eax) return;
    uint32_t op=actor_byte(g_eax);
    player_flags(FK_NARROW(FK_CMP,24),op<<24,0,0);
    if (!op) return;
    /* The class 36 script requires this bit set. The separate trigger
     * grant callback later in the pad timer tests it clear. */
    uint32_t flags=actor_word(g_esi+PC_ACTOR_FLAGS);
    player_flags(FK_TEST,flags,FC_CAPTURE_SCRIPT_FLAG,0);
    if (!(flags&FC_CAPTURE_SCRIPT_FLAG)) return;
    uint32_t id=actor_lo(g_edx,actor_half(g_ebp+PC_ACTOR_NUMBER));
    g_edx=fc_capture_number(id).script;
    player_flags(FK_TEST,id,FC_CAPTURE_SCRIPT_MASK,0);
    MEM32(sp-20)=g_esi;
    MEM32(sp-24)=g_edx;
    MEM32(sp-28)=0;
    MEM32(sp-32)=g_eax;
    actor_call(0x41cc76,FC_ENTRY(fc_guest_mission_expression),sp-36,4);
}

void fc_guest_capturepoint(void) {
    uint32_t sp=g_esp;
    actor_save(sp);
    g_esi=MEM32(sp+4);
    if (capture_actor(sp) && capture_inside()) {
        capture_colors();
        /* Cache only the addresses of the slots. Actors can be replaced. */
        uint32_t slots[]={
            [FC_CAPTURE_FIRST]=pc_order_player(0), [FC_CAPTURE_SECOND]=pc_order_player(1),
            [FC_CAPTURE_CAPTAIN]=PC_CAPTAIN_ACTOR
        };
        FcCaptureScoring scoring={slots,capture_team,capture_credit};
        fc_capture_score(&scoring,actor_word(PC_PLAYER_COUNT),g_edx);
        capture_script(sp);
    }
    actor_return(sp);
}

/* Service commands first. A ground vehicle then enters
   fc_guest_routedrive with the resulting flags and the same elapsed time. */
void fc_guest_routebranch(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    g_esi=MEM32(sp+4);
    g_edi=MEM32(sp+12);
    uint32_t command=actor_byte(g_edi+PC_ACTOR_INBOX);
    g_eax=actor_al(g_eax,command);
    if (command) {
        player_flags(FK_NARROW(FK_TEST,24),command<<24,command<<24,0);
        MEM32(sp-12)=g_edi;
        MEM32(sp-16)=g_esi;
        actor_call(0x4400d3,FC_ENTRY(fc_guest_routecommand),sp-20,2);
    }
    uint32_t flags=actor_byte(g_esi+PC_ROUTE_FLAGS);
    if (fc_route_motion(flags)==FC_ROUTE_DRIVE) {
        player_flags(FK_NARROW(FK_TEST,24),flags<<24,FC_ROUTE_VERTICAL<<24,0);
        MEM32(sp-12)=g_edi;
        MEM32(sp-16)=g_eax=MEM32(sp+8);
        MEM32(sp-20)=g_esi;
        actor_call(0x4400e8,FC_ENTRY(fc_guest_routedrive),sp-24,3);
    } else {
        uint32_t height=actor_half(g_esi+PC_ROUTE_HEIGHT);
        if ((int16_t)height>0) {
            player_flags(FK_NARROW(FK_CMP,16),height<<16,0,0);
            MEM32(sp-12)=g_edi;
            MEM32(sp-16)=g_ecx=MEM32(sp+8);
            MEM32(sp-20)=g_esi;
            actor_call(0x440101,FC_ENTRY(fc_guest_routerise),sp-24,3);
            player_flags(FK_TEST,g_eax,255,0);
            g_eax&=255;
        } else player_test(g_eax=0);
    }
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

#include "gameplay/actors/rewrite_animated_layout.h"
#include "gameplay/actors/native_actorsvc.h"

static void travel_fall(uint32_t sp) {
    uint32_t tilt=actor_word(g_esi+176);
    actor_store8(g_esi+165,actor_byte(g_esi+165)|1);
    tilt=(tilt+g_edi*2)&4095;
    actor_store(g_esi+176,tilt);
    if (fc_drive_pitch(tilt)!=tilt) actor_store(g_esi+176,1000);
    uint32_t rate=actor_half(g_esi+170);
    uint32_t speed=actor_word(g_esi+172);
    uint32_t roll=(rate*g_edi+actor_half(g_esi+180))&65535;
    g_ecx=fc_shift_signed(g_edi,1);
    actor_store(g_esi+172,speed+g_ecx);
    g_edx=g_esi+80;
    g_eax=roll&4095;
    player_flags(FK_TEST,roll,4095,0);
    MEM32(sp-20)=0;
    MEM32(sp-24)=0;
    MEM32(sp-28)=0;
    MEM32(sp-32)=g_edx;
    actor_store16(g_esi+180,g_eax);
    actor_call(0x424dc6,FC_ENTRY(fc_guest_floorquery),sp-36,4);

    g_edi*=actor_word(g_esi+172);
    g_eax+=fc_shift_signed(actor_word(g_esi+104),1);
    g_ecx=actor_word(g_esi+84);
    g_edx=g_ecx-g_edi;
    if ((int32_t)g_edx<(int32_t)g_eax) {
        g_edi=g_ecx-g_eax;
        actor_store16(g_esi+28,65535);
        g_eax=actor_word(g_esi+280)|0xc0000000u;
        actor_store(g_esi+280,g_eax);
    }
    if (!g_ebx) {
        g_ecx-=g_edi;
        actor_store(g_esi+84,g_ecx);
    }
    g_edi=fc_shift_signed(g_edi,4);
    actor_store16(g_esi+258,actor_half(g_esi+258)-g_edi);
    g_ebx=2;
}

/* The route occupies part of the animated actor. fc_guest_routebranch
   updates its movement before the model pose and bounds are refreshed. */
void fc_guest_routecontact(void) {
    uint32_t sp=g_esp;
    actor_save(sp);
    uint32_t actor=g_esi=MEM32(sp+8);
    uint32_t elapsed=g_edi=MEM32(sp+12);
    MEM32(sp-20)=actor;
    MEM32(sp-24)=elapsed;
    MEM32(sp-28)=g_eax=actor+PC_ANIMATED_ROUTE;
    actor_call(0x424d35,FC_ENTRY(fc_guest_routebranch),sp-32,3);
    g_ebp=actor_word(g_esi+PC_ANIMATED_ROUTE_FLAGS);
    g_ecx=g_ebp&0xc0000000u;
    g_ebx=g_eax;
    if (g_ecx==FC_ROUTE_FALLING) travel_fall(sp);
    player_test(g_ebx);
    if (g_ebx) {
        if ((g_ebx&2) || (g_ebp&FC_ROUTE_REFRESH_POSE)) {
            if (g_ebx&2) player_flags(FK_NARROW(FK_TEST,24),g_ebx<<24,2u<<24,0);
            else player_flags(FK_TEST,g_ebp,FC_ROUTE_REFRESH_POSE,0);
            MEM32(sp-20)=g_esi;
            actor_call(0x424e2c,FC_ENTRY(fc_guest_vehiclepose),sp-24,1);
        }
        uint32_t pose=actor_i16(g_esi+PC_ANIMATED_MODEL_FRAME);
        g_edx=actor_word(g_esi+PC_ACTOR_MODEL);
        MEM32(sp-20)=g_esi+PC_ACTOR_BOUND_CENTER;
        g_esi+=PC_ACTOR_BASIS;
        g_eax=actor_word(g_edx+PC_MODEL_CONTACT_BOXES);
        g_ecx=(pose<<4)+g_eax+8;
        player_shift(pose<<4,(pose>>28)&1);
        MEM32(sp-24)=g_ecx;
        MEM32(sp-28)=g_esi;
        actor_call(0x424e52,FC_ENTRY(fc_guest_model_point),sp-32,3);
    }
    actor_return(sp);
}

/* The route owns the distance along the current link and two sets of
 * angles. +8 in the incoming argument area becomes the dirty mask
 * (position=1, facing=2). +4 and +12 are scratch once we have both
 * objects. Child calls can modify the graph and the current link. */
static void drive_return(uint32_t sp) {
    g_edi=MEM32(sp-20);
    g_esi=MEM32(sp-16);
    g_ebx=MEM32(sp-12);
    g_ebp=MEM32(sp-4);
    g_esp=sp+4;
}

static void drive_high_test(uint32_t value,unsigned mask) {
    player_flags(FK_NARROW(FK_TEST,24),(value>>8)<<24,mask<<24,0);
}

static void drive_timer(uint32_t sp) {
    uint32_t timer=actor_i16(g_esi+PC_ROUTE_TIMER);
    if (!timer) return;
    uint32_t left=(timer>>31?0u-timer:timer)-MEM32(sp+8);
    /* Reaching zero exactly ends the wait without restoring the rate. */
    if (left>>31) {
        uint32_t target;
        if (actor_word(g_esi+PC_ROUTE_FLAGS)&FC_ROUTE_TURN_SPEED) {
            uint32_t ratio=actor_i16(g_esi+PC_ROUTE_SPEED_FACTOR)<<4;
            uint32_t speed=actor_i16(g_esi+PC_ROUTE_SPEED);
            MEM32(sp+4)=ratio;
            MEM32(sp-8)=speed;
            target=fc_fixed_product(ratio,speed);
            g_edx=target&0xffff0000u;
        } else {
            target=actor_half(g_esi+PC_ROUTE_SPEED);
            g_edx=actor_lo(g_edx,target);
        }
        actor_store16(g_esi+PC_ROUTE_TARGET_SPEED,target);
        left=0;
    }
    if ((int16_t)actor_half(g_esi+PC_ROUTE_TIMER)<0) left=0u-left;
    actor_store16(g_esi+PC_ROUTE_TIMER,left);
}

/* This tick's motion uses the target left by the preceding update or
   timer. A running timer prevents acceleration but still permits braking. */
static uint32_t drive_speed(uint32_t route,uint32_t actor,uint32_t elapsed) {
    FcDriveSpeed speed;
    speed.target=(int16_t)actor_half(route+PC_ROUTE_TARGET_SPEED);
    speed.actual=(int32_t)actor_word(actor+PC_VEHICLE_SPEED);
    uint32_t velocity=(uint32_t)speed.actual;
    if (speed.actual>speed.target ||
        (speed.actual<speed.target && !actor_half(route+PC_ROUTE_TIMER))) {
        unsigned rate=speed.actual>speed.target?PC_ROUTE_DECEL:PC_ROUTE_ACCEL;
        FcDriveStep change=fc_drive_step(actor_i16(route+rate),elapsed);
        g_edx=change.bias;
        velocity=fc_drive_adjust(speed,change.step);
    }
    actor_store(actor+PC_VEHICLE_SPEED,velocity);
    return velocity*elapsed;
}

/* An unheld target below one eighth of base speed returns to base.
   This also applies to a target just set on entering a turn. */
static void drive_trim(uint32_t sp) {
    uint32_t route=g_esi;
    uint32_t base=actor_i16(route+PC_ROUTE_SPEED);
    int16_t minimum=(int16_t)fc_shift_signed(base,3);
    g_ecx=actor_lo(g_ecx,(uint16_t)minimum);
    int16_t target=(int16_t)actor_half(route+PC_ROUTE_TARGET_SPEED);
    fc_frame_cmp16((uint16_t)target,g_ecx);
    if (target<minimum) {
        uint32_t hold=actor_half(route+PC_ROUTE_TIMER);
        fc_frame_cmp16(hold,0);
        if (!hold) actor_store16(route+PC_ROUTE_TARGET_SPEED,base);
    }
    g_eax=MEM32(sp+8);
    drive_return(sp);
}

static void drive_scaled_target(uint32_t sp,uint32_t route,uint32_t gap) {
    uint32_t turn=g_ecx=fc_drive_limit(gap);
    uint32_t factor=g_edx=actor_i16(route+PC_ROUTE_SPEED_FACTOR);
    int32_t reduction=4096-(int32_t)factor;
    if (reduction<=0) return;
    uint32_t base=actor_i16(route+PC_ROUTE_SPEED);
    uint32_t scale=g_ecx=fc_drive_corner_factor(turn,(uint32_t)reduction);
    MEM32(sp+12)=base;
    MEM32(sp+4)=scale;
    uint32_t target=fc_fixed_product(scale,base);
    g_edx=target&0xffff0000u;
    actor_store16(route+PC_ROUTE_TARGET_SPEED,target);
}

/* Use the whole bend, independent of how far the vehicle has already
   turned. Reread the live headings here since pose calls can intervene. */
static void drive_enter_turn(uint32_t sp,uint32_t route,uint32_t flags) {
    int16_t next=(int16_t)actor_half(route+PC_ROUTE_NEXT_YAW);
    int16_t start=(int16_t)actor_half(route+PC_ROUTE_START_YAW);
    g_edx=actor_lo(g_edx,(uint16_t)start);
    FcRouteYaw yaw=fc_route_yaw(start,next);
    if (!yaw.gap) return;
    if (flags&FC_ROUTE_QUARTER_SPEED) {
        uint32_t base=actor_i16(route+PC_ROUTE_SPEED);
        actor_store16(route+PC_ROUTE_TARGET_SPEED,fc_shift_signed(base,2));
    } else {
        drive_scaled_target(sp,route,yaw.gap);
        flags=actor_word(route+PC_ROUTE_FLAGS);
    }
    actor_store(route+PC_ROUTE_FLAGS,flags|FC_ROUTE_TURN_SPEED);
}

/* This late decision changes the target for a later drive_speed call.
   The actor has already moved at this tick's actual velocity. */
static void drive_corner_rate(uint32_t sp) {
    uint32_t route=g_esi;
    uint32_t flags=g_ecx=actor_word(route+PC_ROUTE_FLAGS);
    switch (fc_route_corner_action(flags)) {
    case FC_CORNER_ENTER:
        drive_enter_turn(sp,route,flags);
        break;
    case FC_CORNER_LEAVE:
        g_ecx=flags&~(uint32_t)FC_ROUTE_TURN_SPEED;
        actor_store(route+PC_ROUTE_FLAGS,g_ecx);
        actor_store16(route+PC_ROUTE_TARGET_SPEED,actor_half(route+PC_ROUTE_SPEED));
        break;
    case FC_CORNER_KEEP:
        break;
    }
    drive_trim(sp);
}

/* A route end stops the vehicle or retires it, which can run its own
 * script. Precinct Assault maps can also score a tank or Dreadnought by
 * contact with a region (fc_guest_regioncontact). Follow the region's
 * script and any scheduled action to see which result and delay it sets. */
static void drive_end(uint32_t sp) {
    if ((int16_t)actor_half(g_esi+PC_ROUTE_NEXT)==FC_ROUTE_NO_SUCCESSOR &&
        ((g_eax=actor_word(g_esi+PC_ROUTE_FLAGS))&FC_ROUTE_RETIRE_AT_END)) {
        drive_high_test(g_eax,128);
        MEM32(sp-24)=g_ebx;
        actor_call(0x4408e4,FC_ENTRY(fc_guest_retireactor),sp-28,1);
    } else {
        g_edx=actor_word(g_esi+PC_ROUTE_FLAGS)|FC_ROUTE_STOP;
        actor_store(g_esi+PC_ROUTE_FLAGS,g_edx);
        actor_store(g_ebx+PC_VEHICLE_SPEED,0);
        actor_store(g_esi+PC_ROUTE_PROGRESS,actor_i16(g_esi+PC_ROUTE_LENGTH)<<8);
    }
    player_test(g_eax=0);
    drive_return(sp);
}

/* fc_guest_routestep plans a blend on approach. At a crossing it must
   supply a direction immediately. The approach shares stack cleanup
   with the last direction update. */
static void drive_plan_segment(uint32_t sp,int approaching) {
    MEM32(sp-24)=approaching;
    MEM32(sp-28)=g_ebx;
    MEM32(sp-32)=g_esi;
    actor_call(approaching?0x4407d2:0x4403af,FC_ENTRY(fc_guest_routestep),sp-36,approaching?0:3);
}

/* While passing a node, first update the link direction and only
 * then roll the two pending angles forward. */
static int drive_refresh(uint32_t sp) {
    g_edi=2;
    uint32_t next=actor_half(g_esi+PC_ROUTE_NEXT);
    if ((int16_t)next<0) {
        fc_frame_cmp16(next,0);
        drive_plan_segment(sp,0);
        if ((int16_t)actor_half(g_esi+PC_ROUTE_NEXT)<0) return 0;
        MEM32(sp+8)|=g_edi;
        return 1;
    }
    g_ecx=actor_word(g_esi+PC_ROUTE_FLAGS);
    if (g_ecx&FC_ROUTE_SNAP) {
        g_eax=actor_lo(g_eax,actor_half(g_esi+PC_ROUTE_NEXT_PITCH));
        if (actor_half(g_esi+PC_ROUTE_PITCH)!=(uint16_t)g_eax && !(g_ecx&FC_ROUTE_LOCK_PITCH)) {
            drive_high_test(g_ecx,1);
            MEM32(sp-24)=g_esi+PC_ROUTE_DIRECTION_Y;
            MEM32(sp-28)=g_ecx=sp+4;
            MEM32(sp-32)=g_edx=(uint32_t)(int16_t)g_eax;
            actor_store16(g_esi+PC_ROUTE_START_PITCH,g_eax);
            actor_store16(g_esi+PC_ROUTE_PITCH,g_eax);
            actor_call(0x4403f5,FC_ENTRY(fc_guest_sincos),sp-36,3);
            MEM32(sp+8)=g_eax=MEM32(sp+8)|g_edi;
        }
        g_eax=actor_lo(g_eax,actor_half(g_esi+PC_ROUTE_NEXT_YAW));
        if (actor_half(g_esi+PC_ROUTE_YAW)!=(uint16_t)g_eax &&
            !((g_ecx=actor_word(g_esi+PC_ROUTE_FLAGS))&FC_ROUTE_LOCK_YAW)) {
            drive_high_test(g_ecx,16);
            actor_store16(g_esi+PC_ROUTE_START_YAW,g_eax);
            actor_store16(g_esi+PC_ROUTE_YAW,g_eax);
            MEM32(sp-24)=g_ecx=g_esi+PC_ROUTE_DIRECTION_Z;
            MEM32(sp-28)=g_edx=g_esi+PC_ROUTE_DIRECTION_X;
            MEM32(sp-32)=g_eax=(uint32_t)(int16_t)g_eax;
            actor_call(0x44042b,FC_ENTRY(fc_guest_sincos),sp-36,3);
            MEM32(sp+8)|=g_edi;
        }
    }
    uint32_t flags=actor_word(g_esi+PC_ROUTE_FLAGS);
    if ((flags&FC_ROUTE_TURN)==FC_ROUTE_APPROACH)
        actor_store(g_esi+PC_ROUTE_FLAGS,(flags&~(uint32_t)FC_ROUTE_APPROACH)|FC_ROUTE_DEPART);
    return 1;
}

static void drive_reverse(uint32_t sp) {
    g_ecx=actor_lo(g_ecx,actor_half(g_esi+PC_ROUTE_NEXT_YAW))-2048;
    player_flags(FK_TEST,g_ecx,4095,0);
    MEM32(sp-24)=g_edi=g_ebx+PC_ACTOR_BASIS;
    MEM32(sp-28)=0;
    MEM32(sp-32)=0;
    MEM32(sp-36)=g_ecx=g_ecx&4095;
    actor_call(0x4404d4,FC_ENTRY(fc_guest_worldbasis),sp-40,4);

    uint32_t pose=actor_i16(g_ebx+112);
    g_ecx=actor_word(g_ebx+PC_ACTOR_MODEL);
    MEM32(sp-24)=g_ebx+PC_ACTOR_BOUND_CENTER;
    g_edx=actor_word(g_ecx+52);
    player_shift(pose<<4,(pose>>28)&1);
    MEM32(sp-28)=g_eax=(pose<<4)+g_edx+8;
    MEM32(sp-32)=g_edi;
    actor_call(0x4404f3,FC_ENTRY(fc_guest_model_point),sp-36,3);
    MEM32(sp-24)=g_ebx;
    actor_call(0x4404fc,FC_ENTRY(fc_guest_vehiclepose),sp-28,1);
    g_eax=actor_word(g_esi+PC_ROUTE_FLAGS);
    if (!(g_eax&FC_ROUTE_LOCK_YAW)) {
        drive_high_test(g_eax,16);
        MEM32(sp-24)=g_ecx=actor_word(g_ebx+PC_VEHICLE_DIRECTION_X);
        MEM32(sp-28)=g_edx=actor_word(g_ebx+PC_VEHICLE_DIRECTION_Z);
        actor_call(0x440517,FC_ENTRY(fc_guest_heading),sp-32,2);
        uint32_t angle=(g_eax>>12)&4095;
        actor_store16(g_esi+PC_ROUTE_NEXT_YAW,angle);
        actor_store16(g_esi+PC_ROUTE_START_YAW,angle);
        actor_store16(g_esi+PC_ROUTE_YAW,angle);
    }
    MEM32(sp+8)|=3;
}

/* The low nibble counts users of a node. Preserve the high nibble
 * even if the old and new nodes occupy the same slot. */
static void drive_occupancy(uint32_t index,int entering) {
    if (index>>31) return;
    uint32_t graph=actor_word(g_esi+PC_ROUTE_GRAPH);
    if ((int32_t)index>=(int32_t)actor_i16(graph+PC_ROUTE_COUNT)) return;
    uint32_t slot=pc_route_node(graph,index)+PC_NODE_TAIL;
    FcRouteTraffic traffic=fc_route_traffic(actor_byte(slot),entering);
    if (traffic.write) actor_store8(slot,fc_route_update_traffic(actor_byte(slot),traffic));
}

enum DriveState { DRIVE_CROSS, DRIVE_ADVANCE, DRIVE_INTERPOLATE, DRIVE_FINISH };
static enum DriveState drive_advance(void) {
    uint32_t x=actor_half(g_esi+PC_ROUTE_DX);
    uint32_t y=actor_half(g_esi+PC_ROUTE_DY);
    actor_store16(g_esi+PC_ROUTE_X,actor_half(g_esi+PC_ROUTE_X)+x);
    uint32_t z=actor_half(g_esi+PC_ROUTE_DZ);
    actor_store16(g_esi+PC_ROUTE_Y,actor_half(g_esi+PC_ROUTE_Y)+y);
    actor_store16(g_esi+PC_ROUTE_Z,actor_half(g_esi+PC_ROUTE_Z)+z);
    actor_store(g_ebx+PC_VEHICLE_DIRECTION_X,actor_word(g_esi+PC_ROUTE_NEXT_X));
    g_ecx=actor_word(g_esi+PC_ROUTE_NEXT_Y);
    actor_store(g_ebx+PC_VEHICLE_DIRECTION_Y,g_ecx);
    g_edx=actor_word(g_esi+PC_ROUTE_NEXT_Z);
    actor_store(g_ebx+PC_VEHICLE_DIRECTION_Z,g_edx);
    x=actor_half(g_esi+PC_ROUTE_NEXT_DX);
    g_ecx=actor_lo(g_ecx,actor_half(g_esi+PC_ROUTE_NEXT_DY));
    g_edx=actor_lo(g_edx,actor_half(g_esi+PC_ROUTE_NEXT_DZ));
    actor_store16(g_esi+PC_ROUTE_DX,x);
    uint32_t prior=actor_half(g_esi+PC_ROUTE_PREVIOUS);
    uint32_t next=actor_half(g_esi+PC_ROUTE_NEXT);
    actor_store16(g_esi+PC_ROUTE_DY,g_ecx);
    actor_store16(g_esi+PC_ROUTE_DZ,g_edx);
    if (prior==next && ((g_eax=actor_word(g_esi+PC_ROUTE_FLAGS))&FC_ROUTE_REVERSE))
        drive_reverse(g_ebp+4);

    drive_occupancy(actor_i16(g_esi+PC_ROUTE_CURRENT),0);
    drive_occupancy(actor_i16(g_esi+PC_ROUTE_NEXT),1);
    uint32_t current=actor_half(g_esi+PC_ROUTE_CURRENT);
    prior=actor_half(g_esi+PC_ROUTE_PREVIOUS);
    actor_store16(g_esi+PC_ROUTE_PREVIOUS,current);
    g_edx=actor_lo(g_edx,actor_half(g_esi+PC_ROUTE_NEXT));
    uint32_t length=actor_i16(g_esi+PC_ROUTE_LENGTH)<<8;
    actor_store16(g_esi+PC_ROUTE_OLDER,prior);
    g_eax=actor_word(g_esi+PC_ROUTE_PROGRESS)-length;
    g_ecx=actor_lo(length,actor_half(g_esi+PC_ROUTE_NEXT_LENGTH));
    actor_store16(g_esi+PC_ROUTE_CURRENT,g_edx);
    actor_store16(g_esi+PC_ROUTE_NEXT,FC_ROUTE_PENDING);
    actor_store16(g_esi+PC_ROUTE_LENGTH,g_ecx);
    actor_store(g_esi+PC_ROUTE_PROGRESS,0);
    if ((int32_t)g_eax<=0 || (actor_byte(g_esi+PC_ROUTE_FLAGS)&FC_ROUTE_STOP)) return DRIVE_FINISH;
    g_edx=(uint32_t)(int16_t)g_ecx;
    actor_store(g_esi+PC_ROUTE_PROGRESS,g_eax);
    FcRouteProgress carry=fc_route_progress(g_eax,(int16_t)g_edx);
    g_eax=carry.distance;
    return carry.crossed?DRIVE_CROSS:DRIVE_INTERPOLATE;
}

static void drive_position(uint32_t sp) {
    MEM32(sp+8)|=1;
    uint32_t length=actor_i16(g_esi+PC_ROUTE_LENGTH);
    uint32_t fraction=fc_drive_fraction(length,actor_word(g_esi+PC_ROUTE_PROGRESS));
    MEM32(sp+4)=fraction;
    for (unsigned axis=0;axis<3;++axis) {
        uint32_t delta=actor_i16(g_esi+PC_ROUTE_DX+2*axis);
        MEM32(sp+12)=delta;
        uint32_t position=fc_fixed_product(fraction,delta)+(actor_i16(g_esi+PC_ROUTE_X+2*axis)<<8);
        if (axis==1 && !(actor_byte(g_esi+PC_ROUTE_FLAGS)&FC_ROUTE_ASCEND))
            position+=actor_i16(g_esi+PC_ROUTE_HEIGHT)<<4;
        actor_store(g_ebx+PC_ACTOR_X+4*axis,position);
    }
}

static void drive_cleanup(uint32_t sp) {
    player_add(sp-32,12);
    g_esp=sp-20;
    drive_corner_rate(sp);
}

static void drive_yaw(uint32_t sp) {
    MEM32(sp-32)=g_ecx=actor_i16(g_esi+PC_ROUTE_YAW);
    MEM32(sp-24)=g_edx=g_esi+PC_ROUTE_DIRECTION_Z;
    MEM32(sp-28)=g_eax=g_esi+PC_ROUTE_DIRECTION_X;
    actor_call(0x4407c0,FC_ENTRY(fc_guest_sincos),sp-36,0);
    drive_cleanup(sp);
}

static void drive_pitch(uint32_t sp,uint32_t site) {
    MEM32(sp-32)=g_ecx=actor_i16(g_esi+PC_ROUTE_PITCH);
    MEM32(sp-24)=g_edx=g_esi+PC_ROUTE_DIRECTION_Y;
    MEM32(sp-28)=g_eax=sp+4;
    actor_call(site,FC_ENTRY(fc_guest_sincos),sp-36,3);
}

static void drive_outgoing(uint32_t sp) {
    g_eax=actor_word(g_esi+PC_ROUTE_FLAGS);
    if (!(g_eax&FC_ROUTE_SNAP)) {
        if (!(g_eax&FC_ROUTE_LOCK_PITCH)) {
            drive_high_test(g_eax,1);
            drive_pitch(sp,0x440744);
        }
        g_eax=actor_word(g_esi+PC_ROUTE_FLAGS);
        if (!(g_eax&FC_ROUTE_LOCK_YAW)) {
            drive_high_test(g_eax,16);
            drive_yaw(sp);
            return;
        }
    }
    drive_corner_rate(sp);
}

static void drive_after_node(uint32_t sp) {
    g_eax=actor_word(g_esi+PC_ROUTE_PROGRESS);
    g_ecx=actor_i16(g_esi+PC_ROUTE_TURN_EXTENT);
    g_edi=fc_shift_signed(g_eax,8);
    if ((int32_t)g_edi>=(int32_t)g_ecx) {
        if (!(g_edx&FC_ROUTE_SNAP)) {
            if (!(g_edx&FC_ROUTE_LOCK_YAW)) {
                uint32_t yaw=actor_half(g_esi+PC_ROUTE_NEXT_YAW);
                actor_store16(g_esi+PC_ROUTE_START_YAW,yaw);
                actor_store16(g_esi+PC_ROUTE_YAW,yaw);
            }
            if (!(g_edx&FC_ROUTE_LOCK_PITCH)) {
                uint32_t pitch=actor_half(g_esi+PC_ROUTE_NEXT_PITCH);
                actor_store16(g_esi+PC_ROUTE_START_PITCH,pitch);
                actor_store16(g_esi+PC_ROUTE_PITCH,pitch);
            }
        }
        g_edx&=~(uint32_t)FC_ROUTE_TURN;
        actor_store(g_esi+PC_ROUTE_FLAGS,g_edx);
        if (g_edx&FC_ROUTE_ENABLE_BANK) {
            actor_store16(g_esi+PC_ROUTE_BANK_AMOUNT,0);
            actor_store16(g_esi+PC_ROUTE_BANK,0);
        }
    } else {
        g_edi=MEM32(sp+8)|3;
        MEM32(sp+8)=g_edi;
        if (!(g_edx&FC_ROUTE_SNAP)) {
            drive_high_test(g_edx,8);
            MEM32(sp-24)=g_ebx;
            MEM32(sp-28)=g_eax;
            MEM32(sp-32)=g_esi;
            actor_call(0x44071e,FC_ENTRY(fc_guest_routecorner),sp-36,3);
        }
    }
    drive_outgoing(sp);
}

static void drive_before_node(uint32_t sp) {
    g_eax=actor_i16(g_esi+PC_ROUTE_LENGTH)<<8;
    g_edi=actor_word(g_esi+PC_ROUTE_PROGRESS);
    g_eax-=g_edi;
    if (g_ecx==FC_ROUTE_APPROACH) {
        g_edi=actor_i16(g_esi+PC_ROUTE_TURN_EXTENT);
        g_ecx=fc_shift_signed(g_eax,8);
        if ((int32_t)g_ecx<(int32_t)g_edi) {
            if (!(g_edx&FC_ROUTE_SNAP)) {
                MEM32(sp+8)=g_edx=MEM32(sp+8)|3;
                player_test(g_edx);
                MEM32(sp-24)=g_ebx;
                g_eax=0u-g_eax;
                MEM32(sp-28)=g_eax;
                MEM32(sp-32)=g_esi;
                actor_call(0x44078e,FC_ENTRY(fc_guest_routecorner),sp-36,3);
                g_eax=actor_word(g_esi+PC_ROUTE_FLAGS);
                if (!(g_eax&FC_ROUTE_LOCK_YAW)) {
                    drive_high_test(g_eax,16);
                    drive_pitch(sp,0x4407ab);
                    drive_yaw(sp);
                    return;
                }
            }
            drive_corner_rate(sp);
            return;
        }
    }
    uint32_t next=actor_half(g_esi+PC_ROUTE_NEXT);
    if ((int16_t)next<0) {
        fc_frame_cmp16(next,0);
        drive_plan_segment(sp,1);
        drive_cleanup(sp);
    } else drive_corner_rate(sp);
}

static void drive_links(uint32_t sp,enum DriveState phase) {
    /* A large tick may cross several links. Exit only when the residual
     * distance fits, the route stops, or no successor is available. */
    while (phase==DRIVE_CROSS || phase==DRIVE_ADVANCE) {
        if (phase==DRIVE_CROSS && !drive_refresh(sp)) {
            drive_end(sp);
            return;
        }
        phase=drive_advance();
    }
    if (phase==DRIVE_FINISH) drive_corner_rate(sp);
    else {
        drive_position(sp);
        g_edx=actor_word(g_esi+PC_ROUTE_FLAGS);
        g_ecx=g_edx&FC_ROUTE_TURN;
        if (g_ecx==FC_ROUTE_DEPART) drive_after_node(sp);
        else drive_before_node(sp);
    }
}

void fc_guest_resume_routedrive_0(void) { drive_links(g_esp+20,DRIVE_CROSS); }
void fc_guest_resume_routedrive_1(void) { drive_links(g_esp+20,DRIVE_ADVANCE); }
void fc_guest_resume_routedrive_2(void) { drive_outgoing(g_esp+20); }
void fc_guest_resume_routedrive_3(void) { drive_yaw(g_esp+20); }
void fc_guest_resume_routedrive_4(void) { drive_cleanup(g_esp+32); }
void fc_guest_resume_routedrive_5(void) { drive_trim(g_esp+20); }
void fc_guest_resume_routedrive_6(void) { drive_end(g_esp+20); }

void fc_guest_routedrive(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebp;
    g_ebp=sp-4;
    MEM32(sp-8)=g_ecx;
    MEM32(sp-12)=g_ebx;
    MEM32(sp-16)=g_esi;
    MEM32(sp-20)=g_edi;
    g_esi=MEM32(sp+4);
    drive_timer(sp);
    g_ebx=MEM32(sp+12);
    uint32_t elapsed=MEM32(sp+8);
    uint32_t distance=g_ecx=drive_speed(g_esi,g_ebx,elapsed);
    if ((int32_t)distance<=0) {
        player_test(g_eax=0);
        drive_return(sp);
        return;
    }
    uint32_t progress=actor_word(g_esi+PC_ROUTE_PROGRESS)+distance;
    MEM32(sp+8)=0;
    g_edi=2;
    g_ecx=actor_i16(g_esi+PC_ROUTE_LENGTH);
    actor_store(g_esi+PC_ROUTE_PROGRESS,progress);
    FcRouteProgress motion=fc_route_progress(progress,(int16_t)g_ecx);
    g_eax=motion.distance;
    drive_links(sp,motion.crossed?DRIVE_CROSS:DRIVE_INTERPOLATE);
}
