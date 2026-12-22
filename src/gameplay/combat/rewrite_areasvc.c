/* Point and chain requests share a deadline and two generation-checked
   actor references. The other four effects hold slots until their final pulse. */
#include "math/native_integer.h"
#include "rewrite_areasvc_frame.h"
#include "gameplay/weapons/rewrite_pulse_layout.h"
#include "rendering/effects/rewrite_dome_layout.h"
#include "gameplay/weapons/rewrite_weapon_layout.h"
#include "gameplay/actors/actor_class.h"

enum { AREA_LAST=0x4a2c90 };

void fc_guest_areareset(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=10;
    MEM32(sp-8)=PC_AREA_POINT_BYTES;
    MEM32(sp-12)=PC_AREA_POINTS;
    areasvc_store16(AREA_LAST,65535);
    areasvc_call(0x44ce62,FC_ENTRY(fc_guest_recordcreate),sp-16,3);
    AREASVC_INVOKE(sp,0x44ce73,FC_ENTRY(fc_guest_recordcreate),PC_AREA_CHAINS,PC_AREA_CHAIN_BYTES,10);
    g_eax=0;
    for (uint32_t slot=PC_PULSE_SLOTS;slot<PC_PULSE_SLOT_END;slot+=4)
        areasvc_store(slot,0);
    areasvc_store(PC_AREA_PENDING_SOURCE,0);
    g_esp=sp+4;
}

/* A recycled actor can keep the same address. Clear only the pointer. */
static void area_check_actor(uint32_t node,unsigned actor,unsigned identity) {
    g_ecx=areasvc_word(node+actor);
    if (!g_ecx) return;
    g_edx=areasvc_word(node+identity);
    g_esi=areasvc_word(g_ecx+PC_ACTOR_ID);
    if (g_edx!=g_esi) areasvc_store(node+actor,0);
}

static void area_sweep(uint32_t marker,uint32_t release) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebx;
    g_ebx=MEM32(sp+4);
    MEM32(sp-8)=g_ebp;
    MEM32(sp-12)=g_esi;
    g_eax=areasvc_word(g_ebx+PC_AREA_LIST_FIRST);
    g_ebp=g_esi=0;
    player_sub(g_eax,0);
    if (g_eax) {
        MEM32(sp-16)=g_edi;
        do {
            g_ecx=fc_frame_low8(g_ecx,areasvc_byte(g_eax+marker));
            g_edi=areasvc_word(g_eax+PC_AREA_NEXT);
            if (g_ecx&FC_AREA_RELEASE) {
                fc_frame_test8(g_ecx,FC_AREA_RELEASE);
                AREASVC_INVOKE(sp-16,release,FC_ENTRY(fc_guest_recordreturn),g_ebx,g_esi,g_eax);
            } else {
                area_check_actor(g_eax,PC_AREA_RECIPIENT,PC_AREA_RECIPIENT_ID);
                area_check_actor(g_eax,PC_AREA_SOURCE,PC_AREA_SOURCE_ID);
                g_esi=g_eax;
            }
            player_sub(g_edi,g_ebp);
            g_eax=g_edi;
        } while (g_edi!=g_ebp);
        g_edi=MEM32(sp-16);
    }
    g_esi=MEM32(sp-12);
    g_ebp=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}
void fc_guest_pointsweep(void) { area_sweep(PC_POINT_FLAGS,0x44c540); }
void fc_guest_chainsweep(void) { area_sweep(PC_CHAIN_FLAGS,0x44c5a0); }

void fc_guest_areatick(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    g_edi=MEM32(sp+4);
    AREASVC_INVOKE(sp-8,0x44c377,FC_ENTRY(fc_guest_areadelayed),g_edi);
    AREASVC_INVOKE(sp-8,0x44c385,FC_ENTRY(fc_guest_pointsweep),PC_AREA_POINTS,g_edi);
    AREASVC_INVOKE(sp-8,0x44c393,FC_ENTRY(fc_guest_chainsweep),PC_AREA_CHAINS,g_edi);
    g_esi=PC_PULSE_SLOTS;
    do {
        g_eax=areasvc_word(g_esi);
        player_test(g_eax);
        if (g_eax) {
            AREASVC_INVOKE(sp-8,0x44c3a8,FC_ENTRY(fc_guest_pulsestep),g_eax,g_edi);
            if ((uint8_t)g_eax!=1) {
                fc_frame_cmp8(g_eax,1);
                g_eax=areasvc_word(g_esi);
                AREASVC_INVOKE(sp-8,0x44c3b7,FC_ENTRY(fc_guest_areastatefree),g_eax);
                areasvc_store(g_esi,0);
            }
        }
        g_esi+=4;
        player_sub(g_esi,PC_PULSE_SLOT_END);
    } while ((int32_t)g_esi<PC_PULSE_SLOT_END);
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_areadraw(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=PC_PULSE_SLOTS;
    do {
        g_eax=areasvc_word(g_esi);
        player_test(g_eax);
        if (g_eax) AREASVC_INVOKE(sp-4,0x44cd9d,FC_ENTRY(fc_guest_areaflash),g_eax);
        g_esi+=4;
        player_sub(g_esi,PC_PULSE_SLOT_END);
    } while ((int32_t)g_esi<PC_PULSE_SLOT_END);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_areaflash(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+4);
    if (areasvc_byte(g_eax+PC_PULSE_FLAGS)&PC_PULSE_ACTIVE) {
        uint32_t draws=areasvc_byte(g_eax+PC_PULSE_FLASH_DRAWS);
        /* The caller receives the low byte of blue in its argument slot.
           The renderer also sees the original upper bytes of all colors. */
        if ((int8_t)draws>0) {
            uint32_t green=areasvc_byte(g_eax+PC_PULSE_FLASH_COLOR+1);
            player_flags(FK_NARROW(FK_DEC,24),draws<<24,1u<<24,0);
            areasvc_store8(g_eax+PC_PULSE_FLASH_DRAWS,draws-1);
            MEM8(sp-4)=areasvc_byte(g_eax+PC_PULSE_FLASH_COLOR);
            uint32_t blue=areasvc_byte(g_eax+PC_PULSE_FLASH_COLOR+2);
            MEM8(sp-8)=green;
            MEM8(sp+4)=blue;
        } else {
            fc_frame_test8(draws,draws);
            uint32_t red=areasvc_byte(g_eax+PC_PULSE_COLOR);
            uint32_t green=areasvc_byte(g_eax+PC_PULSE_COLOR+1);
            MEM8(sp-4)=red;
            uint32_t blue=areasvc_byte(g_eax+PC_PULSE_COLOR+2);
            MEM8(sp-8)=green;
            MEM8(sp+4)=blue;
        }
        MEM32(sp-12)=MEM32(sp+4);
        g_edx=MEM32(sp-8);
        g_ecx=MEM32(sp-4);
        MEM32(sp-16)=g_edx;
        g_edx=fc_frame_low16(g_edx,areasvc_half(g_eax+PC_PULSE_RADIUS));
        MEM32(sp-20)=g_ecx;
        MEM32(sp-24)=MEM32(sp-28)=MEM32(sp-32)=0;
        MEM32(sp-36)=g_edx;
        g_edx=areasvc_word(g_eax+PC_PULSE_DOME);
        g_ecx=g_eax+PC_PULSE_BASIS;
        MEM32(sp-40)=g_ecx;
        MEM32(sp-44)=g_edx;
        areasvc_call(0x44ce3e,FC_ENTRY(fc_guest_domedraw),sp-48,9);
    }
    player_add(sp-8,8);
    g_esp=sp+4;
}

void fc_guest_areasound(void) {
    g_eax=MEM32(g_esp+4);
    g_ecx=areasvc_word(g_eax+PC_ACTOR_PLAYER);
    g_edx=(int16_t)areasvc_half(pc_ammo(g_ecx,0,FC_AMMO_BOOST))>0;
    player_add(g_edx,50);
    g_edx+=50;
    AREASVC_INVOKE(g_esp,0x45a32b,FC_ENTRY(fc_guest_soundrepeat),g_eax,g_edx);
    g_esp+=4;
}

void fc_guest_pointfind(void) {
    uint32_t sp=g_esp;
    g_eax=areasvc_word(MEM32(sp+4)+PC_AREA_LIST_FIRST);
    if (g_eax) {
        g_ecx=MEM32(sp+8);
        g_edx=fc_frame_low8(g_edx,FC_AREA_ENDING);
        do {
            if (areasvc_word(g_eax+PC_AREA_SOURCE)==g_ecx) {
                uint32_t state=areasvc_byte(g_eax+PC_POINT_FLAGS);
                if (!(state&FC_AREA_ENDING)) {
                    fc_frame_test8(state,FC_AREA_ENDING);
                    g_esp=sp+4;
                    return;
                }
            }
            g_eax=areasvc_word(g_eax+PC_AREA_NEXT);
        } while (g_eax);
    }
    player_test(0);
    g_esp=sp+4;
}

/* Check every active player. An early match does not skip the following
   callbacks or their writes to the shared temporary vector. */
static void point_visibility(uint32_t f) {
    g_esi=0;
    player_test(g_eax);
    while ((int32_t)g_esi<(int32_t)g_eax) {
        g_eax=f+12;
        AREASVC_INVOKE(f,0x44ae32,FC_ENTRY(fc_guest_effectcenter),g_esi,g_eax);
        g_ecx=areasvc_word(g_edi+52);
        g_edx=MEM32(f+12);
        g_eax=MEM32(f+16);
        g_ecx-=g_edx;
        g_edx=areasvc_word(g_edi+56);
        MEM32(f+24)=g_ecx;
        g_ecx=MEM32(f+20);
        g_edx-=g_eax;
        g_eax=areasvc_word(g_edi+60);
        player_sub(g_eax,g_ecx);
        g_eax-=g_ecx;
        g_ecx=f+24;
        MEM32(f-4)=g_ecx;
        MEM32(f+28)=g_edx;
        MEM32(f+32)=g_eax;
        areasvc_call(0x44ae66,FC_ENTRY(fc_guest_length),f-8,1);
        if (fc_point_in_range(g_eax)) g_ebx=fc_frame_low8(g_ebx,1);
        g_eax=areasvc_word(0x511f50);
        ++g_esi;
        player_sub(g_esi,g_eax);
    }
}

static void point_create(uint32_t f) {
    g_edx=MEM32(f+120);
    g_eax=MEM32(f+124);
    areasvc_store(g_esi+12,g_edx);
    areasvc_store(g_esi+PC_AREA_SOURCE,g_ebx);
    areasvc_store(g_esi+PC_AREA_RECIPIENT,g_eax);
    if (g_ebx) {
        g_ecx=areasvc_word(g_ebx+PC_ACTOR_ID);
        areasvc_store(g_esi+PC_AREA_SOURCE_ID,g_ecx);
    }
    if (g_eax) {
        g_edx=areasvc_word(g_eax+PC_ACTOR_ID);
        areasvc_store(g_esi+PC_AREA_RECIPIENT_ID,g_edx);
    }
    /* The optional launch record retains its unwritten bytes. */
    MEM8(f+109)=0;
    if (g_edi) {
        MEM32(f+104)=g_edi;
        MEM8(f+109)=64;
    }
    g_eax=fc_frame_low8(g_eax,MEM8(f+132));
    fc_frame_test8(g_eax,g_eax);
    if ((int8_t)g_eax>=0) {
        MEM8(f+108)=(uint8_t)g_eax;
        MEM8(f+109)|=32;
        fc_frame_test8(MEM8(f+109),MEM8(f+109));
        g_ecx=g_esi+PC_AREA_ORIGIN;
        g_edx=(uint8_t)g_eax;
        AREASVC_INVOKE(f,0x44af14,FC_ENTRY(fc_guest_frame_socket),g_edi,g_edx,g_ecx);
    }
    AREASVC_INVOKE(f,0x44af1d,FC_ENTRY(fc_guest_matches_player_impact),g_ebx);
    g_edi=MEM32(f+136);
    g_edx=areasvc_byte(g_edi+15);
    g_ecx=PC_FX_MODES+fc_effect_bank_offset(g_eax,g_edx);
    g_edx=areasvc_byte(g_ecx)&0xfbu;
    areasvc_store8(g_ecx,g_edx);
    g_ecx=g_esi+PC_AREA_HANDLER;
    MEM32(f-4)=g_ecx;
    areasvc_store(g_esi+PC_AREA_CALLBACK,0x44afd0);
    areasvc_store(g_ecx,g_esi);
    areasvc_store(g_esi+PC_AREA_REMAINING,FC_POINT_DURATION);
    MEM32(f-8)=g_eax;
    uint32_t mask=MEM8(f+109)?UINT32_MAX:0;
    g_edx=areasvc_byte(g_edi+15);
    g_ecx=f+36;
    player_flags(FK_TEST,mask,g_ecx,0);
    g_eax=mask&g_ecx;
    MEM32(f-12)=g_eax;
    MEM32(f-16)=g_edx;
    MEM32(f-20)=g_ebx;
    areasvc_call(0x44af74,FC_ENTRY(fc_guest_effectrequest),f-24,5);
    if (g_eax) {
        g_eax=fc_frame_low16(g_eax,areasvc_half(g_edi));
        areasvc_store16(g_esi+PC_AREA_AMOUNT,g_eax);
        g_ecx=fc_frame_low8(g_ecx,areasvc_byte(g_edi+14));
        areasvc_store8(g_esi+PC_AREA_IMPACT_EFFECT,g_ecx);
        areasvc_store8(g_esi+PC_POINT_FLAGS,0);
    } else {
        areasvc_store8(g_esi+PC_POINT_FLAGS,FC_AREA_RELEASE);
    }
}

void fc_guest_pointrequest(void) {
    uint32_t sp=g_esp,f=sp-112;
    g_eax=areasvc_word(0x511f50);
    MEM32(f+8)=g_ebx;
    g_ebx=fc_frame_low8(g_ebx,MEM8(sp+20));
    MEM32(f+4)=g_esi;
    MEM32(f)=g_edi;
    g_edi=MEM32(sp+16);
    point_visibility(f);
    if ((uint8_t)g_ebx) {
        fc_frame_test8(g_ebx,g_ebx);
        g_ebx=MEM32(sp+4);
        AREASVC_INVOKE(f,0x44ae93,FC_ENTRY(fc_guest_pointfind),PC_AREA_POINTS,g_ebx);
        if (g_eax) {
            g_ecx=MEM32(sp+12);
            areasvc_store(g_eax+PC_AREA_REMAINING,FC_POINT_DURATION);
            areasvc_store(g_eax+PC_AREA_RECIPIENT,g_ecx);
            if (g_ecx) {
                g_edx=areasvc_word(g_ecx+PC_ACTOR_ID);
                areasvc_store(g_eax+PC_AREA_RECIPIENT_ID,g_edx);
            }
        } else {
            player_test(0);
            AREASVC_INVOKE(f,0x44aea8,FC_ENTRY(fc_guest_recordtake),PC_AREA_POINTS);
            g_esi=g_eax;
            if (g_esi) point_create(f);
        }
    }
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_ebx=MEM32(f+8);
    player_add(sp-100,100);
    g_esp=sp+4;
}

/* The target argument holds the squared Z term between the two radius
   reads. Keep the individual terms live for the callback and flags. */
static int point_overlaps(uint32_t target_slot,uint32_t delta) {
    uint32_t target=g_ecx,leaf=g_esi;
    uint32_t cx=areasvc_word(target+PC_ACTOR_BOUND_CENTER);
    uint32_t cy=areasvc_word(target+PC_ACTOR_BOUND_CENTER+4);
    uint32_t dx=areasvc_word(leaf+PC_LEAF_X)-cx;
    uint32_t dy=areasvc_word(leaf+PC_LEAF_Y)-cy;
    areasvc_store(delta,dx);
    uint32_t z=areasvc_word(leaf+PC_LEAF_Z);
    areasvc_store(delta+4,dy);
    areasvc_store(delta+8,z-areasvc_word(target+PC_ACTOR_BOUND_CENTER+8));

    g_edi=areasvc_square(delta);
    g_ebx=areasvc_square(delta+4);
    g_eax=areasvc_square(delta+8);
    g_edx=areasvc_i16(leaf+PC_LEAF_RADIUS);
    areasvc_store(target_slot,g_eax);
    g_edx+=areasvc_i16(target+PC_AREA_ACTOR_RADIUS);
    g_eax=areasvc_word(target_slot)+g_ebx+g_edi;
    g_edi=fc_area_radius_squared(g_edx);
    return areasvc_contact(g_eax,g_edi);
}

/* Reuse the delta vector as the method 14 packet. Store the signed
   amount and kind separately, preserving the top byte of the Y word. */
static void point_impact(uint32_t f,uint32_t packet) {
    areasvc_store8(packet+PC_IMPACT_KIND,FC_POINT_IMPACT_KIND);
    MEM32(f-4)=0;
    g_edx=areasvc_half(g_edi+PC_AREA_AMOUNT);
    g_eax=areasvc_word(g_edi+PC_AREA_SOURCE);
    areasvc_store16(packet+PC_IMPACT_AMOUNT,g_edx);
    player_test(0);
    g_edx=areasvc_half(g_eax+PC_ACTOR_NUMBER);
    areasvc_store(packet+PC_PACKET_SOURCE,g_eax);
    g_eax=packet;
    areasvc_store(packet,g_edx);
    MEM32(f-8)=packet;
    MEM32(f-12)=g_ecx;
    MEM32(f-16)=FC_HIT_IMPACT;
    areasvc_callback(0x44b523,g_ecx+PC_ACTOR_METHOD,f-20,4);

    /* A recipient can change the request. Read flags after the leaf write. */
    areasvc_store8(g_esi+PC_LEAF_LIFE,FC_POINT_HIT_LIFE);
    uint8_t flags=areasvc_byte(g_edi+PC_POINT_FLAGS);
    FcPointHit hit=fc_point_after_hit(flags);
    g_eax=fc_frame_low8(g_eax,hit.flags);
    fc_frame_test8(flags,FC_POINT_STOP_AFTER_HIT);
    if (hit.write) {
        fc_frame_test8(g_eax,g_eax);
        areasvc_store8(g_edi+PC_POINT_FLAGS,g_eax);
    }
}

void fc_guest_pointcontact(void) {
    uint32_t sp=g_esp,f=sp-28;
    MEM32(sp-4)=g_ebp;
    g_ebp=sp-4;
    g_ecx=areasvc_word(sp+8);
    MEM32(sp-20)=g_ebx;
    MEM32(sp-24)=g_esi;
    MEM32(sp-28)=g_edi;
    player_test(g_ecx);
    if (g_ecx) {
        uint32_t delta=sp-16;
        g_esi=areasvc_word(sp+12);
        if (point_overlaps(sp+8,delta)) {
            g_edi=areasvc_word(sp+4);
            point_impact(f,delta);
        }
    }
    g_edi=MEM32(sp-28);
    g_esi=MEM32(sp-24);
    g_ebx=MEM32(sp-20);
    g_ebp=MEM32(sp-4);
    g_esp=sp+4;
}

static int point_nearby(void) {
    g_ecx=areasvc_word(g_eax+PC_ACTOR_ID);
    if ((int32_t)g_ecx<=0) return 0;
    g_edx=areasvc_word(g_ebx+PC_AREA_SOURCE);
    g_ecx=fc_frame_low16(g_ecx,areasvc_half(g_edx+PC_ACTOR_NUMBER));
    int filtered=(uint16_t)g_ecx==areasvc_half(g_eax+PC_ACTOR_NUMBER) ||
                 (areasvc_byte(g_eax+PC_ACTOR_FLAGS)&FC_ACTOR_REJECT_HITS);
    if (!filtered) {
        g_ecx=fc_frame_low8(g_ecx,areasvc_byte(g_edx+PC_ACTOR_TEAM));
        filtered=(uint8_t)g_ecx==areasvc_byte(g_eax+PC_ACTOR_TEAM);
        if (!filtered) {
            g_ecx=fc_frame_low8(g_ecx,areasvc_byte(g_eax+PC_ACTOR_CLASS));
            uint8_t kind=(uint8_t)g_ecx;
            filtered=kind==2 || kind==7 || kind==15;
        }
    }
    if (filtered && areasvc_byte(g_eax+PC_ACTOR_CLASS)!=25) return 0;
    g_ecx=areasvc_word(g_eax+PC_ACTOR_BOUND_CENTER);
    g_esi=areasvc_word(g_edx+PC_ACTOR_BOUND_CENTER);
    g_edi=areasvc_word(g_edx+PC_ACTOR_BOUND_CENTER+4);
    g_ecx-=g_esi;
    g_esi=areasvc_word(g_eax+PC_ACTOR_BOUND_CENTER+4)-g_edi;
    g_edi=areasvc_word(g_eax+PC_ACTOR_BOUND_CENTER+8);
    g_edi-=areasvc_word(g_edx+PC_ACTOR_BOUND_CENTER+8);
    g_edx=(uint32_t)((int32_t)g_ecx>>31);
    g_ecx=fc_magnitude32(g_ecx);
    if ((int32_t)g_ecx>=FC_POINT_AXIS_LIMIT) return 0;
    g_ecx=(uint32_t)((int32_t)g_esi>>31);
    g_esi=fc_magnitude32(g_esi);
    if ((int32_t)g_esi>=FC_POINT_AXIS_LIMIT) return 0;
    g_ecx=(uint32_t)((int32_t)g_edi>>31);
    g_edi=fc_magnitude32(g_edi);
    player_sub(g_edi,FC_POINT_AXIS_LIMIT);
    return (int32_t)g_edi<FC_POINT_AXIS_LIMIT;
}

/* The callback may change the actor count. Fetch it after every visit.
   The caller's argument slots double as the cursor and the actor index. */
static void point_scan(uint32_t f) {
    g_edx=areasvc_word(g_ebx+PC_AREA_RECIPIENT);
    fc_frame_test8(g_eax,g_eax);
    AREASVC_INVOKE(f,0x44b2fc,FC_ENTRY(fc_guest_pointcontact),g_ebx,g_edx,g_ebp);
    g_eax=areasvc_word(PC_ACTIVE_COUNT);
    MEM32(f+104)=0;
    if ((int32_t)g_eax<=0) return;
    MEM32(f+100)=PC_ACTIVE_SLOTS;
    do {
        g_eax=areasvc_word(MEM32(f+100));
        if (point_nearby()) AREASVC_INVOKE(f,0x44b3b1,FC_ENTRY(fc_guest_pointcontact),g_ebx,g_eax,g_ebp);
        g_eax=MEM32(f+104);
        g_edx=MEM32(f+100);
        g_ecx=areasvc_word(PC_ACTIVE_COUNT);
        MEM32(f+104)=++g_eax;
        g_edx+=4;
        MEM32(f+100)=g_edx;
    } while ((int32_t)g_eax<(int32_t)g_ecx);
}

static void point_world_hit(uint32_t f) {
    g_edx=areasvc_i16(g_ebp+PC_LEAF_RADIUS);
    uint32_t state=areasvc_byte(g_ebp+PC_LEAF_FLAGS)|1;
    areasvc_store8(g_ebp+PC_LEAF_FLAGS,state);
    g_eax=areasvc_word(g_ebx+PC_AREA_SOURCE);
    player_shift(g_edx<<4,(g_edx>>28)&1);
    g_edx<<=4;
    MEM32(f-4)=0;
    MEM32(f-8)=g_eax;
    MEM8(f+93)=5;
    MEM32(f+20)=g_edx;
    areasvc_call(0x44b447,FC_ENTRY(fc_guest_matches_player_impact),f-12,1);
    g_edx=fc_frame_low8(g_edx,areasvc_byte(g_ebx+PC_AREA_IMPACT_EFFECT));
    g_ecx=f+20;
    MEM32(f-8)=g_eax;
    MEM32(f-12)=g_ecx;
    MEM32(f-16)=g_edx;
    MEM32(f-20)=0;
    areasvc_call(0x44b45b,FC_ENTRY(fc_guest_effectrequest),f-24,5);
}

void fc_guest_pointstep(void) {
    uint32_t sp=g_esp,f=sp-96;
    g_eax=MEM32(sp+4);
    g_ecx=areasvc_word(g_eax+PC_FX_DEFINITION);
    fc_frame_save(sp-80);
    g_edx=fc_frame_low8(g_edx,areasvc_byte(g_ecx+PC_FX_DEF_KIND));
    if ((uint8_t)g_edx==FC_AREA_RIBBON) {
        g_ebp=areasvc_word(g_eax+PC_RIBBON_FIRST_LEAF);
        MEM32(f+16)=0;
        if (g_ebp) g_ebx=MEM32(sp+8);
        while (g_ebp) {
            if (!(areasvc_byte(g_ebx+PC_POINT_FLAGS)&FC_AREA_SKIP_CONTACT)) {
                g_eax=fc_frame_low8(g_eax,areasvc_byte(g_ebp+PC_LEAF_LIFE));
                if ((int8_t)g_eax<=0) point_scan(f);
            }
            g_eax=MEM32(f+16);
            MEM32(f-4)=1;
            g_edx=f+36;
            MEM32(f-8)=0;
            player_test(g_eax);
            MEM32(f-12)=g_edx;
            if (g_eax) {
                g_ecx=g_ebp+PC_LEAF_X;
                player_add(g_eax,PC_LEAF_X);
                g_eax+=PC_LEAF_X;
                MEM32(f-16)=g_ecx;
                MEM32(f-20)=g_eax;
                areasvc_call(0x44b3f4,FC_ENTRY(fc_guest_gridwalk),f-24,5);
            } else {
                g_eax=g_ebp+PC_LEAF_X;
                g_ecx=g_ebx+PC_AREA_ORIGIN;
                MEM32(f-16)=g_eax;
                MEM32(f-20)=g_ecx;
                areasvc_call(0x44b40a,FC_ENTRY(fc_guest_gridwalk),f-24,5);
            }
            if (g_eax) {
                point_world_hit(f);
                break;
            }
            MEM32(f+16)=g_ebp;
            g_ebp=areasvc_word(g_ebp+PC_LEAF_NEXT);
        }
    }
    fc_frame_return(sp-80);
    player_add(sp-80,80);
    g_esp=sp+4;
}

enum { AREA_RECIPIENT=0x4a2c68, AREA_OWNER=0x4a2c6c,
       AREA_END=0x4a2c78, AREA_ORIGIN=0x4a2c84 };

static uint32_t area_link(uint32_t key) {
    uint32_t ptr=areasvc_word(key);
    if (ptr) {
        uint32_t generation=areasvc_word(key+8);
        uint32_t live=areasvc_word(ptr+8);
        /* The endpoint calls inherit these last generation comparisons. */
        if (key==AREA_RECIPIENT) g_esi=live;
        else { g_esi=generation; g_edi=live; }
        if (generation!=live) {
            areasvc_store(key,0);
            return 0;
        }
    }
    return ptr;
}

static void area_arrive(uint32_t f) {
    player_test(g_ecx);
    AREASVC_INVOKE(f,0x44c460,FC_ENTRY(fc_guest_endpointfixed),AREA_ORIGIN,0,256,0);
    g_esi=g_eax;
    AREASVC_INVOKE(f,0x44c478,FC_ENTRY(fc_guest_endpointfixed),AREA_END,0,256,0);
    AREASVC_INVOKE(f,0x44c4a0,FC_ENTRY(fc_guest_strandbuild),g_esi,g_eax,4,1,255,96,0,2048,0,0,0,0,0,1);
    g_ecx=areasvc_word(AREA_RECIPIENT);
    player_add(g_ecx,92);
    g_ecx+=92;
    AREASVC_INVOKE(f,0x44c4b7,FC_ENTRY(fc_guest_separation),AREA_END,g_ecx);
    g_ecx=areasvc_word(AREA_RECIPIENT);
    g_esi=areasvc_i16(AREA_LAST+4);
    g_edx=(areasvc_i16(g_ecx+110)+g_esi)<<4;
    if ((int32_t)g_eax<(int32_t)g_edx) {
        MEM16(f+12)=areasvc_half(AREA_LAST+2);
        player_test(0);
        g_eax=areasvc_word(AREA_OWNER);
        MEM8(f+14)=8;
        MEM32(f-4)=0;
        g_edx=areasvc_half(g_eax+20);
        MEM32(f+16)=g_eax;
        g_eax=f+8;
        MEM32(f+8)=g_edx;
        MEM32(f-8)=g_eax;
        MEM32(f-12)=g_ecx;
        MEM32(f-16)=14;
        areasvc_callback(0x44c506,g_ecx+4,f-20,4);
    }
}

void fc_guest_areadelayed(void) {
    uint32_t sp=g_esp,f=sp-20;
    g_edx=fc_frame_low16(g_edx,areasvc_half(AREA_LAST));
    MEM32(f+4)=g_esi;
    MEM32(f)=g_edi;
    if ((int16_t)g_edx>=0) {
        g_ecx=area_link(AREA_RECIPIENT);
        g_eax=area_link(AREA_OWNER);
        /* Zero is still a live deadline. Dispatch on the first negative tick. */
        g_edx=fc_frame_low16(g_edx,g_edx-MEM16(sp+4));
        areasvc_store16(AREA_LAST,g_edx);
        if ((int16_t)g_edx<0 && g_eax && g_ecx) area_arrive(f);
    }
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    player_add(sp-12,12);
    g_esp=sp+4;
}

/* An initially negative deadline skips even the elapsed argument read.
   The remaining word stays live in a different register in each caller. */
static int area_expired(uint32_t node,uint32_t elapsed_slot,uint32_t *clock) {
    uint32_t remaining=areasvc_word(node+PC_AREA_REMAINING);
    uint32_t elapsed=fc_area_timed(remaining)?MEM32(elapsed_slot):0;
    FcAreaDeadline next=fc_area_deadline(remaining,elapsed);
    *clock=next.remaining;
    if (next.tick) areasvc_store(node+PC_AREA_REMAINING,next.remaining);
    return next.expired;
}

static uint32_t area_mark(uint32_t address,unsigned mask) {
    uint32_t v=areasvc_byte(address)|mask;
    areasvc_store8(address,v);
    return v;
}

static void area_timeout(uint32_t f,uint32_t site,uint32_t effect) {
    MEM32(f-4)=0;
    MEM32(f-8)=0;
    MEM32(f-12)=effect;
    MEM32(f-16)=8;
    areasvc_callback(site,effect+PC_FX_METHOD,f-20,4);
}

/* Recheck the chain's source after method 8. Even a detached chain
   takes this step, with the ending flag visible to wall handling. */
static void chain_tick(uint32_t f) {
    g_edi=MEM32(f+16);
    g_eax=areasvc_word(g_edi+PC_FX_DEFINITION);
    if (areasvc_byte(g_eax+PC_FX_DEF_KIND)!=FC_AREA_RIBBON) return;
    g_ecx=areasvc_word(g_edi+PC_FX_ATTACHMENT);
    g_edx=areasvc_word(g_ecx+PC_FX_LINK_HANDLER);
    g_esi=areasvc_word(g_edx);
    if (area_expired(g_esi,f+20,&g_eax)) {
        g_ecx=fc_frame_low8(g_ecx,area_mark(g_esi+PC_CHAIN_FLAGS,FC_AREA_ENDING));
        if (g_edi) {
            player_test(g_edi);
            area_timeout(f,0x44b848,g_edi);
        }
    }
    g_eax=areasvc_word(g_esi+PC_AREA_SOURCE);
    player_test(g_eax);
    if (!g_eax) {
        g_ecx=fc_frame_low8(g_ecx,area_mark(g_esi+PC_CHAIN_FLAGS,FC_AREA_ENDING));
        g_eax=area_mark(g_edi+PC_FX_FLAGS,1);
        fc_frame_test8(g_eax,g_eax);
    }
    AREASVC_INVOKE(f,0x44b868,FC_ENTRY(fc_guest_chainstep),g_edi,g_esi);
}

void fc_guest_chaincallback(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+4);
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    switch (g_eax) {
    case 1:
        chain_tick(sp-8);
        break;
    case 2:
        g_eax=MEM32(sp+8);
        g_ecx=areasvc_word(g_eax+PC_FX_ATTACHMENT);
        g_edx=areasvc_word(g_ecx+PC_FX_LINK_HANDLER);
        g_eax=areasvc_word(g_edx);
        g_ecx=fc_frame_low8(g_ecx,area_mark(g_eax+PC_CHAIN_FLAGS,FC_AREA_RELEASE));
        break;
    case 3:
        g_eax=MEM32(sp+8);
        g_ecx=areasvc_word(g_eax+PC_FX_DEFINITION);
        if (areasvc_byte(g_ecx+PC_FX_DEF_KIND)==FC_AREA_RIBBON) {
            g_edx=(areasvc_half(g_eax+PC_RIBBON_FLAGS)&0xfff7u)|1;
            areasvc_store16(g_eax+PC_RIBBON_FLAGS,g_edx);
        }
        g_ecx=fc_frame_low8(g_ecx,area_mark(g_eax+PC_FX_MODE,1));
        break;
    }
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    g_eax=0;
    player_test(0);
    g_esp=sp+4;
}

enum { AREA_FLOW=0x4a2c60 };

static void point_activate(uint32_t f) {
    g_esi=MEM32(f+36);
    g_ecx=areasvc_word(g_esi+PC_FX_DEFINITION);
    if (areasvc_byte(g_ecx+PC_FX_DEF_KIND)!=FC_AREA_RIBBON) return;
    g_eax=fc_frame_low8(g_eax,areasvc_byte(g_esi+PC_FX_MODE));
    g_edx=areasvc_half(g_esi+PC_RIBBON_FLAGS);
    g_ecx=areasvc_i16(g_esi+PC_RIBBON_FLOW+2);
    areasvc_store8(g_esi+PC_FX_MODE,g_eax&0xfbu);
    g_edx=(g_edx&0xfff7u)|1;
    g_eax=areasvc_i16(g_esi+PC_RIBBON_FLOW);
    areasvc_store16(g_esi+PC_RIBBON_FLAGS,g_edx);
    g_edx=areasvc_i16(g_esi+PC_RIBBON_FLOW+4);
    g_edi=fc_area_radius_squared(g_eax);
    g_eax=fc_area_radius_squared(g_ecx);
    g_ecx=fc_area_radius_squared(g_edx);
    g_edi+=g_eax;
    player_add(g_edi,g_ecx);
    g_edi+=g_ecx;
    AREASVC_INVOKE(f,0x44b04e,FC_ENTRY(fc_guest_sqrt_q16),g_edi);
    g_edx=areasvc_word(g_esi+PC_FX_ATTACHMENT);
    g_eax>>=4;
    g_ecx=areasvc_word(g_edx+PC_FX_LINK_HANDLER);
    g_edx=areasvc_word(g_ecx);
    areasvc_store16(g_edx+PC_POINT_FLOW,g_eax);
}

static void point_tick(uint32_t f) {
    g_ecx=MEM32(f+36);
    g_eax=areasvc_word(g_ecx+PC_FX_DEFINITION);
    if (areasvc_byte(g_eax+PC_FX_DEF_KIND)!=FC_AREA_RIBBON) return;
    g_edx=areasvc_word(g_ecx+PC_FX_ATTACHMENT);
    g_ebp=0;
    g_eax=areasvc_word(g_edx+PC_FX_LINK_HANDLER);
    g_eax=areasvc_word(g_eax);
    if (area_expired(g_eax,f+40,&g_edx)) {
        g_edx=fc_frame_low8(g_edx,area_mark(g_eax+PC_POINT_FLAGS,FC_AREA_ENDING));
        if (g_ecx) {
            player_sub(g_ecx,0);
            area_timeout(f,0x44b0b0,g_ecx);
        }
        return;
    }
    uint32_t source=areasvc_word(g_eax+PC_AREA_SOURCE);
    if (!source) {
        g_edx=fc_frame_low8(g_edx,area_mark(g_eax+PC_POINT_FLAGS,FC_AREA_ENDING));
        area_mark(g_ecx+PC_FX_FLAGS,1);
        return;
    }
    player_sub(source,0);
    AREASVC_INVOKE(f,0x44b0e2,FC_ENTRY(fc_guest_pointstep),g_ecx,g_eax);
}

/* Transform the target direction into the attachment basis. Keep both
   fixed-point truncations before adding the owner's forward component. */
static uint32_t point_flow(uint32_t f) {
    g_ecx=areasvc_word(g_esi+PC_AREA_SOURCE);
    if (g_ecx==g_ebp || g_edi==g_ebp) {
        areasvc_store16(AREA_FLOW,g_ebp);
        areasvc_store16(AREA_FLOW+2,g_ebp);
        areasvc_store16(AREA_FLOW+4,areasvc_half(g_esi+PC_POINT_FLOW));
        return AREA_FLOW;
    }
    g_ebx=areasvc_word(g_ecx+PC_MOTION_SPEED)<<4;
    g_eax=areasvc_word(g_esi+PC_AREA_RECIPIENT);
    if (g_eax==g_ebp) {
        g_edi+=28;
        player_add(g_ecx,PC_MOTION_DIRECTION);
        g_ecx+=PC_MOTION_DIRECTION;
        AREASVC_INVOKE(f,0x44b233,FC_ENTRY(fc_guest_dot),g_ecx,g_edi);
        uint32_t forward=fc_area_project(g_eax,g_ebx).value;
        areasvc_store16(AREA_FLOW+4,forward);
        areasvc_store16(AREA_FLOW+2,g_ebp);
        areasvc_store16(AREA_FLOW,g_ebp);
        areasvc_store16(AREA_FLOW+4,forward+areasvc_half(g_esi+PC_POINT_FLOW));
        return AREA_FLOW;
    }
    uint32_t delta=f+16;
    g_ecx=MEM32(f+40);
    g_edx=areasvc_word(g_eax+PC_ACTOR_BOUND_CENTER);
    g_ebp=areasvc_word(g_ecx);
    g_edx-=g_ebp;
    g_ebp=areasvc_word(g_ecx+4);
    MEM32(delta)=g_edx;
    MEM32(delta+4)=areasvc_word(g_eax+PC_ACTOR_BOUND_CENTER+4)-g_ebp;
    g_eax=areasvc_word(g_eax+PC_ACTOR_BOUND_CENTER+8);
    g_edx=areasvc_word(g_ecx+8);
    g_ecx=delta;
    player_sub(g_eax,g_edx);
    g_eax-=g_edx;
    MEM32(f-4)=delta;
    MEM32(delta+8)=g_eax;
    areasvc_call(0x44b18a,FC_ENTRY(fc_guest_normalize),f-8,1);
    g_ebp=g_edi+28;
    g_edx=delta;
    AREASVC_INVOKE(f,0x44b19b,FC_ENTRY(fc_guest_dot),g_edx,g_ebp);
    g_ecx=areasvc_i16(g_esi+PC_POINT_FLOW);
    areasvc_store16(AREA_FLOW+4,fc_area_project(g_eax,g_ecx).value);
    g_edx=g_edi+16;
    g_eax=delta;
    AREASVC_INVOKE(f,0x44b1bf,FC_ENTRY(fc_guest_dot),g_eax,g_edx);
    g_ecx=areasvc_i16(g_esi+PC_POINT_FLOW);
    FcAreaProjection y=fc_area_project(g_eax,g_ecx);
    g_edi+=4;
    g_edx=delta;
    g_eax=y.value;
    player_shift(g_eax,y.carry);
    MEM32(f-4)=g_edi;
    MEM32(f-8)=g_edx;
    areasvc_store16(AREA_FLOW+2,g_eax);
    areasvc_call(0x44b1e3,FC_ENTRY(fc_guest_dot),f-12,2);
    g_ecx=areasvc_i16(g_esi+PC_POINT_FLOW);
    g_eax=fc_area_project(g_eax,g_ecx).value;
    areasvc_store16(AREA_FLOW,g_eax);
    g_edx=areasvc_word(g_esi+PC_AREA_SOURCE);
    player_add(g_edx,PC_MOTION_DIRECTION);
    g_edx+=PC_MOTION_DIRECTION;
    AREASVC_INVOKE(f,0x44b206,FC_ENTRY(fc_guest_dot),g_edx,g_ebp);
    uint32_t inherited=fc_area_project(g_eax,g_ebx).value;
    areasvc_store16(AREA_FLOW+4,areasvc_half(AREA_FLOW+4)+inherited);
    return AREA_FLOW;
}

static void point_message(uint32_t f,unsigned command) {
    uint32_t result=0;
    switch (command) {
    case 0: point_tick(f); break;
    case 1:
        g_ecx=MEM32(f+36);
        g_edx=areasvc_word(g_ecx+PC_FX_ATTACHMENT);
        g_eax=areasvc_word(g_edx+PC_FX_LINK_HANDLER);
        g_eax=areasvc_word(g_eax);
        g_ecx=fc_frame_low8(g_ecx,area_mark(g_eax+PC_POINT_FLAGS,FC_AREA_RELEASE));
        break;
    case 2: point_activate(f); break;
    case 3:
        if (MEM32(f+44)!=1) break;
        g_ecx=MEM32(f+36);
        g_ebp=0;
        g_eax=areasvc_word(g_ecx+PC_FX_ATTACHMENT);
        g_edx=areasvc_word(g_eax+PC_FX_LINK_HANDLER);
        g_esi=areasvc_word(g_edx);
        g_edi=g_eax?areasvc_word(g_eax+PC_FX_LINK_SOURCE):0;
        /* fall through */
    case 4:
        result=point_flow(f);
        break;
    }
    g_eax=result;
    fc_frame_return(f+16);
    player_add(f+16,12);
    g_esp=f+32;
}

void fc_guest_pointcallback(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+4)-1;
    fc_frame_save(sp-12);
    player_sub(g_eax,3);
    if (g_eax<=3) FC_SWITCH(0x44b2a0+4*g_eax);
    point_message(sp-28,g_eax<=3?g_eax:UINT32_MAX);
}
void fc_guest_resume_pointcallback_0(void) { point_message(g_esp,2); }
void fc_guest_resume_pointcallback_1(void) { point_message(g_esp,0); }
void fc_guest_resume_pointcallback_2(void) { point_message(g_esp,1); }
void fc_guest_resume_pointcallback_3(void) { point_message(g_esp,3); }
void fc_guest_resume_pointcallback_4(void) { point_message(g_esp,4); }

/* Frame offsets survive the four resume entries. After testing the
   target, the same three words hold the selected endpoint position. */
enum {
    PULSE_ACTOR_INDEX=16, PULSE_DIAMETER=20, PULSE_RADIUS_SQUARED=24,
    PULSE_VECTOR=28, PULSE_PACKET=40, PULSE_CAN_LINK=56, PULSE_BOX=60
};

/* The radius and velocity advance before collision processing. The
   collision limits still use the radius from the start of this tick. */
static void pulse_advance(uint32_t f) {
    g_edx=fc_frame_low16(g_edx,areasvc_half(g_ebp+PC_PULSE_RADIUS));
    g_edi=g_ebp+PC_PULSE_BASIS;
    uint32_t radius=(uint32_t)(int16_t)g_edx;
    /* The saved first argument is now free. Use its low byte for the
       first eligible actor's chance to claim pending endpoints. */
    MEM8(f+PULSE_CAN_LINK)=1;
    g_esi=areasvc_i16(g_ebp+PC_PULSE_GOAL);
    MEM32(f+PULSE_RADIUS_SQUARED)=fc_area_dot_term(radius,radius);
    MEM32(f+PULSE_DIAMETER)=radius*2;
    g_ecx=fc_frame_low16(radius*2,areasvc_half(g_ebp+PC_PULSE_VELOCITY));
    g_eax=fc_area_velocity(radius,g_esi,g_ecx,MEM32(f+60));
    g_esi=g_ebx+PC_ACTOR_BASIS;
    areasvc_store16(g_ebp+PC_PULSE_VELOCITY,g_eax);
    g_eax+=g_edx;
    areasvc_store16(g_ebp+PC_PULSE_RADIUS,g_eax);
    g_eax=fc_frame_low8(g_eax,areasvc_byte(g_ebx+PC_ACTOR_CLASS));
    for (unsigned i=0;i<12;++i)
        areasvc_store(g_edi+4*i,areasvc_word(g_esi+4*i));
    g_ecx=0;
    g_esi+=48;
    g_edi+=48;
    if ((uint8_t)g_eax==FC_CLASS_PLAYER) {
        uint32_t y=areasvc_word(g_ebp+PC_PULSE_Y);
        player_add(y,4096);
        areasvc_store(g_ebp+PC_PULSE_Y,y+4096);
    } else {
        g_ecx=g_ebp+PC_PULSE_X;
        player_add(g_ebx,PC_ACTOR_MODEL);
        g_ebx+=PC_ACTOR_MODEL;
        AREASVC_INVOKE(f,0x44c681,FC_ENTRY(fc_guest_frame_socket),g_ebx,0,g_ecx);
    }
    g_esi=g_ebp+PC_PULSE_ENDPOINTS;
    g_edi=PC_PULSE_ENDPOINT_COUNT;
    do {
        AREASVC_INVOKE(f,0x44c693,FC_ENTRY(fc_guest_areapulse),g_ebp,g_esi);
        g_esi+=PC_ENDPOINT_BYTES;
        player_flags(FK_DEC,g_edi,1,g_esi<PC_ENDPOINT_BYTES);
    } while (--g_edi);
}

static void pulse_clear(void) {
    areasvc_store16(g_ebp+PC_PULSE_FLAGS,areasvc_half(g_ebp+PC_PULSE_FLAGS)&~PC_PULSE_ACTIVE);
}

static void pulse_consume(uint32_t f) {
    g_edi=areasvc_word(g_ebp+PC_PULSE_OWNER);
    if (areasvc_byte(g_edi+PC_ACTOR_CLASS)!=FC_CLASS_PLAYER) {
        g_edx=areasvc_word(PC_MISSION_CLOCK);
        g_eax=areasvc_word(g_ebp+PC_PULSE_DEADLINE);
        if ((int32_t)g_edx>(int32_t)g_eax) pulse_clear();
        return;
    }
    g_eax=areasvc_word(PC_MISSION_CLOCK);
    g_ecx=areasvc_word(g_ebp+PC_PULSE_DEADLINE);
    if ((int32_t)g_eax<=(int32_t)g_ecx ||
        (int32_t)g_eax<=(int32_t)areasvc_word(g_ebp+PC_PULSE_NEXT_DRAIN)) return;
    g_edx=areasvc_word(g_ebp+PC_PULSE_WEAPON_SLOT);
    g_eax=areasvc_word(g_edi+PC_ACTOR_PLAYER);
    g_esi=areasvc_i16(pc_ammo(g_eax,g_edx,FC_AMMO_BOOST));
    g_ebx=(int32_t)g_esi>0;
    player_test(g_esi);
    AREASVC_INVOKE(f,0x44c6e0,FC_ENTRY(fc_guest_areasound),g_edi);
    if (!(uint8_t)g_ebx) {
        g_ecx=areasvc_word(g_ebp+PC_PULSE_WEAPON_SLOT);
        g_edx=areasvc_word(g_edi+PC_ACTOR_PLAYER);
        g_esi=areasvc_i16(pc_ammo(g_edx,g_ecx,FC_AMMO_PRIMARY));
    }
    if ((int32_t)g_esi>0) --g_esi;
    if ((int32_t)g_esi<=0) pulse_clear();
    if ((uint8_t)g_ebx) {
        g_eax=areasvc_word(g_ebp+PC_PULSE_WEAPON_SLOT);
        g_ecx=areasvc_word(g_edi+PC_ACTOR_PLAYER);
        areasvc_store16(pc_ammo(g_ecx,g_eax,FC_AMMO_BOOST),g_esi);
    } else {
        g_edx=areasvc_word(g_ebp+PC_PULSE_WEAPON_SLOT);
        g_eax=areasvc_word(g_edi+PC_ACTOR_PLAYER);
        areasvc_store16(pc_ammo(g_eax,g_edx,FC_AMMO_PRIMARY),g_esi);
    }
    g_ecx=areasvc_word(g_ebp+PC_PULSE_INTERVAL);
    g_ecx+=areasvc_word(PC_MISSION_CLOCK);
    areasvc_store(g_ebp+PC_PULSE_NEXT_DRAIN,g_ecx);
}

/* The outer box, optional forward test and exact radius test have
   independent effects. A box candidate may also yield a strand. */
enum PulseHit { PULSE_SKIP, PULSE_TEST_LINK, PULSE_DIRECT };
static enum PulseHit pulse_candidate(uint32_t f) {
    g_esi=areasvc_word(PC_ACTIVE_SLOTS+4*g_eax);
    g_ecx=areasvc_word(g_esi+PC_ACTOR_ID);
    g_eax=fc_frame_low8(g_eax,areasvc_byte(g_esi+PC_ACTOR_TEAM));
    if ((int32_t)g_ecx<=0) return PULSE_SKIP;
    g_ecx=areasvc_word(g_ebp+PC_PULSE_OWNER);
    if ((uint8_t)g_eax==areasvc_byte(g_ecx+PC_ACTOR_TEAM) ||
        (areasvc_word(g_esi+PC_ACTOR_FLAGS)&0x1000084u)) return PULSE_SKIP;
    g_eax=areasvc_i16(g_ebp+PC_PULSE_BOX_LIMIT);
    g_ecx=areasvc_word(g_ebp+PC_PULSE_X);
    g_ebx=areasvc_word(g_ebp+PC_PULSE_Y);
    /* The elapsed argument was read during advance. Use its word
       for the strict box test in world coordinates. */
    MEM32(f+PULSE_BOX)=g_eax<<4;
    g_eax=areasvc_word(g_esi+PC_ACTOR_BOUND_CENTER)-g_ecx;
    g_edi=areasvc_word(g_ebp+PC_PULSE_Z);
    MEM32(f+PULSE_VECTOR)=g_eax;
    g_edx=areasvc_word(g_esi+PC_ACTOR_CENTER_Y)-g_ebx;
    MEM32(f+PULSE_VECTOR+4)=g_edx;
    g_ecx=areasvc_word(g_esi+PC_ACTOR_CENTER_Z)-g_edi;
    MEM32(f+PULSE_VECTOR+8)=g_ecx;
    for (unsigned axis=0;axis<3;++axis) {
        g_ebx=fc_magnitude32(axis==0?g_eax:axis==1?g_edx:g_ecx);
        g_edi=MEM32(f+PULSE_BOX);
        if ((int32_t)g_ebx>=(int32_t)g_edi) return PULSE_SKIP;
    }
    g_edi=areasvc_word(g_ebp+PC_PULSE_DOME);
    g_ebx=fc_frame_low8(g_ebx,PC_PULSE_LINKS);
    uint32_t projection=areasvc_byte(g_edi+PC_DOME_FLAGS);
    if (projection&FC_DOME_FORWARD) {
        fc_frame_test8(projection,g_ebx);
        g_edx=g_ebp+PC_PULSE_FORWARD;
        g_eax=f+PULSE_VECTOR;
        AREASVC_INVOKE(f,0x44c829,FC_ENTRY(fc_guest_dot),g_eax,g_edx);
        if ((int32_t)g_eax<0) return PULSE_SKIP;
        g_ecx=MEM32(f+PULSE_VECTOR+8);
        g_edx=MEM32(f+PULSE_VECTOR+4);
        g_eax=MEM32(f+PULSE_VECTOR);
    }
    uint32_t radius=areasvc_i16(g_esi+PC_AREA_ACTOR_RADIUS);
    FcPulseRange range=fc_pulse_range(g_eax,g_edx,g_ecx,radius,
                                       MEM32(f+PULSE_DIAMETER),MEM32(f+PULSE_RADIUS_SQUARED));
    g_eax=range.xy_squared;
    g_ecx=range.z;
    g_edi=range.reach_squared;
    g_edx=range.distance_squared;
    player_sub(g_edx,g_edi);
    if (!fc_area_contact(g_edx,g_edi)) return PULSE_TEST_LINK;
    g_eax=fc_frame_low8(g_eax,areasvc_byte(g_ebp+PC_PULSE_FLAGS));
    /* The low byte doubles as the number of active draws to flash. */
    areasvc_store8(g_ebp+PC_PULSE_FLASH_DRAWS,g_ebx);
    fc_frame_test8(g_ebx,g_eax);
    areasvc_store16(g_ebp+PC_PULSE_VELOCITY,(g_ebx&g_eax&255)?0xffb0:0xfff0);
    return PULSE_DIRECT;
}

static int pulse_link(uint32_t f) {
    /* pulse_candidate sets this mask. Keep the live low byte across
       callback returns and read the pulse flags again on every try. */
    if (!(areasvc_byte(g_ebp+PC_PULSE_FLAGS)&(uint8_t)g_ebx)) return 0;
    g_eax=fc_frame_low8(g_eax,MEM8(f+PULSE_CAN_LINK));
    if (!(uint8_t)g_eax) return 0;
    fc_frame_test8(g_eax,g_eax);
    g_eax=f+PULSE_VECTOR;
    AREASVC_INVOKE(f,0x44c8c1,FC_ENTRY(fc_guest_selectendpoint),g_ebp,g_eax,g_esi);
    if (!(uint8_t)g_eax) return 0;
    fc_frame_test8(g_eax,g_eax);
    g_ecx=f+PULSE_VECTOR;
    AREASVC_INVOKE(f,0x44c8dc,FC_ENTRY(fc_guest_endpointfixed),g_ecx,0,24,0);
    g_edi=g_eax;
    AREASVC_INVOKE(f,0x44c8f1,FC_ENTRY(fc_guest_endpointactor),g_esi,0,UINT32_MAX,0,24,0);
    AREASVC_INVOKE(f,0x44c91f,FC_ENTRY(fc_guest_strandbuild),g_edi,g_eax,32,1,127,127,255,682,16384,0xffffd000u,0,0,0,1);
    return 1;
}

static void pulse_payload(uint32_t f) {
    g_eax=fc_frame_low8(g_eax,areasvc_byte(g_esi+PC_ACTOR_CLASS));
    MEM8(f+PULSE_PACKET+PC_IMPACT_KIND)=8;
    switch ((uint8_t)g_eax) {
    case FC_CLASS_SHOT: case FC_CLASS_SPLIT: case FC_CLASS_MINE: {
        uint32_t flags=areasvc_byte(g_ebp+PC_PULSE_FLAGS);
        if (flags&(uint8_t)g_ebx) {
            MEM16(f+PULSE_PACKET+PC_IMPACT_AMOUNT)=1000;
        } else {
            fc_frame_test8(flags,g_ebx);
            areasvc_call(0x44c954,FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);
            MEM16(f+PULSE_PACKET+PC_IMPACT_AMOUNT)=(g_eax&7)==7?300:0;
        }
        break;
    }
    default:
        g_edx=fc_frame_low16(g_edx,areasvc_half(g_ebp+PC_PULSE_AMOUNT));
        MEM16(f+PULSE_PACKET+PC_IMPACT_AMOUNT)=(uint16_t)g_edx;
    }
}

static void pulse_apply(uint32_t f) {
    g_eax=areasvc_word(g_ebp+PC_PULSE_OWNER);
    g_edx=f+PULSE_PACKET;
    player_test(0);
    MEM32(f-4)=0;
    g_ecx=areasvc_half(g_eax+PC_ACTOR_NUMBER);
    MEM32(f-8)=g_edx;
    MEM32(f-12)=g_esi;
    MEM32(f-16)=FC_HIT_IMPACT;
    MEM32(f+PULSE_PACKET)=g_ecx;
    MEM32(f+PULSE_PACKET+PC_PACKET_SOURCE)=g_eax;
    areasvc_callback(0x44c98c,g_esi+PC_ACTOR_METHOD,f-20,4);
}

static void pulse_return(uint32_t f,uint32_t alive) {
    g_eax=fc_frame_low8(g_eax,alive);
    fc_frame_return(f+16);
    player_add(f+16,36);
    g_esp=f+56;
}

static void pulse_impact(uint32_t f) {
    pulse_payload(f);
    pulse_apply(f);
}

/* Only the first eligible actor gets a chance at the pending endpoints.
   Each impact callback may change the flags before the next attempt.
   Even a rejected direction uses up this actor's opportunity. */
static void pulse_links(uint32_t f) {
    while (pulse_link(f)) pulse_impact(f);
    MEM8(f+PULSE_CAN_LINK)=0;
}

static void pulse_scan(uint32_t f) {
    for (;;) {
        /* Hit callbacks can change the roster and its length. */
        g_ecx=areasvc_word(PC_ACTIVE_COUNT);
        MEM32(f+PULSE_ACTOR_INDEX)=g_eax;
        if ((int32_t)g_eax>=(int32_t)g_ecx) break;

        enum PulseHit hit=pulse_candidate(f);
        if (hit!=PULSE_SKIP) {
            /* A box candidate can still link from outside the radius.
               Deliver this actor's direct hit, if any, before trying its links. */
            if (hit==PULSE_DIRECT) pulse_impact(f);
            pulse_links(f);
        }
        g_eax=MEM32(f+PULSE_ACTOR_INDEX)+1;
    }
    /* Clear unused endpoints only if no candidate reached the gate.
       A rejected direction leaves its pending bit for a future tick. */
    if (MEM8(f+PULSE_CAN_LINK)) {
        uint32_t state=g_ebp+PC_PULSE_FIRST_ENDPOINT_FLAGS;
        for (unsigned i=0;i<PC_PULSE_ENDPOINT_COUNT;++i,state+=PC_ENDPOINT_BYTES)
            areasvc_store8(state,areasvc_byte(state)&~PC_ENDPOINT_PENDING);
        g_eax=0;
    }
    pulse_return(f,1);
}

void fc_guest_pulsestep(void) {
    uint32_t sp=g_esp,f=sp-52;
    g_eax=0;
    fc_frame_save(sp-36);
    g_ebp=MEM32(sp+4);
    g_ebx=areasvc_word(g_ebp+PC_PULSE_OWNER);
    if (g_ebx) {
        g_ecx=areasvc_word(g_ebx+PC_ACTOR_ID);
        g_edx=areasvc_word(g_ebp+PC_PULSE_OWNER_ID);
        if (g_ecx!=g_edx) {
            pulse_return(f,0);
            return;
        }
    }
    if (!(areasvc_byte(g_ebp+PC_PULSE_FLAGS)&PC_PULSE_ACTIVE)) {
        areasvc_store16(g_ebp+PC_PULSE_RADIUS,0);
        areasvc_store16(g_ebp+PC_PULSE_VELOCITY,0);
        pulse_return(f,1);
        return;
    }
    pulse_advance(f);
    pulse_consume(f);
    g_eax=0;
    pulse_scan(f);
}

/* When resuming inside one actor's delivery, finish that contact first.
   The frame pointer must survive any nested callback. */
static void pulse_continue(uint32_t f) {
    pulse_links(f);
    g_eax=MEM32(f+PULSE_ACTOR_INDEX)+1;
    pulse_scan(f);
}
void fc_guest_resume_pulsestep_0(void) { pulse_scan(g_esp); }
void fc_guest_resume_pulsestep_1(void) { pulse_continue(g_esp); }
void fc_guest_resume_pulsestep_2(void) {
    uint32_t f=g_esp;
    pulse_impact(f);
    pulse_continue(f);
}
void fc_guest_resume_pulsestep_3(void) {
    uint32_t f=g_esp;
    pulse_apply(f);
    pulse_continue(f);
}
