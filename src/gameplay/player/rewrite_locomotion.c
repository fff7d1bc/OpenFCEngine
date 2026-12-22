/* PC actor motion. Digital input is already present in the action word. */
#include "native_locomotion.h"
#include "gameplay/physics/rewrite_contact_layout.h"
#include "rewrite_form_layout.h"
#include "input/native_action.h"
#include "gameplay/actors/rewrite_behavior_frame.h"
#include "core/abi/rewrite_transfer.h"

void fc_guest_turnaxis(void) {
    g_eax&=~255u;
    player_flags(FK_NARROW(FK_TEST,24),0,0,0);
    g_esp+=4;
}

void fc_guest_analogturn(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    MEM32(sp-12)=g_edi;
    g_edi=MEM32(sp+8);
    if (!(behavior_word(g_edi)&0xf0000000)) {
        uint32_t data=g_eax=MEM32(sp+4);
        g_ecx=behavior_al(g_ecx,behavior_byte(data+0xc0));
        if (!(uint8_t)g_ecx) {
            g_ecx=behavior_al(g_ecx,behavior_byte(data+0x310));
            if (!(uint8_t)g_ecx) {
                /* In both editions the only axis provider clears AL. The
                   old analog conversion after it has no live input. */
                g_eax=behavior_i8(data+0xc1);
                g_ecx=sp+4;
                g_edx=sp+8;
                MEM32(sp-16)=0;
                MEM32(sp-20)=g_eax;
                MEM32(sp-24)=g_ecx;
                MEM32(sp-28)=g_edx;
                player_flags(FK_NARROW(FK_TEST,24),0,0,0);
                behavior_call(0x444027,FC_ENTRY(fc_guest_turnaxis),sp-32,4);
            }
        }
    }
    player_flags(FK_NARROW(FK_TEST,24),0,0,0);
    g_eax&=~255u;
    g_edi=MEM32(sp-12);
    g_esi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

static int cell_clamp(uint32_t center,uint32_t limits,uint32_t *edge) {
    for (int upper=0;upper<2;++upper) {
        *edge=fc_map_inset(behavior_word(limits+4u*upper),upper);
        if (fc_outside_cell(center,*edge,upper)) return 1;
    }
    return 0;
}

void fc_guest_mapcell(void) {
    uint32_t sp=g_esp;
    g_ecx=MEM32(sp+4);
    MEM32(sp-4)=g_esi;
    uint32_t lower=fc_map_inset(behavior_word(0x4a3ae8),0);
    uint32_t z=behavior_word(g_ecx+8);
    MEM32(sp-8)=g_edi;
    uint32_t x=behavior_word(g_ecx);
    g_eax=0;
    if (fc_outside_cell(z,lower,0)) {
        behavior_store(g_ecx+8,lower);
        g_eax=1;
    } else {
        uint32_t upper=fc_map_inset(behavior_word(0x4a3aec),1);
        if (fc_outside_cell(z,upper,1)) {
            behavior_store(g_ecx+8,upper);
            g_eax=1;
        }
    }
    if (cell_clamp(x,0x4a3af0,&g_edx)) {
        behavior_store(g_ecx,g_edx);
        g_eax|=2;
        player_flags(FK_NARROW(FK_TEST,24),g_eax<<24,g_eax<<24,0);
    } else player_sub(x,g_edx);
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_followmatrix(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebp;
    MEM32(sp-8)=g_ebx;
    MEM32(sp-12)=g_esi;
    MEM32(sp-16)=g_edi;
    uint32_t a=MEM32(sp+4),b=MEM32(sp+8),out=MEM32(sp+12);
    /* In-place callers see each completed component before the next
       component is read. The original overwrites the two input slots. */
    for (unsigned i=0;i<3;i++) {
        unsigned next=4*((i+1)%3),last=4*((i+2)%3);
        uint32_t ay=behavior_word(a+next);
        uint32_t bz=behavior_word(b+last);
        MEM32(sp+4)=ay;
        MEM32(sp+8)=bz;
        uint32_t az=behavior_word(a+last);
        uint32_t by=behavior_word(b+next);
        MEM32(sp+4)=az;
        MEM32(sp+8)=by;
        FcCrossProducts cross=fc_cross_products(ay,bz,az,by);
        behavior_store(out+4*i,cross.first-cross.second);
        g_ecx=az;
        g_eax=cross.second;
        g_edx=cross.second&0xffff0000u;
        player_sub(cross.first,cross.second);
    }
    g_edi=MEM32(sp-16);
    g_esi=MEM32(sp-12);
    g_ebx=MEM32(sp-8);
    g_ebp=MEM32(sp-4);
    g_esp=sp+4;
}

/* Both calls reserve the same scratch word. The solver keeps the player
   record there, the push keeps the source flags. ECX returns that word. */
enum {
    GROUND_SCRATCH=16, GROUND_FRAME=20,
    GROUND_PLAYER=GROUND_FRAME+4, GROUND_COLLIDER=GROUND_FRAME+8,
    GROUND_OTHER=GROUND_FRAME+12, GROUND_SOURCE=GROUND_FRAME+16
};
static uint32_t contact_frame(void) {
    uint32_t f=g_esp-GROUND_FRAME;
    MEM32(f+GROUND_SCRATCH)=g_ecx;
    fc_frame_save(f+GROUND_SCRATCH);
    return f;
}

static void contact_done(uint32_t f) {
    fc_frame_restore(f+GROUND_SCRATCH);
    g_ecx=MEM32(f+GROUND_SCRATCH);
    g_esp=f+GROUND_FRAME+4;
}

/* Reject touching edges as well as separation. Don't read the heights
   until the approximate planar test has passed. */
static int ground_bounds_overlap(uint32_t f,uint32_t source,uint32_t collider,uint32_t other) {
    uint32_t flags=behavior_word(source+PC_ACTOR_FLAGS);
    uint32_t y=behavior_word(other+PC_SHAPE_Y);
    uint32_t x=behavior_word(other+PC_SHAPE_X);
    uint32_t dy=behavior_word(collider+PC_SHAPE_Y)-y;
    MEM32(f+GROUND_SCRATCH)=flags;
    uint32_t dx=behavior_word(collider+PC_SHAPE_X)-x;
    uint32_t z=behavior_word(other+PC_SHAPE_Z);
    uint32_t dz=behavior_word(collider+PC_SHAPE_Z)-z;
    uint32_t other_radius=behavior_i16(other+PC_SHAPE_RADIUS)<<4;
    uint32_t radius=behavior_i16(collider+PC_SHAPE_RADIUS)<<4;
    g_edx=fc_contact_separation(dx,dz,other_radius,radius);
    if ((int32_t)g_edx>=0) return 0;

    uint32_t height=g_ecx=behavior_i16(collider+PC_SHAPE_HEIGHT)<<4;
    uint32_t other_height=g_edx=behavior_i16(other+PC_SHAPE_HEIGHT)<<4;
    g_eax=0u-(dy>>31);
    uint32_t gap=fc_contact_height(dy,height);
    g_ebx=gap-other_height;
    if ((int32_t)g_ebx>=0) return 0;
    player_sub(gap,other_height);
    return 1;
}

static void ground_response(uint32_t f,uint32_t source) {
    /* Damage uses the identity and damage amount after the model query.
       fc_guest_queue_contact_response uses the flags saved before it. Even zero
       damage can queue a push for the next movement step. */
    player_test(g_edi);
    uint32_t damage=g_ecx=behavior_i16(source+PC_ACTOR_CONTACT_DAMAGE);
    uint32_t id=g_eax=behavior_word(source+PC_ACTOR_ID);
    uint32_t player=g_ebx=MEM32(f+GROUND_PLAYER);
    BEHAVIOR_INVOKE(f,0x44303a,FC_ENTRY(fc_guest_playerhit),player,damage,id);
    uint32_t flags=g_edx=MEM32(f+GROUND_SCRATCH);
    BEHAVIOR_INVOKE(f,0x44304a,FC_ENTRY(fc_guest_queue_contact_response),g_ebx,g_esi,g_edi,flags);
}

void fc_guest_groundpush(void) {
    uint32_t f=contact_frame();
    uint32_t source=g_ebp=MEM32(f+GROUND_SOURCE);
    uint32_t other=g_esi=MEM32(f+GROUND_OTHER);
    uint32_t collider=g_edi=MEM32(f+GROUND_COLLIDER);
    if (ground_bounds_overlap(f,source,collider,other)) {
        BEHAVIOR_INVOKE(f,0x44301e,FC_ENTRY(fc_guest_modeloverlap),collider,other);
        uint32_t hits=g_edi=g_eax;
        if (hits) {
            ground_response(f,g_ebp);
            g_eax=1;
            contact_done(f);
            return;
        }
    }
    player_test(g_eax=0);
    contact_done(f);
}

#include "gameplay/rewrite_session_layout.h"

static void contact_try(uint32_t f,uint32_t site,uint32_t actor,uint32_t shape) {
    BEHAVIOR_INVOKE(f,site,FC_ENTRY(fc_guest_groundpush),g_ebp,g_ebx,shape,actor);
    player_add(g_edi,g_eax);
    g_edi+=g_eax;
}

/* Walk physical slots in order. The actor may have been replaced since
   insertion. Snapshot the count once, but check each identity live.
   The original player argument doubles as the remaining count. */
static void ground_ring_contacts(uint32_t f,uint32_t ring) {
    g_edi=0;
    g_esi=pc_contact_entry(ring,0);
    g_edx=behavior_byte(ring);
    unsigned count=fc_contact_count(g_edx);
    if (count) MEM32(f+GROUND_PLAYER)=count;
    while (count) {
        uint32_t actor=behavior_word(g_esi+PC_CONTACT_ACTOR);
        g_ecx=behavior_word(g_esi+PC_CONTACT_ID);
        if (behavior_word(actor+PC_ACTOR_ID)==g_ecx) {
            g_eax=actor+PC_ACTOR_MODEL;
            player_add(actor,PC_ACTOR_MODEL);
            contact_try(f,0x442f0f,actor,g_eax);
        }
        g_esi+=PC_CONTACT_ENTRY_BYTES;
        MEM32(f+GROUND_PLAYER)=--count;
    }
}

/* The peer is a separate candidate, even with an empty or full ring.
   Read the player count and side again after the ring callbacks. */
static void ground_peer_contact(uint32_t f) {
    uint32_t players=behavior_word(PC_PLAYER_COUNT);
    player_sub(players,2);
    if (players!=2) return;
    g_edx=MEM32(f+GROUND_SCRATCH);
    uint32_t side=behavior_i8(g_edx+PC_PLAYER_INDEX);
    g_ecx=PC_PLAYER_ACTORS+4*(1u-side);
    uint32_t actor=g_eax=behavior_word(g_ecx);
    uint32_t flags=behavior_byte(actor+PC_ACTOR_FLAGS);
    fc_frame_test8(flags,4);
    if (flags&4) return;
    uint32_t peer=behavior_word(actor+PC_ACTOR_PLAYER);
    g_edx=peer+PC_PLAYER_COLLIDER;
    player_add(peer,PC_PLAYER_COLLIDER);
    contact_try(f,0x442f5d,actor,g_edx);
}

void fc_guest_groundsolve(void) {
    uint32_t f=contact_frame();
    uint32_t actor=g_ebp=MEM32(f+GROUND_PLAYER);
    uint32_t data=behavior_word(actor+PC_ACTOR_PLAYER);
    MEM32(f+GROUND_SCRATCH)=data;
    uint32_t ring=pc_contact_ring(behavior_i8(data+PC_PLAYER_INDEX));
    if (!behavior_byte(ring) && behavior_word(PC_PLAYER_COUNT)==1) {
        player_test(g_eax=0);
        contact_done(f);
        return;
    }
    uint32_t collider=g_ebx=data+PC_PLAYER_COLLIDER;
    behavior_copy(collider+PC_SHAPE_BASIS,actor+PC_ACTOR_BASIS,12);
    behavior_copy(collider+PC_SHAPE_X,actor+PC_ACTOR_BOUND_CENTER,3);
    ground_ring_contacts(f,ring);
    ground_peer_contact(f);
    g_eax=g_edi;
    contact_done(f);
}

#include "math/native_vector.h"
#include "native_movement.h"

/* Both PC drivers have an EBP frame. Save the original order of volatile
   arguments because some subsequent updates inspect the reused slots. */
static void motion_enter(unsigned locals) {
    g_esp-=4;
    MEM32(g_esp)=g_ebp;
    g_ebp=g_esp;
    uint32_t sp=g_esp-locals;
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    MEM32(sp-12)=g_edi;
    g_esp=sp-12;
    g_esi=MEM32(g_ebp+8);
}

static void motion_exit(unsigned locals) {
    uint32_t sp=g_ebp-locals;
    g_edi=MEM32(sp-12);
    g_esi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=g_ebp+8;
    g_ebp=MEM32(g_ebp);
}

static void motion_one(uint32_t site,void (*child)(void),uint32_t a) {
    MEM32(g_esp-4)=a;
    behavior_call(site,child,g_esp-8,1);
}

static void motion_two(uint32_t site,void (*child)(void),uint32_t a,uint32_t b) {
    MEM32(g_esp-4)=b;
    MEM32(g_esp-8)=a;
    behavior_call(site,child,g_esp-12,2);
}

static void motion_three(uint32_t site,void (*child)(void),uint32_t a,uint32_t b,uint32_t c) {
    MEM32(g_esp-4)=c;
    MEM32(g_esp-8)=b;
    MEM32(g_esp-12)=a;
    behavior_call(site,child,g_esp-16,3);
}

static void motion_four(uint32_t site,void (*child)(void),uint32_t a,uint32_t b,uint32_t c,uint32_t d) {
    MEM32(g_esp-4)=d;
    MEM32(g_esp-8)=c;
    MEM32(g_esp-12)=b;
    MEM32(g_esp-16)=a;
    behavior_call(site,child,g_esp-20,4);
}

static void motion_five(uint32_t site,void (*child)(void),uint32_t a,uint32_t b,
                        uint32_t c,uint32_t d,uint32_t e) {
    MEM32(g_esp-4)=e;
    MEM32(g_esp-8)=d;
    MEM32(g_esp-12)=c;
    MEM32(g_esp-16)=b;
    MEM32(g_esp-20)=a;
    behavior_call(site,child,g_esp-24,5);
}

/* Both walking and hover resolve actor contacts before testing walls.
   Pass the hit count from fc_guest_groundsolve to fc_guest_sweep_player_footprint.
   Read the player register again after the actor callbacks. */
static void resolve_player_contacts(uint32_t actor_site,uint32_t sweep_site) {
    motion_one(actor_site,FC_ENTRY(fc_guest_groundsolve),g_esi);
    motion_two(sweep_site,FC_ENTRY(fc_guest_sweep_player_footprint),g_esi,g_eax);
}

static void hover_begin(void) {
    motion_enter(0x6c);
    uint32_t f=g_ebp;
    MEM32(f-32)=0;
    MEM32(f-4)=0;
    g_edi=behavior_word(g_esi+PC_ACTOR_PLAYER);
    g_eax=f-8;
    g_ecx=f-12;
    g_edx=f+20;
    g_ebx=40;
    player_test(0);
    motion_four(0x44253c,FC_ENTRY(fc_guest_analogturn),g_edi,g_edx,g_ecx,g_eax);
    MEM8(f+8)=(uint8_t)g_eax;
    uint32_t actions=MEM32(f+20);
    FcMotionCommand command=fc_hover_command(actions);
    uint32_t intent=command.intent;
    MEM32(f-4)=intent;
    g_ebx=command.event;
    g_ecx=64;
    g_edx=32;
    uint32_t mode=intent&31;
    g_eax=behavior_al((intent&96)?intent:actions,mode);
    behavior_store8(g_esi+PC_MOTION_MODE,mode);
    if (mode) {
        fc_frame_test8(intent,31);
        behavior_store16(g_edi+220,0);
    } else {
        uint32_t age=behavior_half(g_edi+220);
        behavior_store16(g_edi+220,age+MEM16(f+12));
        age=behavior_half(g_edi+220);
        g_eax=behavior_lo(g_eax,age);
        fc_frame_cmp16(age,2048);
        if ((int16_t)age>2048) behavior_store16(g_edi+220,2048);
    }
    motion_two(0x44267f,FC_ENTRY(fc_guest_soundfollow),g_ebx,g_esi);
    g_eax=MEM32(f+16);
    player_test(g_eax);
    if ((int32_t)g_eax>0) MEM32(f-40)=g_eax;
}

static void hover_turn(unsigned resume) {
    uint32_t f=g_ebp,rate=g_edi+194;
    if (resume==0) {
        unsigned turn=MEM8(f-4)&96;
        g_ecx=behavior_al(g_ecx,MEM8(f-4));
        g_edx=MEM32(f+12);
        g_eax=0;
        MEM32(f-36)=0;
        if (MEM8(f+8)) {
            /* No stock axis provider returns true. A live resumed step
               may nevertheless supply the original proportional inputs. */
            if (turn) {
                g_eax=MEM32(f-8);
                uint32_t amount=g_eax*96;
                if (turn&64) {
                    g_ecx=fc_shift_signed(amount,7);
                    behavior_store16(rate,g_ecx);
                } else {
                    g_edx=fc_shift_signed(0u-amount,7);
                    behavior_store16(rate,g_edx);
                }
                resume=3;
            } else resume=2;
        } else if (turn) {
            int16_t before=(int16_t)behavior_half(rate);
            if ((turn&64)?before<0:before>0) behavior_store16(rate,0);
            uint32_t old=behavior_half(rate);
            behavior_store16(rate,(turn&64)?old+g_edx:old-g_edx);
        } else behavior_store16(rate,0);
    }
    if (resume<=1) g_eax=(uint32_t)fc_turn_rate((int16_t)behavior_half(rate));
    if (resume<=2) behavior_store16(rate,g_eax);
    if (resume<=3) {
        uint32_t queued=behavior_byte(g_esi+PC_MOTION_TURN_QUEUED);
        g_ebx=behavior_al(g_ebx,queued);
        uint32_t turn=behavior_i16(rate);
        uint32_t shift=queued?3:1;
        g_ecx=behavior_lo(g_ecx,shift);
        g_edx=behavior_lo(g_edx,fc_shift_signed(turn,shift));
        behavior_store16(g_esi+PC_ACTOR_HEADING,behavior_half(g_esi+PC_ACTOR_HEADING)+g_edx);
        int16_t idle=(int16_t)behavior_half(g_edi+220);
        uint32_t drag=fc_hover_drag(idle);
        g_eax=idle>0x700?drag:(uint16_t)idle;
        if (idle>0x700) g_edx=0;
        MEM32(f-16)=drag;
    }
    if ((uint8_t)g_ebx) {
        g_ecx=MEM32(f-4)&31;
        uint32_t response=behavior_byte(g_esi+PC_MOTION_MODE);
        g_eax=behavior_al(g_eax,response);
        MEM32(f-16)=0x6000;
        fc_frame_cmp8(response,g_ecx);
        if (response!=g_ecx) {
            fc_frame_cmp8(response,response?8:1);
            if (response && response<=8) behavior_store8(g_esi+PC_MOTION_MODE,0);
        }
        motion_one(0x4427eb,FC_ENTRY(fc_guest_moverturn),g_esi);
        behavior_store8(g_esi+PC_MOTION_TURN_QUEUED,0);
    }
    uint32_t heading=behavior_half(g_esi+PC_ACTOR_HEADING);
    behavior_store16(g_esi+PC_ACTOR_HEADING,heading&0xfff);
    player_flags(FK_NARROW(FK_TEST,16),heading<<16,0xfffu<<16,0);
    g_eax=behavior_lo(g_eax,behavior_half(g_esi+PC_ACTOR_HEADING));
    g_ecx=g_esi+PC_MOTION_FACING_X;
    g_edx=(uint32_t)(int16_t)g_eax;
    motion_three(0x44281c,FC_ENTRY(fc_guest_sincos),g_edx,g_ecx,g_esi+PC_MOTION_FACING_Z);
}

/* The first nine modes are shared with walking. Hover uses its own
   jump mode and ignores the intervening walk-only transitions. */
enum { HOVER_JUMP_MODE=19, HOVER_JUMP_SLOT=9, HOVER_SKIP_SLOT=10 };
static unsigned hover_slot(uint32_t mode) {
    if (mode<=FC_WALK_RIGHT) return mode;
    return mode==HOVER_JUMP_MODE ? HOVER_JUMP_SLOT : HOVER_SKIP_SLOT;
}

static unsigned hover_drive_mode(void) {
    static const unsigned dispatch[]={14,7,8,5,6,10,9,12,11,13,15};
    g_eax=behavior_packed_motion(g_esi+PC_MOTION_MODE)&255;
    g_ecx=g_edx=0;
    behavior_store(g_esi+PC_MOTION_FACING_Y,0);
    MEM32(g_ebp-80)=0;
    if (g_eax>HOVER_JUMP_MODE) return 15;
    g_ebx=hover_slot(g_eax);
    FC_SWITCH(0x442e30+4*g_ebx);
    return dispatch[g_ebx];
}

static void hover_drive(unsigned resume) {
    uint32_t f=g_ebp;
    if (resume<5) resume=hover_drive_mode();
    if (resume<=12) {
        static const int32_t speeds[]={0x6666,-0x6666,0x3333,-0x3333,
                                       0x1000,-0x1000,0x2000,-0x2000};
        g_ecx=(uint32_t)speeds[resume-5];
        if (resume>=9) g_edx=1;
    } else if (resume<15 && !(behavior_byte(g_esi+PC_MOTION_FLAGS)&1)) {
        if (resume==13) MEM32(f-16)=0x2666;
        else MEM32(f-36)=1;
    }
    if (resume!=16) {
        uint32_t mode=behavior_byte(g_esi+PC_MOTION_MODE);
        g_ebx=behavior_al(g_ebx,mode);
        g_eax=0;
        fc_frame_cmp8(mode,mode?4:1);
        if (mode>=1 && mode<=4) {
            if (MEM8(f+8)) g_ecx=fc_shift_signed(MEM32(f-12)*g_ecx,7);
            g_ebx=MEM32(f+20);
            g_eax=fc_diagonal_direction(g_ebx);
            player_flags(FK_TEST,g_ebx,g_eax==1?FC_INPUT_STEP_RIGHT:FC_INPUT_STEP_LEFT,0);
        }
    }
    uint32_t diagonal=g_eax;
    g_eax=f-84;
    motion_five(0x442909,FC_ENTRY(fc_guest_hover_request),g_esi,g_ecx,g_edx,g_eax,diagonal);
    g_ecx=f-96;
    g_edx=f-84;
    g_ebx=g_edi+PC_PLAYER_NORMAL_X;
    motion_three(0x442920,FC_ENTRY(fc_guest_cross),g_ebx,g_edx,g_ecx);
    g_eax=f-84;
    g_ecx=f-96;
    motion_three(0x442931,FC_ENTRY(fc_guest_cross),g_ecx,g_ebx,g_eax);
}

/* Resolve the horizontal slope in place, then apply vertical support.
   The two inputs to the cubic and the resulting gain are guest locals. */
static void hover_slope(unsigned resume) {
    uint32_t f=g_ebp;
    if (resume<17) {
        g_eax=behavior_al(g_eax,behavior_byte(g_esi+PC_MOTION_FLAGS));
        if (g_eax&1) return;
        fc_frame_test8(g_eax,1);
        uint32_t vertical=behavior_word(g_edi+PC_PLAYER_NORMAL_Y);
        g_eax=behavior_word(g_ebx);
        g_ecx=behavior_word(g_edi+PC_PLAYER_NORMAL_Z);
        MEM32(f-20)=vertical;
        MEM32(f-64)=g_eax;
        MEM32(f-60)=g_ecx;
        g_edx=f-64;
        motion_one(0x442962,FC_ENTRY(fc_guest_planar),g_edx);
        if ((int32_t)g_eax<0x4000) {
            player_test(g_eax=0);
        } else {
            uint32_t excess,square;
            g_eax=fc_hover_slope(g_eax,&excess,&square);
            MEM32(f+16)=excess;
            MEM32(f-44)=square;
            uint32_t cube=fc_fixed_product(square,excess);
            g_edx=cube&0xffff0000u;
            player_shift(g_eax,(cube>>27)&1);
        }
    }
    if (resume<=17) {
        g_ecx=f-64;
        motion_two(0x4429a8,FC_ENTRY(fc_guest_scale_xy),g_eax,g_ecx);
        MEM32(f-48)=MEM32(f-60);
        MEM32(f-44)=MEM32(f-64);
        g_eax=MEM32(f-20);
        if ((int32_t)g_eax<0) g_eax=0;
        else if (g_eax>65536) g_eax=65536;
    }
    if (resume<=18) MEM32(f-20)=fc_slope_support(0,g_eax,0,0).y;
    uint32_t gain=fc_fixed_product(MEM32(f-20),0x9800);
    MEM32(f+16)=gain;
    MEM32(f-84)+=fc_fixed_product(gain,MEM32(f-44));
    MEM32(f-80)+=fc_fixed_product(gain,MEM32(f-20));
    MEM32(f-76)+=fc_fixed_product(gain,MEM32(f-48));
    MEM32(f+16)=behavior_word(g_edi+PC_PLAYER_VELOCITY_Y);
    MEM32(f-80)-=fc_fixed_product(MEM32(f-16),MEM32(f+16));
}

static void hover_velocity(void) {
    uint32_t f=g_ebp,velocity=g_edi+PC_PLAYER_VELOCITY_X;
    uint32_t drag=MEM32(f-16);
    MEM32(f+16)=behavior_word(velocity);
    MEM32(f-84)-=fc_fixed_product(drag,MEM32(f+16));
    MEM32(f+16)=behavior_word(velocity+8);
    uint32_t loss=fc_fixed_product(drag,MEM32(f+16));
    MEM32(f-76)-=loss;
    g_edx=loss&0xffff0000u;
    g_ecx=f-84;
    uint32_t lift=MEM32(f-80);
    player_sub(lift,0x9800);
    MEM32(f-80)=g_eax=lift-0x9800;
    MEM32(g_esp-4)=g_ecx;
    MEM32(g_esp-8)=g_esi;
    behavior_call(0x442aac,FC_ENTRY(fc_guest_pending_impulse),g_esp-12,0);

    /* A contact impulse can update either input. Preserve the observed
       Y, X, Z reads after that call and the order of the three stores. */
    uint32_t y=behavior_word(velocity+4);
    g_ebx=g_eax;
    uint32_t x=behavior_word(velocity);
    uint32_t z=behavior_word(velocity+8);
    behavior_store(velocity,x+MEM32(f-84));
    behavior_store(velocity+4,y+MEM32(f-80));
    z+=MEM32(f-76);
    y=behavior_word(velocity+4);
    g_esp+=8;
    player_sub(y,0xfff40000);
    behavior_store(velocity+8,z);
    if ((int32_t)y < -0xc0000) behavior_store(velocity+4,0xfff40000);
    g_edx=behavior_word(velocity);
    g_eax=behavior_word(velocity+8);
    g_ecx=f-72;
    MEM32(f-72)=g_edx;
    MEM32(f-68)=g_eax;
    motion_one(0x442b14,FC_ENTRY(fc_guest_planar),g_ecx);
    if ((int32_t)g_eax>0x92147) {
        player_sub(g_eax,0x92147);
        g_edx=f-72;
        motion_two(0x442b2c,FC_ENTRY(fc_guest_scale_xy),0x92147,g_edx);
        behavior_store(velocity,MEM32(f-72));
        behavior_store(velocity+8,MEM32(f-68));
    }
    /* As in walk_drive, a consumed push bypasses the idle cutoff. */
    if (!g_ebx && MEM32(f-36)) {
        x=behavior_word(velocity);
        y=behavior_word(velocity+4);
        z=behavior_word(velocity+8);
        if ((int32_t)fc_largest_component((FcVector){x,y,z})<0x2000) {
            behavior_store(velocity+8,0);
            behavior_store(velocity+4,0);
            behavior_store(velocity,0);
        }
    }
}

static void hover_position(void) {
    uint32_t f=g_ebp;
    g_ebx=g_esi+PC_ACTOR_X;
    MEM32(f-108)=behavior_word(g_ebx);
    uint32_t dx=fc_shift_signed(behavior_word(g_edi+PC_PLAYER_VELOCITY_X),8);
    MEM32(f-104)=behavior_word(g_ebx+4);
    uint32_t x=behavior_word(g_ebx)+dx;
    MEM32(f-100)=behavior_word(g_ebx+8);
    uint32_t y=behavior_word(g_esi+PC_ACTOR_Y);
    behavior_store(g_ebx,x);
    g_eax=fc_shift_signed(behavior_word(g_edi+PC_PLAYER_VELOCITY_Y),8);
    uint32_t z=behavior_word(g_esi+PC_ACTOR_Z);
    behavior_store(g_esi+PC_ACTOR_Y,y+g_eax);
    g_ecx=fc_shift_signed(behavior_word(g_edi+PC_PLAYER_VELOCITY_Z),8);
    player_add(z,g_ecx);
    g_edx=z+g_ecx;
    behavior_store(g_esi+PC_ACTOR_Z,g_edx);
    motion_one(0x442bfc,FC_ENTRY(fc_guest_mapcell),g_ebx);
    y=behavior_word(g_esi+PC_ACTOR_Y);
    MEM32(f-96)=behavior_word(g_ebx);
    MEM32(f-88)=behavior_word(g_esi+PC_ACTOR_Z);
    MEM32(f-92)=y+0xccc;
    g_edx=f-52;
    g_eax=g_edi+PC_PLAYER_NORMAL_X;
    g_ecx=f-96;
    motion_four(0x442c2d,FC_ENTRY(fc_guest_floorquery),g_ecx,g_eax,f-24,g_edx);
    g_edx=behavior_i16(g_esi+PC_ACTOR_FORM_HEIGHT);
    player_add(g_eax,g_edx);
    g_ebx=g_eax+g_edx;
    g_eax=MEM32(f-52);
    motion_two(0x442c45,FC_ENTRY(fc_guest_carrysupport),g_esi,g_eax);
    g_ecx=behavior_word(g_esi+PC_ACTOR_PLAYER);
    behavior_store8(g_ecx+PC_PLAYER_SURFACE_FACTOR,0);
    g_edx=behavior_word(g_esi+PC_ACTOR_PLAYER);
    behavior_store8(g_edx+PC_PLAYER_FORM_BLOCKED,0);
    uint32_t material=MEM32(f-24);
    player_flags(FK_TEST,material,~0xc0u,0);
    MEM32(f-24)=g_eax=material&~0xc0u;
    if (g_eax) motion_two(0x442c76,FC_ENTRY(fc_guest_moverstep),g_esi,g_eax);
}

static void hover_landing(void) {
    uint32_t f=g_ebp;
    uint32_t y=behavior_word(g_esi+PC_ACTOR_Y);
    if ((int32_t)g_ebx>(int32_t)y) {
        uint32_t flags=behavior_byte(g_esi+PC_MOTION_FLAGS);
        g_eax=behavior_al(y,flags);
        if (flags&1) {
            behavior_store8(g_esi+PC_MOTION_FLAGS,(flags&~1u)|2);
            g_ecx=behavior_word(g_edi+PC_PLAYER_VELOCITY_Y);
            g_eax=0u-g_ecx;
            if ((int32_t)g_ecx<0) behavior_store(g_edi+PC_PLAYER_VELOCITY_Y,0);
            if ((int32_t)g_eax>0x50000) {
                player_sub(g_eax,0x50000);
                behavior_store8(g_esi+PC_MOTION_MODE,18);
                motion_two(0x442cc1,FC_ENTRY(fc_guest_moverimpact),g_esi,g_eax);
                g_ecx=MEM32(f-32)+g_eax;
                MEM32(f-32)=g_ecx;
            }
        }
        behavior_store(g_esi+PC_ACTOR_Y,g_ebx);
        return;
    }
    /* With the air bit set the snap skips both projection calls. The
       contact scan then receives the original gap even on a flat floor. */
    g_eax=y-g_ebx;
    if ((int32_t)g_eax<0xcc) {
        behavior_store(g_esi+PC_ACTOR_Y,g_ebx);
        return;
    }
    uint32_t mode=behavior_byte(g_esi+PC_MOTION_MODE);
    g_eax=behavior_al(g_eax,mode);
    if (mode==1 || mode==2) {
        uint32_t start=MEM32(f-104);
        player_add(start,0xccc);
        MEM32(f-96)=MEM32(f-108);
        MEM32(f-92)=start+0xccc;
        MEM32(f-88)=MEM32(f-100);
        g_ecx=f-56;
        g_edx=f-28;
        g_eax=f-96;
        behavior_store8(g_esi+PC_MOTION_MODE,0);
        motion_four(0x442d25,FC_ENTRY(fc_guest_floorquery),g_eax,0,g_edx,g_ecx);
        y=behavior_word(g_esi+PC_ACTOR_Y);
        g_ecx=(int32_t)g_eax>(int32_t)y?y:y-g_ebx;
        if (fc_hover_retry(y,g_ebx,g_eax)) {
            behavior_store(g_esi+PC_ACTOR_X,MEM32(f-108));
            g_edx=MEM32(f-104);
            g_ecx=MEM32(f-100);
            behavior_store(g_esi+PC_ACTOR_Y,g_edx);
            behavior_store(g_esi+PC_ACTOR_Z,g_ecx);
            uint32_t material=MEM32(f-28);
            MEM32(f-28)=g_eax=material&~0xc0u;
            if (g_eax) {
                player_flags(FK_TEST,material,~0xc0u,0);
                g_edx=g_eax;
                motion_two(0x442d6d,FC_ENTRY(fc_guest_moverstep),g_esi,g_edx);
            }
            behavior_store(g_edi+PC_PLAYER_VELOCITY_X,0);
            behavior_store(g_edi+PC_PLAYER_VELOCITY_Z,0);
            return;
        }
    }
    behavior_store8(g_esi+PC_MOTION_FLAGS,behavior_byte(g_esi+PC_MOTION_FLAGS)|1);
}

static void hover_contact(void) {
    uint32_t flags=behavior_byte(g_esi+PC_MOTION_FLAGS);
    fc_frame_test8(flags,1);
    if (!(flags&1)) {
        uint32_t temp=g_ebp-96;
        g_ebx=g_edi+PC_PLAYER_VELOCITY_X;
        g_eax=g_edi+PC_PLAYER_NORMAL_X;
        motion_three(0x442da4,FC_ENTRY(fc_guest_followmatrix),g_eax,g_ebx,temp);
        g_eax=g_edi+PC_PLAYER_NORMAL_X;
        g_ecx=temp;
        motion_three(0x442db8,FC_ENTRY(fc_guest_followmatrix),g_ecx,g_eax,g_ebx);
    }
    resolve_player_contacts(0x442dc1,0x442dcb);
    g_eax=--MEM32(g_ebp-40);
}

static void hover_publish(void) {
    g_ebx=g_esi+PC_MOTION_DIRECTION;
    player_add(g_edi,PC_PLAYER_VELOCITY_X);
    g_edi+=PC_PLAYER_VELOCITY_X;
    g_edx=g_ebx;
    g_eax=behavior_word(g_edi);
    behavior_store(g_ebx,g_eax);
    g_ecx=behavior_word(g_edi+4);
    behavior_store(g_ebx+4,g_ecx);
    g_eax=behavior_word(g_edi+8);
    behavior_store(g_ebx+8,g_eax);
    motion_one(0x442dfc,FC_ENTRY(fc_guest_guidance),g_ebx);
    uint32_t speed=fc_shift_signed(g_eax,11);
    player_shift(speed,(g_eax>>10)&1);
    behavior_store(g_esi+PC_MOTION_SPEED,speed);
    if (!speed) {
        player_add(g_esi,160);
        g_esi+=PC_MOTION_FACING_X;
        g_ecx=behavior_word(g_esi);
        behavior_store(g_ebx,g_ecx);
        g_edx=behavior_word(g_esi+4);
        behavior_store(g_ebx+4,g_edx);
        behavior_store(g_ebx+8,behavior_word(g_esi+8));
    }
    g_eax=MEM32(g_ebp-32);
    motion_exit(0x6c);
}

/* Resume labels are live entry points into the first unfinished step.
   Later steps always start with the pending turn and the same delta. */
static void hover_steps(unsigned resume) {
    do {
        if (resume<=4) hover_turn(resume);
        if (resume<=16) hover_drive(resume);
        if (resume<20) {
            hover_slope(resume);
            hover_velocity();
            hover_position();
            hover_landing();
        }
        hover_contact();
        resume=0;
    } while (g_eax);
    hover_publish();
}

void fc_guest_floatermove(void) {
    hover_begin();
    if ((int32_t)g_eax>0) hover_steps(0);
    else hover_publish();
}

void fc_guest_resume_floatermove_0(void) { hover_steps(0); }
void fc_guest_resume_floatermove_1(void) { hover_steps(1); }
void fc_guest_resume_floatermove_2(void) { hover_steps(2); }
void fc_guest_resume_floatermove_3(void) { hover_steps(3); }
void fc_guest_resume_floatermove_4(void) { hover_steps(4); }
void fc_guest_resume_floatermove_5(void) { hover_steps(5); }
void fc_guest_resume_floatermove_6(void) { hover_steps(6); }
void fc_guest_resume_floatermove_7(void) { hover_steps(7); }
void fc_guest_resume_floatermove_8(void) { hover_steps(8); }
void fc_guest_resume_floatermove_9(void) { hover_steps(9); }
void fc_guest_resume_floatermove_10(void) { hover_steps(10); }
void fc_guest_resume_floatermove_11(void) { hover_steps(11); }
void fc_guest_resume_floatermove_12(void) { hover_steps(12); }
void fc_guest_resume_floatermove_13(void) { hover_steps(13); }
void fc_guest_resume_floatermove_14(void) { hover_steps(14); }
void fc_guest_resume_floatermove_15(void) { hover_steps(15); }
void fc_guest_resume_floatermove_16(void) { hover_steps(16); }
void fc_guest_resume_floatermove_17(void) { hover_steps(17); }
void fc_guest_resume_floatermove_18(void) { hover_steps(18); }
void fc_guest_resume_floatermove_19(void) { hover_steps(19); }
void fc_guest_resume_floatermove_20(void) { hover_steps(20); }

static void walk_begin(void) {
    motion_enter(0x88);
    uint32_t f=g_ebp;
    g_eax=f-24;
    g_ecx=f-20;
    g_edi=behavior_word(g_esi+PC_ACTOR_PLAYER);
    g_edx=f+20;
    MEM32(f-8)=g_edi;
    player_sub(f,136);
    motion_four(0x444125,FC_ENTRY(fc_guest_analogturn),g_edi,g_edx,g_ecx,g_eax);
    g_edx=MEM32(f+20);
    MEM8(f+8)=(uint8_t)g_eax;
    MEM32(f-60)=0;
    MEM32(f-4)=0;
    g_eax=g_edx&FC_PLAYER_JUMP;
    g_ebx=64;
    if (g_eax && !(g_edx&FC_PLAYER_USE)) {
        uint32_t mode=behavior_byte(g_esi+PC_MOTION_MODE);
        g_ecx=behavior_al(g_ecx,mode);
        if (fc_walk_jump_probe(mode) && !(behavior_byte(g_esi+PC_MOTION_FLAGS)&FC_WALK_STEEP)) {
            uint32_t dx=fc_shift_signed(behavior_word(g_esi+PC_MOTION_FACING_X),3);
            g_ebx=behavior_word(g_esi+PC_ACTOR_X);
            uint32_t dz=fc_shift_signed(behavior_word(g_esi+PC_MOTION_FACING_Z),3);
            uint32_t y=behavior_word(g_esi+PC_ACTOR_Y);
            MEM32(f-40)=dx+g_ebx;
            uint32_t z=behavior_word(g_esi+PC_ACTOR_Z);
            player_add(dz,z);
            g_edx=dz+z;
            g_eax=f-16;
            MEM32(f-36)=y+65536;
            g_ecx=f-40;
            MEM32(f-32)=g_edx;
            motion_four(0x4441bd,FC_ENTRY(fc_guest_floorquery),g_ecx,0,0,g_eax);
            g_edx=behavior_word(g_esi+PC_ACTOR_Y);
            g_eax-=g_edx;
            if ((int32_t)g_eax>0xae1) {
                g_ecx=behavior_al(g_ecx,behavior_byte(g_edi+PC_PLAYER_JUMP_FLAGS));
                MEM32(f-4)=FC_WALK_JUMP_PREPARE;
                if (!(g_ecx&1) && (int32_t)g_eax>0x2333)
                    behavior_store8(g_esi+PC_MOTION_FLAGS,behavior_byte(g_esi+PC_MOTION_FLAGS)|FC_WALK_REDUCE_LIFT);
            } else MEM32(f-4)=FC_WALK_FAST_PREPARE;
            return;
        }
    }
    MEM32(f-4)=fc_walk_request(g_edx);
}

/* Process the animation's pending change before steering. Some
   descriptors latch a transition for a later step instead of adopting
   the newly requested direction immediately. */
static void walk_admit(unsigned resume) {
    uint32_t f=g_ebp;
    if (resume<=1) {
        g_eax=behavior_al(g_eax,behavior_byte(g_esi+PC_MOTION_FLAGS));
        MEM32(f+16)=g_edx=0;
        g_ebx=MEM32(f-4);
        if (!(g_eax&1)) {
            uint32_t mode=behavior_byte(g_esi+PC_MOTION_MODE);
            g_ecx=behavior_al(g_ecx,mode);
            if (fc_walk_steering(mode) && !g_ebx) behavior_store8(g_esi+PC_MOTION_MODE,0);
        }
    }
    if (resume<=2) {
        MEM32(f-12)=g_edx;
        if (g_eax&0x41) {
            g_eax&=~32u;
            behavior_store8(g_esi+PC_MOTION_FLAGS,g_eax);
        }
        g_edx=behavior_al(g_edx,behavior_byte(g_esi+PC_MOTION_MODE));
        if (!(uint8_t)g_edx && !(g_ebx&31))
            behavior_store8(g_esi+PC_MOTION_FLAGS,behavior_byte(g_esi+PC_MOTION_FLAGS)&0xcd);
        g_eax=behavior_al(g_eax,behavior_byte(g_esi+PC_MOTION_FLAGS));
        g_ecx=(g_eax&16)?1:(g_eax>>4)&2;
    }
    if (resume<=3) {
        g_edi=MEM32(f+20);
        MEM32(f-44)=g_ecx;
        if ((g_edi&FC_PLAYER_JUMP) && (uint8_t)g_edx==FC_WALK_FORWARD && !g_ecx) {
            MEM32(f-44)=2;
            return;
        }
        g_ecx=behavior_word(g_esi+PC_MOTION_DESCRIPTOR);
        bool wait=behavior_byte(g_ecx+PC_CLIP_OPTIONS)&2;
        uint8_t clip=0;
        if (!wait) {
            g_ecx=g_ebx&31;
            if (g_ecx!=(uint8_t)g_edx)
                clip=g_ecx=behavior_byte(g_esi+PC_MOTION_CLIP_INDEX);
        }
        FcWalkChange change=fc_walk_change((uint8_t)g_edx,g_ebx,(uint8_t)g_eax,wait,clip);
        if (change.consume_landing) {
            g_eax&=~(unsigned)FC_WALK_LANDED;
            MEM32(f-44)=1;
            behavior_store8(g_esi+PC_MOTION_FLAGS,g_eax);
        }
        if (!change.commit) return;
    }
    g_edx=behavior_al(g_edx,g_ebx&31);
    behavior_store8(g_esi+PC_MOTION_MODE,g_edx);
}

static void walk_turn(unsigned resume) {
    uint32_t f=g_ebp;
    if (resume<=4) walk_admit(resume);
    int turning=1;
    if (resume<=5) {
        uint32_t flags=behavior_byte(g_esi+PC_MOTION_FLAGS)&~2u;
        g_ecx=behavior_al(g_ecx,flags);
        g_eax=behavior_al(g_eax,flags);
        behavior_store8(g_esi+PC_MOTION_FLAGS,flags);
        turning=!(flags&1);
        if (turning) g_eax=(g_ebx&64)?32:(g_ebx&32)?0u-32:0;
    }
    if (turning) {
        unsigned analog=MEM8(f+8);
        g_ecx=behavior_al(g_ecx,analog);
        if (analog) g_eax=g_ecx=fc_shift_signed(MEM32(f-24)*g_eax,7);
        if (g_eax) {
            uint32_t amount=g_eax;
            g_eax=fc_walk_turn(amount,behavior_word(g_esi+PC_MOTION_SPEED));
            g_edx=amount-g_eax;
            behavior_store16(g_esi+PC_ACTOR_HEADING,behavior_half(g_esi+PC_ACTOR_HEADING)+g_eax);
            MEM32(f+16)=g_ecx=(int32_t)g_eax>0?15:14;
        }
    }
    g_eax=behavior_al(g_eax,behavior_byte(g_esi+PC_MOTION_TURN_QUEUED));
    if ((uint8_t)g_eax) {
        uint32_t mode=behavior_byte(g_esi+PC_MOTION_MODE);
        g_eax=behavior_al(g_eax,mode);
        g_ecx=g_ebx&31;
        fc_frame_cmp8(mode,g_ecx);
        if (mode!=g_ecx) {
            fc_frame_cmp8(mode,(mode>=1 && mode<=8)?8:14);
            if (fc_walk_steering(mode)) behavior_store8(g_esi+PC_MOTION_MODE,0);
        }
        motion_one(0x444453,FC_ENTRY(fc_guest_moverturn),g_esi);
        behavior_store8(g_esi+PC_MOTION_TURN_QUEUED,0);
    }
    uint32_t heading=behavior_half(g_esi+PC_ACTOR_HEADING);
    behavior_store16(g_esi+PC_ACTOR_HEADING,heading&0xfff);
    player_flags(FK_NARROW(FK_TEST,16),heading<<16,0xfffu<<16,0);
    g_eax=behavior_lo(g_eax,behavior_half(g_esi+PC_ACTOR_HEADING));
    g_ecx=g_esi+PC_MOTION_FACING_X;
    g_edx=(uint32_t)(int16_t)g_eax;
    motion_three(0x444484,FC_ENTRY(fc_guest_sincos),g_edx,g_ecx,g_esi+PC_MOTION_FACING_Z);
}

static unsigned walk_mode(void) {
    uint32_t f=g_ebp;
    behavior_store(g_esi+PC_MOTION_FACING_Y,0);
    MEM32(f-52)=0;
    uint32_t delay=behavior_byte(g_esi+PC_MOTION_DELAY);
    if (delay) behavior_store8(g_esi+PC_MOTION_DELAY,delay-1);
    g_eax=behavior_byte(g_esi+PC_MOTION_FLAGS);
    MEM32(f-28)=g_edi=0;
    if (g_eax&FC_WALK_USING) {
        uint32_t mode=behavior_byte(g_esi+PC_MOTION_MODE);
        if (mode!=FC_WALK_USE_JUMP) {
            fc_frame_cmp8(mode,FC_WALK_USE_JUMP);
            motion_two(0x4444c3,FC_ENTRY(fc_guest_stancebox),g_esi,0);
            g_eax=behavior_al(g_eax,behavior_byte(g_esi+PC_MOTION_FLAGS)&0x7f);
            behavior_store8(g_esi+PC_MOTION_FLAGS,g_eax);
        }
    }
    g_eax=behavior_al(g_eax,behavior_byte(g_esi+PC_MOTION_FLAGS));
    if (g_eax&1) {
        MEM32(f+16)=behavior_byte(g_esi+PC_MOTION_CLIP);
        if (behavior_byte(g_esi+PC_MOTION_DELAY)==1 && behavior_byte(g_esi+PC_MOTION_MODE)==FC_WALK_JUMP_RISE) {
            g_edi=fc_walk_air_lift((uint8_t)g_eax);
            g_eax&=~(unsigned)FC_WALK_REDUCE_LIFT;
            behavior_store8(g_esi+PC_MOTION_FLAGS,g_eax);
        }
        return FC_WALK_MODE_COUNT;
    }
    g_ecx=behavior_byte(g_esi+PC_MOTION_MODE);
    if (g_ecx<FC_WALK_MODE_COUNT) FC_SWITCH(0x444eb0+4*g_ecx);
    return g_ecx;
}

static void walk_idle(void) {
    uint32_t f=g_ebp;
    if (g_ebx) {
        behavior_store8(g_esi+PC_MOTION_IDLE,0);
        return;
    }
    uint8_t delay=(uint8_t)(behavior_byte(g_esi+PC_MOTION_IDLE)+1);
    behavior_store8(g_esi+PC_MOTION_IDLE,delay);
    if (!delay) MEM32(f+16)=16;
    else if (behavior_byte(g_esi+PC_MOTION_CLIP_INDEX) && behavior_byte(g_esi+PC_MOTION_CLIP)==16) {
        behavior_store8(g_esi+PC_MOTION_IDLE,0);
        MEM32(f+16)=16;
    }
}

/* A saved branch has already chosen the profile. Re-reading the current
   actor mode here would lose that choice on an interrupted step. Both
   fast jump poses use the same clip and preserve the incoming thrust. */
static unsigned resumed_profile(unsigned branch) {
    static const FcWalkMode modes[]={
        FC_WALK_USE_JUMP, FC_WALK_JUMP_LAUNCH, FC_WALK_JUMP_PREPARE,
        FC_WALK_FAST_LAUNCH, FC_WALK_FAST_RISE, FC_WALK_RUN_LAUNCH,
        FC_WALK_HARD_LANDING, FC_WALK_FORWARD, FC_WALK_RUN_RISE, FC_WALK_BACK,
        FC_WALK_SLOW_FORWARD, FC_WALK_SLOW_BACK, FC_WALK_SLOW_RIGHT,
        FC_WALK_SLOW_LEFT, FC_WALK_RIGHT, FC_WALK_LEFT, FC_WALK_IDLE
    };
    return modes[branch-7];
}

static void walk_profile(unsigned mode) {
    /* Rising after the delayed launch skips all profile writes. */
    if (mode==FC_WALK_JUMP_RISE || mode>=FC_WALK_MODE_COUNT) return;
    uint32_t f=g_ebp;
    FcWalkProfile step=fc_walk_profile(mode,g_edi);
    if (step.brake) MEM32(f-12)=1;
    if (mode==FC_WALK_IDLE) {
        walk_idle();
        return;
    }
    /* Leave the clip and register updates on their original sides of
       the observed reads and writes for each of the three launch sites. */
    if (mode==FC_WALK_JUMP_LAUNCH) {
        g_eax=MEM32(f-8);
        g_ecx=behavior_byte(g_eax+PC_PLAYER_JUMP_FLAGS);
        behavior_store8(g_esi+PC_MOTION_DELAY,step.delay);
        behavior_store8(g_esi+PC_MOTION_MODE,step.advance_to);
        MEM32(f-52)=step.lift[g_ecx&1];
        MEM32(f+16)=step.clip;
        return;
    }
    if (mode==FC_WALK_FAST_LAUNCH) g_edx=MEM32(f-8);
    if (mode==FC_WALK_RUN_LAUNCH) g_ecx=MEM32(f-8);
    g_edi=step.thrust;
    MEM32(f+16)=step.clip;
    if (step.lateral) MEM32(f-28)=1;
    if (mode==FC_WALK_FAST_LAUNCH) {
        g_eax=behavior_byte(g_edx+PC_PLAYER_JUMP_FLAGS);
        behavior_store8(g_esi+PC_MOTION_MODE,step.advance_to);
        MEM32(f-52)=step.lift[g_eax&1];
    } else if (mode==FC_WALK_RUN_LAUNCH) {
        g_edx=behavior_byte(g_ecx+PC_PLAYER_JUMP_FLAGS);
        behavior_store8(g_esi+PC_MOTION_MODE,step.advance_to);
        MEM32(f-52)=g_edx=step.lift[g_edx&1];
    } else if (mode==FC_WALK_USE_JUMP) {
        if (!(g_eax&FC_WALK_USING)) {
            fc_frame_test8(g_eax,FC_WALK_USING);
            motion_two(0x444514,FC_ENTRY(fc_guest_stancebox),g_esi,1);
        }
        behavior_store8(g_esi+PC_MOTION_FLAGS,behavior_byte(g_esi+PC_MOTION_FLAGS)|FC_WALK_USING);
    }
}

static void walk_drive(unsigned resume) {
    uint32_t f=g_ebp;
    if (resume<=6) walk_profile(walk_mode());
    else if (resume<=23) walk_profile(resumed_profile(resume));
    else if (resume==24) behavior_store8(g_esi+PC_MOTION_FLAGS,g_eax);
    if (resume<=25) {
        uint32_t mode=behavior_byte(g_esi+PC_MOTION_MODE);
        g_ecx=0;
        fc_frame_cmp8(mode,mode?4:1);
        if (mode>=1 && mode<=4) {
            uint32_t actions=MEM32(f+20);
            player_flags(FK_TEST,actions,FC_PLAYER_JUMP,0);
            if (!(actions&FC_PLAYER_JUMP)) {
                unsigned analog=MEM8(f+8);
                g_edx=behavior_al(g_edx,analog);
                if (analog) g_edi=g_edx=fc_shift_signed(MEM32(f-20)*g_edi,7);
                g_ecx=fc_diagonal_direction(actions);
                player_flags(FK_TEST,actions,g_ecx==1?FC_INPUT_STEP_RIGHT:FC_INPUT_STEP_LEFT,0);
            }
        }
    }
    uint32_t diagonal=g_ecx;
    g_ecx=MEM32(f-28);
    g_eax=f-56;
    /* Requested movement first, then fc_guest_pending_impulse. The
       impulse return keeps a small shove alive during idle braking. */
    motion_five(0x44475e,FC_ENTRY(fc_guest_walk_request),g_esi,g_edi,g_ecx,g_eax,diagonal);
    g_edx=f-56;
    motion_two(0x44476b,FC_ENTRY(fc_guest_pending_impulse),g_esi,g_edx);
    g_ebx=MEM32(f-8);
    uint32_t velocity=g_ebx+PC_PLAYER_VELOCITY_X;
    uint32_t x=behavior_word(velocity);
    uint32_t z=behavior_word(velocity+8);
    uint32_t y=behavior_word(velocity+4);
    behavior_store(velocity,x+MEM32(f-56));
    behavior_store(velocity+4,y+MEM32(f-52));
    y=behavior_word(velocity+4);
    behavior_store(velocity+8,z+MEM32(f-48));
    if ((int32_t)y < -0xc0000) behavior_store(velocity+4,0xfff40000);
    if (!g_eax && MEM32(f-12)) {
        x=behavior_word(velocity);
        y=behavior_word(velocity+4);
        z=behavior_word(velocity+8);
        uint32_t data=behavior_word(g_esi+PC_ACTOR_PLAYER);
        int8_t surface=(int8_t)behavior_byte(data+PC_PLAYER_SURFACE_FACTOR);
        if (fc_walk_stopped(fc_largest_component((FcVector){x,y,z}),surface)) {
            behavior_store(velocity+8,0);
            behavior_store(velocity+4,0);
            behavior_store(velocity,0);
        }
    }
}

static void walk_bounds(void) {
    uint32_t f=g_ebp;
    g_edi=g_esi+PC_ACTOR_X;
    g_ebx=behavior_word(g_edi);
    MEM32(f-96)=behavior_word(g_edi+4);
    MEM32(f-92)=behavior_word(g_edi+8);
    uint32_t data=MEM32(f-8);
    uint32_t x=behavior_word(g_edi);
    x+=fc_shift_signed(behavior_word(data+PC_PLAYER_VELOCITY_X),8);
    uint32_t y=behavior_word(g_esi+PC_ACTOR_Y);
    behavior_store(g_edi,x);
    g_edx=fc_shift_signed(behavior_word(data+PC_PLAYER_VELOCITY_Y),8);
    behavior_store(g_esi+PC_ACTOR_Y,y+g_edx);
    g_eax=fc_shift_signed(behavior_word(data+PC_PLAYER_VELOCITY_Z),8);
    uint32_t z=behavior_word(g_esi+PC_ACTOR_Z);
    player_add(z,g_eax);
    g_ecx=z+g_eax;
    behavior_store(g_esi+PC_ACTOR_Z,g_ecx);
    motion_one(0x44489b,FC_ENTRY(fc_guest_mapcell),g_edi);
    if ((int32_t)behavior_word(data+PC_PLAYER_VELOCITY_Y)<=16) return;

    /* Only a rising unit needs a segment query at the upper extent. */
    x=behavior_word(g_edi);
    MEM32(f-128)=MEM32(f-96)+0x24c0;
    y=behavior_word(g_esi+PC_ACTOR_Y);
    player_add(y,0x24c0);
    MEM32(f-120)=x;
    MEM32(f-116)=y+0x24c0;
    MEM32(f-124)=MEM32(f-92);
    g_eax=behavior_word(g_esi+PC_ACTOR_Z);
    g_ecx=f-120;
    g_edx=f-132;
    MEM32(f-132)=g_ebx;
    MEM32(f-112)=g_eax;
    motion_five(0x4448ef,FC_ENTRY(fc_guest_gridwalk),g_edx,g_ecx,0,0,1);
    if (g_eax&7) {
        data=MEM32(f-8);
        x=behavior_word(data+PC_PLAYER_VELOCITY_X);
        behavior_store(data+PC_PLAYER_VELOCITY_Y,0);
        behavior_store(data+PC_PLAYER_VELOCITY_X,(uint32_t)((int32_t)x/2));
        z=behavior_word(data+PC_PLAYER_VELOCITY_Z);
        behavior_store(data+PC_PLAYER_VELOCITY_Z,(uint32_t)((int32_t)z/2));
    }
}

static void walk_support(void) {
    uint32_t f=g_ebp;
    uint32_t y=behavior_word(g_esi+PC_ACTOR_Y);
    uint32_t x=behavior_word(g_esi+PC_ACTOR_X);
    uint32_t z=behavior_word(g_esi+PC_ACTOR_Z);
    player_add(y,0xccc);
    MEM32(f-40)=x;
    MEM32(f-36)=y+0xccc;
    MEM32(f-32)=z;
    g_eax=f-40;
    g_ecx=f-68;
    g_edx=f-80;
    motion_four(0x444952,FC_ENTRY(fc_guest_floorquery),g_eax,g_edx,g_ecx,f-16);
    g_edi=g_eax;
    g_eax=behavior_word(g_esi+PC_ACTOR_PLAYER);
    uint32_t latched=behavior_byte(g_eax+PC_PLAYER_SUPPORT_LATCH);
    fc_frame_test8(latched,latched);
    if (latched) {
        y=behavior_word(g_esi+PC_ACTOR_Y);
        behavior_store(g_eax+PC_PLAYER_VELOCITY_Y,0);
        player_sub(y,192);
        g_edi=y-192;
    }
    g_ecx=MEM32(f-16);
    motion_two(0x444984,FC_ENTRY(fc_guest_carrysupport),g_esi,g_ecx);
    g_edx=behavior_word(g_esi+PC_ACTOR_PLAYER);
    behavior_store8(g_edx+PC_PLAYER_SURFACE_FACTOR,0);
    g_eax=behavior_word(g_esi+PC_ACTOR_PLAYER);
    behavior_store8(g_eax+326,0);
    uint32_t material=MEM32(f-68);
    player_flags(FK_TEST,material,~0xc0u,0);
    MEM32(f-68)=g_eax=material&~0xc0u;
    if (g_eax) {
        g_ecx=g_eax;
        motion_two(0x4449b7,FC_ENTRY(fc_guest_moverstep),g_esi,g_ecx);
    }
    g_edx=MEM32(f-88);
    g_eax=f-80;
    motion_two(0x4449c7,FC_ENTRY(fc_guest_smooth_vector_history),g_eax,g_edx);
    g_ecx=MEM32(f-88);
    motion_one(0x4449d3,FC_ENTRY(fc_guest_normalize),g_ecx);
}

static int walk_ledge(uint32_t mode) {
    uint32_t f=g_ebp;
    if (!fc_walk_jump_retry(mode) || (behavior_byte(g_esi+PC_MOTION_FLAGS)&FC_WALK_STEEP)) return 0;
    g_eax=behavior_word(g_esi+PC_ACTOR_PLAYER);
    g_ecx=behavior_al(g_ecx,behavior_byte(g_eax+PC_PLAYER_SUPPORT_LATCH));
    if ((uint8_t)g_ecx) return 0;
    uint32_t y=MEM32(f-96);
    player_add(y,0xccc);
    MEM32(f-36)=y+0xccc;
    MEM32(f-32)=MEM32(f-92);
    g_eax=f-136;
    g_ecx=f-64;
    g_edx=f-40;
    behavior_store8(g_esi+PC_MOTION_MODE,0);
    MEM32(f+16)=0;
    MEM32(f-40)=g_ebx;
    motion_four(0x444af3,FC_ENTRY(fc_guest_floorquery),g_edx,0,g_ecx,g_eax);
    g_ecx=behavior_word(g_esi+PC_ACTOR_Y);
    if (fc_walk_above_floor(g_ecx,g_eax)) {
        g_ecx-=g_eax;
        return 0;
    }
    g_ecx=MEM32(f-96);
    g_edx=MEM32(f-92);
    behavior_store(g_esi+PC_ACTOR_X,g_ebx);
    behavior_store(g_esi+PC_ACTOR_Y,g_ecx);
    behavior_store(g_esi+PC_ACTOR_Z,g_edx);
    uint32_t raw=MEM32(f-64);
    MEM32(f-64)=g_eax=raw&~0xc0u;
    if (g_eax) {
        player_flags(FK_TEST,raw,~0xc0u,0);
        motion_two(0x444b2d,FC_ENTRY(fc_guest_moverstep),g_esi,g_eax);
    }
    g_eax=MEM32(f-8);
    g_ecx=0;
    behavior_store(g_eax+PC_PLAYER_VELOCITY_X,0);
    behavior_store(g_eax+PC_PLAYER_VELOCITY_Z,0);
    return 1;
}

static void walk_landing(void) {
    uint32_t f=g_ebp;
    g_eax=behavior_word(g_esi+PC_ACTOR_Y);
    if ((int32_t)g_edi>(int32_t)g_eax) {
        uint32_t flags=behavior_byte(g_esi+PC_MOTION_FLAGS);
        g_eax=behavior_al(g_eax,flags);
        if (flags&1) {
            g_ecx=MEM32(f-8);
            behavior_store8(g_esi+PC_MOTION_FLAGS,(flags&~(unsigned)FC_WALK_AIRBORNE)|FC_WALK_LANDED);
            g_eax=0u-behavior_word(g_ecx+PC_PLAYER_VELOCITY_Y);
            behavior_store(g_ecx+PC_PLAYER_VELOCITY_Y,0);
            g_edx=behavior_word(g_esi+PC_MOTION_DESCRIPTOR);
            g_ecx=fc_walk_impact_limit(behavior_byte(g_edx+PC_CLIP_OPTIONS));
            if ((int32_t)g_eax>(int32_t)g_ecx) {
                player_sub(g_eax,g_ecx);
                behavior_store8(g_esi+PC_MOTION_MODE,FC_WALK_HARD_LANDING);
                motion_two(0x444a38,FC_ENTRY(fc_guest_moverimpact),g_esi,g_eax);
                MEM32(f-60)=g_ecx=MEM32(f-60)+g_eax;
            }
        } else if (behavior_byte(g_esi+PC_MOTION_MODE)==FC_WALK_JUMP_RISE) {
            g_eax=MEM32(f-8);
            if ((int32_t)behavior_word(g_eax+PC_PLAYER_VELOCITY_Y)<-64) behavior_store(g_eax+PC_PLAYER_VELOCITY_Y,0);
        }
    } else {
        bool airborne=fc_walk_above_floor(g_eax,g_edi);
        g_eax-=g_edi;
        if (airborne) {
            uint32_t mode=behavior_byte(g_esi+PC_MOTION_MODE);
            g_eax=behavior_al(g_eax,mode);
            if (!walk_ledge(mode)) behavior_store8(g_esi+PC_MOTION_FLAGS,behavior_byte(g_esi+PC_MOTION_FLAGS)|FC_WALK_AIRBORNE);
            return;
        }
    }
    behavior_store(g_esi+PC_ACTOR_Y,g_edi);
}

static void walk_contact(void) {
    uint32_t mode=behavior_byte(g_esi+PC_MOTION_MODE);
    fc_frame_cmp8(mode,FC_WALK_RUN_RISE);
    if (mode==FC_WALK_RUN_RISE) {
        uint32_t flags=behavior_byte(g_esi+PC_MOTION_FLAGS);
        g_eax=behavior_al(g_eax,flags);
        fc_frame_test8(flags,FC_WALK_LANDED);
        if (!(flags&FC_WALK_LANDED)) {
            g_eax|=FC_WALK_AIRBORNE;
            behavior_store8(g_esi+PC_MOTION_FLAGS,g_eax);
            fc_frame_test8(g_eax,g_eax);
        }
    }
    resolve_player_contacts(0x444b6b,0x444b75);

    /* Only the walker selects a clip here. Read both the request and
       the active clip after the contact callbacks. */
    g_ebx=MEM32(g_ebp+16);
    g_ecx=behavior_byte(g_esi+PC_MOTION_CLIP);
    player_sub(g_ebx,g_ecx);
    int change=g_ebx!=g_ecx;
    if (!change) {
        uint32_t active=behavior_byte(g_esi+PC_MOTION_CLIP_INDEX);
        if (!active && g_ebx) {
            player_test(g_ebx);
            change=1;
        }
    }
    if (change) {
        g_eax=g_esi+PC_MOTION_ANIMATION;
        motion_four(0x444ba6,FC_ENTRY(fc_guest_clip_select),g_eax,g_ebx,1,1);
        behavior_store8(g_esi+PC_MOTION_CLIP,g_ebx);
    }
}

static void walk_rate(void) {
    uint32_t f=g_ebp;
    uint32_t mode=behavior_byte(g_esi+PC_MOTION_MODE);
    if (fc_walk_fixed_rate(mode)) {
        fc_frame_cmp8(mode,mode);
        g_edi=160;
        return;
    }
    g_ebx=MEM32(f-8);
    uint32_t x=behavior_word(g_ebx+PC_PLAYER_VELOCITY_X);
    g_ecx=fc_fixed_product(x,x);
    uint32_t y=behavior_word(g_ebx+PC_PLAYER_VELOCITY_Y);
    g_edi=fc_fixed_product(y,y);
    uint32_t z=behavior_word(g_ebx+PC_PLAYER_VELOCITY_Z);
    MEM32(f-12)=MEM32(f+16)=z;
    uint32_t square=fc_fixed_product(z,z);
    g_edx=square&0xffff0000u;
    player_add(square+g_edi,g_ecx);
    g_eax=square+g_edi+g_ecx;
    motion_one(0x444c52,FC_ENTRY(fc_guest_sqrt_q16),g_eax);
    g_edx=behavior_word(g_esi+PC_ACTOR_PLAYER);
    uint32_t material=behavior_i8(g_edx+PC_PLAYER_SURFACE_FACTOR);
    g_edi=fc_shift_signed(g_eax,8);
    if (material) g_edi*=4-material;
    mode=behavior_byte(g_esi+PC_MOTION_MODE);
    uint32_t minimum=fc_walk_minimum_rate(mode);
    player_sub(g_edi,minimum);
    if ((int32_t)g_edi<(int32_t)minimum) g_edi=minimum;
}

static void walk_jump_clip(void) {
    uint32_t clip=g_eax;
    g_eax=g_esi+PC_MOTION_ANIMATION;
    motion_four(0x444d3c,FC_ENTRY(fc_guest_clip_select),g_eax,clip,1,1);
    uint32_t flags=behavior_byte(g_esi+PC_MOTION_FLAGS);
    behavior_store8(g_esi+PC_MOTION_MODE,FC_WALK_RUN_LAUNCH);
    behavior_store8(g_esi+PC_MOTION_FLAGS,flags&0xcf);
    player_test(g_ebx=0);
}

static void walk_slope(void) {
    uint32_t f=g_ebp;
    /* Rate depends on speed, but the jump gate uses the unsmoothed
       normal of the original sample, including after a ledge retry. */
    g_edx=MEM32(f-80);
    g_eax=MEM32(f-72);
    g_ecx=f-108;
    MEM32(f-108)=g_edx;
    MEM32(f-104)=g_eax;
    motion_one(0x444ccb,FC_ENTRY(fc_guest_planar),g_ecx);
    uint32_t flags=behavior_byte(g_esi+PC_MOTION_FLAGS)&0xbf;
    behavior_store8(g_esi+PC_MOTION_FLAGS,flags);
    if ((int32_t)g_eax>0xa000) {
        flags|=64;
        behavior_store8(g_esi+PC_MOTION_FLAGS,flags);
    }
    g_ecx=behavior_al(g_ecx,flags);
    g_ebx=MEM32(f-44);
    player_sub(g_ebx,2);
    if (g_ebx!=2) return;
    flags=behavior_byte(g_esi+PC_MOTION_FLAGS);
    fc_frame_test8(flags,1);
    if (flags&1) return;
    if (flags&FC_WALK_STEEP) {
        player_test(g_ebx=0);
        return;
    }
    int32_t frame=(int32_t)behavior_i16(g_esi+PC_MOTION_FRAME);
    player_sub((uint32_t)frame,frame>=2 && frame<=5?5:frame<18?18:31);
    g_eax=fc_walk_jump_frame(frame);
    walk_jump_clip();
}

static void walk_animate(void) {
    g_eax=g_esi+PC_MOTION_ANIMATION;
    motion_four(0x444d65,FC_ENTRY(fc_guest_clip_step),g_esi,g_eax,g_edi,g_ebx);
    MEM32(g_ebp+16)=g_ecx=g_eax&1;
    if (g_ecx) g_ecx=behavior_byte(g_esi+PC_MOTION_FLAGS)&0xef;
    else if (g_ebx) {
        g_edx=behavior_al(g_edx,8u<<(g_ebx&31));
        g_ecx=behavior_al(g_ebx,behavior_byte(g_esi+PC_MOTION_FLAGS)|(uint8_t)g_edx);
    } else return;
    behavior_store8(g_esi+PC_MOTION_FLAGS,g_ecx);
}

static void walk_events(void) {
    /* Advance returns a completion bit and a low-first stream of six-bit
       events. An interior zero still has its own sound call. */
    g_edi=g_eax>>1;
    while (g_edi) {
        g_eax=g_edi&63;
        unsigned carry=(g_edi>>5)&1;
        g_edi>>=6;
        player_shift(g_edi,carry);
        motion_two(0x444daa,FC_ENTRY(fc_guest_soundloop),g_eax,g_esi);
    }
    g_eax=behavior_word(g_esi+PC_MOTION_DESCRIPTOR);
    if (behavior_byte(g_eax+PC_CLIP_OPTIONS)&4) {
        uint32_t mode=behavior_byte(g_esi+PC_MOTION_MODE);
        if (mode==10 || mode==15) behavior_store8(g_esi+PC_MOTION_MODE,mode+1);
    }
}

static void walk_complete(void) {
    if (!behavior_byte(g_esi+PC_MOTION_CLIP_INDEX)) {
        g_eax=MEM32(g_ebp+16);
        if (g_eax) {
            player_test(g_eax);
            behavior_store8(g_esi+PC_MOTION_MODE,0);
            motion_two(0x444dfb,FC_ENTRY(fc_guest_soundloop),39,g_esi);
        }
    }
    g_eax=--MEM32(g_ebp-84);
}

static void walk_publish(void) {
    g_ebx=g_esi+PC_MOTION_DIRECTION;
    player_add(g_edi,PC_PLAYER_VELOCITY_X);
    g_edi+=PC_PLAYER_VELOCITY_X;
    g_ecx=g_ebx;
    g_edx=behavior_word(g_edi);
    behavior_store(g_ebx,g_edx);
    g_eax=behavior_word(g_edi+4);
    behavior_store(g_ebx+4,g_eax);
    g_edx=behavior_word(g_edi+8);
    behavior_store(g_ebx+8,g_edx);
    motion_one(0x444e31,FC_ENTRY(fc_guest_guidance),g_ebx);
    uint32_t speed=fc_shift_signed(g_eax,11);
    g_eax=speed;
    behavior_store(g_esi+PC_MOTION_SPEED,speed);
    if (!speed) {
        behavior_store(g_ebx,behavior_word(g_esi+PC_MOTION_FACING_X));
        g_edx=behavior_word(g_esi+PC_MOTION_FACING_Y);
        behavior_store(g_ebx+4,g_edx);
        g_eax=behavior_word(g_esi+PC_MOTION_FACING_Z);
        behavior_store(g_ebx+8,g_eax);
    }
    g_ecx=behavior_i16(g_esi+PC_MOTION_FRAME);
    player_add(g_esi,PC_ACTOR_MODEL);
    g_esi+=PC_ACTOR_MODEL;
    motion_two(0x444e6a,FC_ENTRY(fc_guest_frame_bounds),g_esi,g_ecx);
    g_eax=MEM32(g_ebp-60);
    motion_exit(0x88);
}

static void walk_steps(unsigned resume) {
    if (!resume) {
        MEM32(g_ebp-84)=g_eax=MEM32(g_ebp+16);
        if ((int32_t)g_eax<=0) {
            walk_publish();
            return;
        }
        g_edi+=PC_PLAYER_NORMAL_X;
        MEM32(g_ebp-88)=g_edi;
    }
    do {
        if (resume<=6) walk_turn(resume);
        if (resume<=26) {
            walk_drive(resume);
            walk_bounds();
            walk_support();
            walk_landing();
        }
        if (resume<=27) {
            walk_contact();
            walk_rate();
        }
        if (resume<=28) walk_slope();
        else if (resume==29) walk_jump_clip();
        if (resume<=29) walk_animate();
        else if (resume==30) behavior_store8(g_esi+PC_MOTION_FLAGS,g_ecx);
        if (resume<=30) walk_events();
        walk_complete();
        resume=1;
    } while ((int32_t)g_eax>0);
    g_edi=MEM32(g_ebp-8);
    walk_publish();
}

void fc_guest_groundmotion(void) {
    walk_begin();
    walk_steps(0);
}

void fc_guest_resume_groundmotion_0(void) { walk_steps(0); }
void fc_guest_resume_groundmotion_1(void) { walk_steps(1); }
void fc_guest_resume_groundmotion_2(void) { walk_steps(2); }
void fc_guest_resume_groundmotion_3(void) { walk_steps(3); }
void fc_guest_resume_groundmotion_4(void) { walk_steps(4); }
void fc_guest_resume_groundmotion_5(void) { walk_steps(5); }
void fc_guest_resume_groundmotion_6(void) { walk_steps(6); }
void fc_guest_resume_groundmotion_7(void) { walk_steps(7); }
void fc_guest_resume_groundmotion_8(void) { walk_steps(8); }
void fc_guest_resume_groundmotion_9(void) { walk_steps(9); }
void fc_guest_resume_groundmotion_10(void) { walk_steps(10); }
void fc_guest_resume_groundmotion_11(void) { walk_steps(11); }
void fc_guest_resume_groundmotion_12(void) { walk_steps(12); }
void fc_guest_resume_groundmotion_13(void) { walk_steps(13); }
void fc_guest_resume_groundmotion_14(void) { walk_steps(14); }
void fc_guest_resume_groundmotion_15(void) { walk_steps(15); }
void fc_guest_resume_groundmotion_16(void) { walk_steps(16); }
void fc_guest_resume_groundmotion_17(void) { walk_steps(17); }
void fc_guest_resume_groundmotion_18(void) { walk_steps(18); }
void fc_guest_resume_groundmotion_19(void) { walk_steps(19); }
void fc_guest_resume_groundmotion_20(void) { walk_steps(20); }
void fc_guest_resume_groundmotion_21(void) { walk_steps(21); }
void fc_guest_resume_groundmotion_22(void) { walk_steps(22); }
void fc_guest_resume_groundmotion_23(void) { walk_steps(23); }
void fc_guest_resume_groundmotion_24(void) { walk_steps(24); }
void fc_guest_resume_groundmotion_25(void) { walk_steps(25); }
void fc_guest_resume_groundmotion_26(void) { walk_steps(26); }
void fc_guest_resume_groundmotion_27(void) { walk_steps(27); }
void fc_guest_resume_groundmotion_28(void) { walk_steps(28); }
void fc_guest_resume_groundmotion_29(void) { walk_steps(29); }
void fc_guest_resume_groundmotion_30(void) { walk_steps(30); }
void fc_guest_resume_groundmotion_31(void) { walk_steps(31); }
