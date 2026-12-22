/* Mission setup, event routing and two-view visibility. */
#include "core/play_session.h"
#include "native_initsvc.h"
#include "native_region.h"
#include "rewrite_region_layout.h"
#include "gameplay/physics/rewrite_terrain_layout.h"
#include "gameplay/ai/rewrite_route_layout.h"
#include "gameplay/ai/native_route_policy.h"
#include "gameplay/scripts/rewrite_schedule_layout.h"
#include "resources/rewrite_resource_layout.h"
#include "gameplay/actors/rewrite_moving_platform_layout.h"
#include "rendering/rewrite_draw_layout.h"
#include "rendering/effects/rewrite_effect_layout.h"
#include "gameplay/weapons/rewrite_weapon_layout.h"
#include "gameplay/combat/rewrite_cadence_layout.h"
#include "rewrite_initsvc_frame.h"
#ifdef FC_DESKTOP_PLAYER
#include "rendering/opengl/texture_source.h"
#endif

/* Reset entry points remain distinct. Some are called again at phase
   exit and callers can observe whether the routine returns a zero. */
static inline void clear_setup_words(uint32_t a,uint32_t b,uint32_t c) {
    g_eax=0;
    player_test(0);
    initsvc_store(a,0);
    initsvc_store(b,0);
    if (c) initsvc_store(c,0);
    g_esp+=4;
}

void fc_guest_setmodeltables(void) {
    uint32_t base=MEM32(g_esp+4);
    initsvc_store(0x4a0574,base);
    initsvc_store(0x4a059c,base+1024);
    initsvc_store(0x4a0594,base+2048);
    initsvc_store(0x4a058c,base+3072);
    clear_setup_words(0x4a0580,0x4a057c,0);
}
void fc_guest_clearanim(void) { clear_setup_words(0x511fc4,0x4a05a8,0); }
void fc_guest_clearscript(void) { initsvc_store(PC_REGION_HEAD,0); g_esp+=4; }
void fc_guest_begin_scheduled_rules(void) { clear_setup_words(PC_RULE_TABLE,PC_RULE_COUNT,0); }
void fc_guest_end_scheduled_rules(void) { clear_setup_words(PC_RULE_TABLE,PC_RULE_COUNT,0); }
void fc_guest_cleareffects(void) { initsvc_store(0x4a2ab0,0); g_esp+=4; }
void fc_guest_draineffects(void) {
    uint32_t sp=g_esp;
    g_eax=initsvc_word(0x4a2ab0);
    player_test(g_eax);
    if (g_eax) {
        MEM32(sp-4)=g_esi;
        do {
            g_esi=initsvc_word(g_eax);
            INITSVC_INVOKE(sp-4,0x43d21d,FC_ENTRY(fc_guest_strandretire),g_eax);
            g_eax=g_esi;
            player_test(g_eax);
        } while (g_eax);
        g_esi=MEM32(sp-4);
    }
    initsvc_store(0x4a2ab0,0);
    g_esp=sp+4;
}
void fc_guest_firstbit(void) {
    g_eax=fc_first_set(MEM32(g_esp+4));
    g_ecx=g_eax<32?0x80000000u:0;
    if (g_ecx) player_flags(FK_DEC,g_eax+1,1,0);
    else player_test(0);
    g_esp+=4;
}
void fc_guest_reset_graph_count(void) { initsvc_store(PC_GRAPH_COUNT,0); g_esp+=4; }
void fc_guest_cleargroups(void) { clear_setup_words(0x4a2bfc,0x4a2c04,0x50e2d8); }
void fc_guest_clearpool(void) { clear_setup_words(0x4a2c4c,0x4a2c48,0); }
void fc_guest_begin_fire_configs(void) { initsvc_store(PC_CADENCE_CONFIG_COUNT,0); g_esp+=4; }
void fc_guest_end_fire_configs(void) { initsvc_store(PC_CADENCE_CONFIG_COUNT,0); g_esp+=4; }
void fc_guest_begin_player_weapons(void) { initsvc_store(PC_WEAPON_COUNT,0); g_esp+=4; }
void fc_guest_end_player_weapons(void) { initsvc_store(PC_WEAPON_COUNT,0); g_esp+=4; }
void fc_guest_clearview(void) { clear_setup_words(0x511f48,0x4a1d44,0x4a1d48); }
void fc_guest_set_rule_uses(void) {
    uint32_t method=MEM32(g_esp+8);
    player_sub(method,126);
    if (method==126) {
        uint32_t row=MEM32(g_esp+4);
        g_eax=row*(PC_RULE_BYTES/4u);
        g_edx=initsvc_word(PC_RULE_TABLE);
        g_ecx=MEM32(g_esp+12);
        initsvc_store(pc_rule_field(g_edx,row,FC_USES),g_ecx);
    }
    g_esp+=4;
}
/* Three sets of marker colours. The source format packs channels into
   the upper three bytes. Some repeated colours are assigned first. */
void fc_guest_actorpalette(void) {
    static const uint32_t colours[31]={
        0x00f800,0xf8000000,0x00f80000,0xf8f80000,0x00f8f800,0xf800f800,0xf8f8f800,0x0078f800,
        0x007800,0x78000000,0x00780000,0x78780000,0x00787800,0x78007800,0x78787800,0x00387800,
        0x00f800,0xf8000000,0x00f80000,0x8080f800,0xf8807000,0x80f88000,0x0000f800,0xf8000000,
        0x00f80000,0xf8f80000,0x00f8f800,0xf800f800,0xf8f8f800,0x0078f800,0x78787800
    };
    static const uint32_t reset[]={0x4a2a9c,0x50e400,0x50e404,0x4a2914,PC_RPNS_BASE,0x50e420,0x50e380};
    for (unsigned i=0;i<sizeof reset/sizeof *reset;++i) initsvc_store(reset[i],0);
    uint32_t table=0x50e384;
    initsvc_store(table+4*2,colours[2]);
    initsvc_store(table+4*18,colours[18]);
    initsvc_store(table+4*24,colours[24]);
    initsvc_store(0x4a2a98,0);
    g_eax=initsvc_word(0x511f80);
    for (unsigned i=0;i<31;++i)
        if (i!=2 && i!=18 && i!=24) initsvc_store(table+4*i,colours[i]);
    g_ecx=1;
    initsvc_store8(0x4a2910,1);
    g_edx=initsvc_word(g_eax+92);
    player_sub(g_edx,1);
    if (g_edx==1) {
        initsvc_store(0x50e424,254);
    } else {
        uint32_t offset=initsvc_word(g_eax+12)==2 ? 0u : (uint32_t)-100;
        player_add(offset,300);
        g_eax=offset+300;
        initsvc_store(0x50e424,g_eax);
    }
    g_esp+=4;
}

/* Four two-byte slots. Consuming a known command shifts the next one
   into place. Unknown commands remain queued and advance the cursor. */
void fc_guest_actorcommands(void) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_pad_queue(MEM32(g_esp+4));
#endif
    uint32_t sp=g_esp;
    fc_frame_save(sp);
    g_esi=MEM32(sp+4);
    g_ebp=0;
    g_eax=g_esi+12;
    g_ecx=initsvc_byte(g_eax);
    player_test(g_ecx);
    if (g_ecx) {
        g_edi=g_eax;
        g_ebx=fc_frame_low8(g_ebx,0xef);
    }
    while (g_ecx) {
        uint32_t command=g_ecx;
        g_eax=initsvc_byte(g_edi+1);
        if (command==120 || command==121 || command==122) {
            g_ecx=0;
            if (command==120) {
                player_sub(120,120);
                initsvc_store16(g_esi+162,g_eax);
            } else if (command==121) {
                player_flags(FK_DEC,1,1,0);
                initsvc_store8(g_esi+161,g_eax);
            } else if (!g_eax) {
                uint32_t disabled=initsvc_byte(g_esi+160)|16;
                initsvc_store8(g_esi+160,disabled);
                fc_frame_test8(disabled,disabled);
            } else {
                g_ecx=initsvc_byte(g_esi+160)&0xef;
                g_eax=g_ecx;
                initsvc_store8(g_esi+160,g_ecx);
                fc_frame_test8(g_eax,32);
                if (g_eax&32) {
                    g_eax=initsvc_word(g_esi+156);
                    player_test(g_eax);
                    if (g_eax) {
                        uint32_t first=initsvc_byte(g_eax);
                        player_flags(FK_NARROW(FK_CMP,24),first<<24,0,0);
                        if (first) INITSVC_INVOKE(sp-16,0x41f7d1,FC_ENTRY(fc_guest_mission_expression),g_eax,0,UINT32_MAX,g_esi);
                    }
                }
            }
            INITSVC_INVOKE(sp-16,0x41f7f5,FC_ENTRY(fc_guest_remove_pair),g_esi,g_ebp);
        } else {
            ++g_ebp;
            g_edi+=2;
            g_ecx=command-122;
        }
        player_sub(g_ebp,4);
        if ((int32_t)g_ebp>=4) break;
        g_ecx=initsvc_byte(g_edi);
        player_test(g_ecx);
    }
    fc_frame_return(sp);
}

/* Contact can change the other actor's support and motion, retire it,
   trigger a script, or retire the source. Re-read flags after callbacks. */
void fc_guest_commandcontact(void) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_pad_contact(MEM32(g_esp+4),MEM32(g_esp+8));
#endif
    uint32_t sp=g_esp;
    g_eax=initsvc_word(0x511ee4);
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    g_edi=MEM32(sp+4);
    g_esi=MEM32(sp+8);
    g_ecx=1;
    initsvc_store(g_edi+164,g_eax);
    g_eax=fc_frame_low8(g_eax,initsvc_byte(g_edi+160));
    if (g_eax&8) {
        g_eax=initsvc_word(g_esi+200);
        initsvc_store(g_esi+196,g_eax);
        g_edx=fc_frame_low16(g_edx,initsvc_half(g_eax+8));
        initsvc_store(g_esi+200,g_edi);
        initsvc_store16(g_esi+216,g_edx);
        g_eax=initsvc_word(g_edi+8);
        g_edx=initsvc_word(g_esi+124);
        initsvc_store(g_esi+204,g_eax);
        g_eax=initsvc_word(g_esi+120);
        initsvc_store(g_esi+224,1);
        initsvc_store(g_esi+120,(uint32_t)((int32_t)g_eax>>1));
        g_eax=(uint32_t)((int32_t)initsvc_word(g_esi+128)>>1);
        g_edx=(uint32_t)((int32_t)g_edx>>1);
        initsvc_store16(g_esi+212,218);
        initsvc_store(g_esi+132,0);
        initsvc_store16(g_esi+210,256);
        initsvc_store(g_esi+124,g_edx);
        initsvc_store(g_esi+128,g_eax);
    }
    if (initsvc_byte(g_edi+160)&1) {
        g_edx=initsvc_word(g_esi+36)|0x04000000;
        initsvc_store(g_esi+36,g_edx);
        player_test(g_edx);
        INITSVC_INVOKE(sp-8,0x41f8af,FC_ENTRY(fc_guest_retireactor),g_esi);
    }
    uint32_t event=initsvc_byte(g_edi+160);
    if (event&2) {
        g_eax=initsvc_word(g_edi+148);
        if (g_eax) {
            uint32_t key=fc_frame_low16(g_ecx,initsvc_half(g_esi+20));
            g_ecx=key&0x7fff;
            player_flags(FK_TEST,key,0x7fff,0);
            INITSVC_INVOKE(sp-8,0x41f8d9,FC_ENTRY(fc_guest_mission_expression),g_eax,0,g_ecx,g_edi);
        }
    } else {
        fc_frame_test8(event,2);
        INITSVC_INVOKE(sp-8,0x41f8e7,FC_ENTRY(fc_guest_retireactor),g_edi);
    }
    g_eax=0;
    player_test(0);
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_retirescript(void) {
    uint32_t sp=g_esp;
    g_eax=initsvc_word(PC_REGION_HEAD);
    if (g_eax) {
        g_ecx=MEM32(sp+4);
        while (g_eax && initsvc_word(g_eax+PC_REGION_ID)!=g_ecx)
            g_eax=initsvc_word(g_eax+PC_REGION_NEXT);
    }
    if (!g_eax) {
        player_test(0);
    } else {
        uint32_t method=MEM32(sp+8);
        player_sub(method,FC_REGION_COMMAND);
        if (method==FC_REGION_COMMAND) {
            g_ecx=MEM32(sp+12);
            switch (fc_region_command(g_ecx)) {
            case FC_REGION_ENABLE: {
                uint32_t flags=initsvc_byte(g_eax+PC_REGION_FLAGS);
                uint8_t mask=(uint8_t)~FC_REGION_DISABLED;
                initsvc_store16(g_eax+PC_REGION_DELAY,0);
                fc_frame_test8(flags,mask);
                g_ecx=flags&mask;
                initsvc_store8(g_eax+PC_REGION_FLAGS,g_ecx);
                break;
            }
            case FC_REGION_DISABLE: {
                uint32_t disabled=initsvc_byte(g_eax+PC_REGION_FLAGS)|FC_REGION_DISABLED;
                initsvc_store8(g_eax+PC_REGION_FLAGS,disabled);
                fc_frame_test8(disabled,disabled);
                break;
            }
            case FC_REGION_REMOVE:
                player_test(g_ecx);
                initsvc_store8(g_eax+PC_REGION_PENDING,1);
                break;
            }
        }
    }
    g_esp=sp+4;
}

void fc_guest_commandkey(void) {
    g_eax=MEM32(g_esp+4);
    uint32_t kind=initsvc_byte(g_eax+22);
    player_flags(FK_NARROW(FK_CMP,24),kind<<24,34u<<24,kind<34);
    if (kind==34) {
        initsvc_store(g_eax+36,initsvc_word(g_eax+36)|8);
        g_ecx=initsvc_word(0x511c10)+1;
        initsvc_store(0x511c10,g_ecx);
        uint32_t flags=initsvc_byte(g_eax+160)|1;
        fc_frame_test8(flags,flags);
        initsvc_store8(g_eax+160,flags);
        g_ecx=fc_frame_low16(g_ecx,MEM16(g_esp+8));
        initsvc_store16(g_eax+164,g_ecx);
    }
    g_esp+=4;
}

/* Script command 0x3b opens (0) or closes (1) a node. Vehicle commands
   20 and 21 in rewrite_travel.c change the same bit. The script supplies
   the node index directly. Only the graph index is checked here. */
void fc_guest_set_graph_node_flag(void) {
    uint32_t sp=g_esp;
    g_esp=sp+4;
    g_eax=MEM32(sp+8);
    player_test(g_eax);
    if ((int32_t)g_eax<0) return;
    player_sub(g_eax,255);
    if (g_eax>255) return;
    g_ecx=MEM32(sp+4);
    player_test(g_ecx);
    if ((int32_t)g_ecx<0) return;
    uint32_t count=initsvc_word(PC_GRAPH_COUNT);
    player_sub(g_ecx,count);
    if ((int32_t)g_ecx>=(int32_t)count) return;
    g_ecx=initsvc_word(pc_route_graph_slot(g_ecx));
    uint32_t close_node=g_eax;
    if (close_node>1) {
        player_flags(FK_DEC,g_eax,1,0);
        --g_eax;
        return;
    }
    uint32_t index=MEM32(sp+12);
    if (!close_node) g_edx=index*(PC_NODE_BYTES/4u);
    g_eax=pc_route_node(g_ecx,index)+PC_NODE_LINKS;
    uint32_t bits=initsvc_byte(g_eax);
    if (close_node) {
        bits|=FC_NODE_CLOSED;
        fc_frame_test8(bits,bits);
    } else {
        uint32_t keep=(uint8_t)~FC_NODE_CLOSED;
        fc_frame_test8(bits,keep);
        bits&=keep;
    }
    g_ecx=fc_frame_low8(g_ecx,bits);
    initsvc_store8(g_eax,bits);
}

static inline void init_zero_words(uint32_t dst,uint32_t count) {
    for (uint32_t n=0;n<count;++n) initsvc_store(dst+4*n,0);
    g_edi=dst+4*count;
    g_ecx=0;
}

void fc_guest_inittags(void) {
    uint32_t sp=g_esp;
    INITSVC_INVOKE(sp,0x43c0f9,FC_ENTRY(fc_guest_recordcreate),0x4a2aa0,72,10);
    g_esp=sp+4;
}
void fc_guest_initdefinitions(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_edi;
    g_ebx=0;
    init_zero_words(PC_FX_AGGREGATES,FC_GENERATOR_PAGE);
    init_zero_words(PC_FX_DEFINITIONS,FC_EFFECT_SLOTS);
    /* Only the status byte of each record is cleared. */
    for (uint32_t i=0;i<FC_EFFECT_SLOTS;++i) initsvc_store8(PC_FX_MODES+4*i,0);
    g_eax=g_edx=4*FC_EFFECT_SLOTS;
    player_sub(g_eax,4*FC_EFFECT_SLOTS);
    initsvc_store(PC_FX_BANK,0);
    initsvc_store8(PC_FX_INJURY_PUBLISH,0);
    initsvc_call(0x42dfa8,FC_ENTRY(fc_guest_inittags),sp-12,0);
    initsvc_call(0x42dfad,FC_ENTRY(fc_guest_areareset),sp-12,0);
    INITSVC_INVOKE(sp-8,0x42dfbb,FC_ENTRY(fc_guest_poolcreate),256,8,1);
    initsvc_store(PC_FX_AGGREGATE_POOL,g_eax);
    g_eax=0;
    initsvc_store(PC_FX_AGGREGATE_QUEUE,g_ebx);
    init_zero_words(PC_FX_ACTIVE,FC_GENERATOR_HEADS);
    initsvc_store(PC_FX_NEWEST,g_ebx);
    initsvc_store(0x4a13e0,g_ebx);
    g_edi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}
void fc_guest_allocationsize(void) {
    g_eax=initsvc_word(MEM32(g_esp+4)-4);
    g_esp+=4;
}
void fc_guest_clearterrain(void) {
    g_eax=0;
    player_test(0);
    initsvc_store(PC_PLATFORM_SUPPORT_COUNT,0);
    initsvc_store(0x4a3ae4,0);
    initsvc_store8(0x4a3d09,0);
    g_esp+=4;
}
/* Clear the allocation size supplied by the allocator. Padding can
   leave a tail shorter than a word. Keep those byte writes visible. */
static void terrain_buffer(uint32_t frame,uint32_t alloc,uint32_t size,
                           uint32_t target,uint32_t requested) {
    INITSVC_INVOKE(frame,alloc,FC_ENTRY(fc_guest_poolalloc),requested,2);
    initsvc_store(target,g_eax);
    INITSVC_INVOKE(frame,size,FC_ENTRY(fc_guest_allocationsize),g_eax);
    uint32_t dst=initsvc_word(target);
    g_edx=g_eax;
    g_eax=0;
    init_zero_words(dst,g_edx/4);
    player_flags(FK_TEST,g_edx,3,0);
    for (unsigned n=0;n<(g_edx&3);++n) initsvc_store8(g_edi++,0);
}
void fc_guest_initterrain(void) {
#ifdef FC_DESKTOP_PLAYER
    fc_texture_reset();
#endif
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_edi;
    g_ebx=g_eax=0;
    player_test(0);
    init_zero_words(0x4a3b08,128);
    initsvc_store8(g_edi++,0);
    initsvc_store(0x4a39c4,0);
    initsvc_store(0x4a39c0,0);
    initsvc_store(0x4a39bc,0);
    initsvc_store(0x4a39b8,0);
    initsvc_call(0x450b0b,FC_ENTRY(fc_guest_clearterrain),sp-12,0);
    initsvc_store(PC_TERRAIN_GRID,g_ebx);
    initsvc_store(0x4a31a8,g_ebx);
    terrain_buffer(sp-8,0x450b23,0x450b31,PC_TERRAIN_SECTIONS,416);
    terrain_buffer(sp-8,0x450b58,0x450b66,PC_TERRAIN_POINTS,PC_TERRAIN_POINT_BYTES);
    player_test(0);
    initsvc_store(0x50dc50,g_ebx);
    init_zero_words(FC_DRAW_SHEETS,11);
    g_eax=initsvc_word(PC_TERRAIN_POINTS);
    initsvc_store8(0x50dc60,g_ebx);
    g_edi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

/* Player slots 12..14 refer to session data. The next four fields
   are 32-bit values with a default row only for slots 15 and 16.
   Earlier slots are unsigned halfwords. */
void fc_guest_playervalue(void) {
    uint32_t sp=g_esp;
    g_esp+=4;
    uint32_t actor=MEM32(sp+4);
    int32_t key=(int32_t)MEM32(sp+8);
    g_ecx=(uint32_t)key;
    if (key<12) {
        g_edx=actor;
        if (!actor) g_edx=initsvc_word(initsvc_word(0x511fd8)+308);
        player_test(0);
        g_eax=initsvc_half(g_edx+2*g_ecx+(actor?0:40));
    } else if (key<=14) {
        uint32_t player=actor?initsvc_i8(actor+193):1;
        uint32_t session=initsvc_word(0x511f80);
        if (key==13) g_edx=session;
        else g_ecx=session;
        player_test(actor);
        g_eax=initsvc_word(session+4*player+(key==12?132:key==13?100:124));
    } else if (key<=18) {
        player_test(actor);
        if (actor) g_eax=initsvc_word(actor+4*g_ecx-28);
        else if (key<=16) {
            g_edx=initsvc_word(0x511fd8);
            uint32_t row=initsvc_word(g_edx+308);
            g_eax=initsvc_word(row+4*g_ecx+12);
        } else g_eax=0;
    } else {
        g_ecx=actor?actor:initsvc_word(initsvc_word(0x511fd0)+172);
        g_eax=initsvc_word(g_ecx+40);
        g_edx=initsvc_word(g_ecx+44);
        player_add(g_eax,g_edx);
        g_eax+=g_edx;
    }
}

void fc_guest_playersound(void) {
    uint32_t sp=g_esp;
    uint32_t player=initsvc_i8(MEM32(sp+4)+193);
    g_edx=initsvc_word(0x511fd0+4*player);
    g_ecx=MEM32(sp+8);
    g_eax=initsvc_byte(g_ecx+19);
    player_test(0);
    INITSVC_INVOKE(sp,0x44830d,FC_ENTRY(fc_guest_soundevent),g_eax,g_edx);
    g_esp=sp+4;
}

static inline void init_copy_words(uint32_t dst,uint32_t src,unsigned count) {
    for (unsigned n=0;n<count;++n) initsvc_store(dst+4*n,initsvc_word(src+4*n));
}

void fc_guest_alignactor(void) {
    uint32_t sp=g_esp;
    fc_frame_save(sp);
    g_eax=MEM32(sp+12);
    g_ebx=MEM32(sp+4);
    g_esi=MEM32(sp+8);
    INITSVC_INVOKE(sp-16,0x41fca5,FC_ENTRY(fc_guest_common_actor_method),2,g_ebx,g_esi,g_eax);
    g_esi=initsvc_word(g_esi+8);
    g_ebp=g_ebx+40;
    g_ecx=initsvc_word(g_esi+36);
    INITSVC_INVOKE(sp-16,0x41fcba,FC_ENTRY(fc_guest_framepose),g_ebp,g_ecx,0);
    g_esi=initsvc_word(g_esi+40);
    g_eax=g_ebx+44;
    init_copy_words(g_eax,g_esi,9);
    g_edi=g_eax+36;
    uint32_t velocity=g_ebx+68;
    g_esi=initsvc_word(velocity);
    initsvc_store(g_ebx+120,g_esi);
    g_esi=initsvc_word(velocity+4);
    initsvc_store(g_ebx+124,g_esi);
    g_edx=initsvc_word(velocity+8);
    initsvc_store(g_ebx+128,g_edx);
    uint32_t offset=initsvc_i16(g_ebx+112);
    MEM32(sp-20)=g_ebx+92;
    g_ecx=initsvc_word(g_ebp);
    player_shift(offset<<4,(offset>>28)&1);
    g_ecx=initsvc_word(g_ecx+52);
    g_edx=g_ecx+8+(offset<<4);
    MEM32(sp-24)=g_edx;
    MEM32(sp-28)=g_eax;
    initsvc_call(0x41fcfe,FC_ENTRY(fc_guest_model_point),sp-32,3);
    fc_frame_return(sp);
}

/* A compact companion object lives inside the player block. Only the
   listed fields belong to its initializer. The last three coordinates
   follow the twelve-word transform. */
void fc_guest_playerproxy(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    g_ebx=MEM32(sp+4);
    g_ecx=0;
    uint32_t base=initsvc_word(g_ebx+172);
    uint32_t proxy=base+680;
    initsvc_store(proxy,0);
    MEM32(sp-12)=g_edi;
    MEM32(sp-16)=0;
    MEM32(sp-20)=proxy;
    for (unsigned i=1;i<=11;++i) initsvc_store(proxy+4*i,i==3?0x08010001:0);
    initsvc_store(proxy+56,0);
    g_edx=proxy+60;
    initsvc_store(proxy+48,0);
    initsvc_store(proxy+52,g_edx);
    initsvc_store(g_edx,1);
    initsvc_store(g_edx+4,16);
    g_eax=initsvc_word(g_ebx+172);
    player_add(g_eax,604);
    g_eax+=604;
    MEM32(sp-24)=g_eax;
    initsvc_call(0x441ca6,FC_ENTRY(fc_guest_framepose),sp-28,3);
    uint32_t target=initsvc_word(g_ebx+172)+608;
    init_copy_words(target,g_ebx+44,12);
    g_edx=initsvc_word(g_ebx+172)+656;
    g_ecx=g_ebx+92;
    g_eax=initsvc_word(g_ecx);
    initsvc_store(g_edx,g_eax);
    g_edi=MEM32(sp-12);
    g_eax=initsvc_word(g_ecx+4);
    g_esi=MEM32(sp-8);
    initsvc_store(g_edx+4,g_eax);
    g_ebx=MEM32(sp-4);
    g_ecx=initsvc_word(g_ecx+8);
    initsvc_store(g_edx+8,g_ecx);
    g_esp=sp+4;
}

void fc_guest_findactor(void) {
    uint32_t sp=g_esp;
    g_eax=initsvc_word(0x50e400);
    if (g_eax) g_ecx=MEM32(sp+4);
    while (g_eax) {
        g_edx=initsvc_half(g_eax+20);
        if (g_edx==g_ecx) {
            player_sub(g_edx,g_ecx);
            g_ecx=MEM32(sp+8);
            MEM32(sp-4)=0;
            MEM32(sp-8)=g_ecx;
            MEM32(sp-12)=g_eax;
            MEM32(sp-16)=12;
            initsvc_callback(0x43b508,g_eax+4,sp-20,4);
            g_esp=sp+4;
            return;
        }
        g_eax=initsvc_word(g_eax);
    }
    player_test(0);
    g_esp=sp+4;
}

static inline void init_radius_target(uint32_t sp) {
    g_edi=initsvc_word(g_esi+188);
    player_test(g_edi);
    if (!g_edi) return;
    g_eax=initsvc_word(g_edi+8);
    g_ecx=initsvc_word(g_esi+184);
    player_sub(g_eax,g_ecx);
    if (g_eax!=g_ecx) return;
    g_ecx=g_esi+80;
    g_edx=g_edi+92;
    INITSVC_INVOKE(sp-20,0x423dd3,FC_ENTRY(fc_guest_separation),g_edx,g_ecx);
    g_ecx=initsvc_word(g_esi+176);
    MEM32(sp-8)=g_eax;
    player_sub(g_eax,g_ecx);
    if ((int32_t)g_eax>=(int32_t)g_ecx) return;

    /* Only the overflow cases have demonstrated the two calls below. */
    uint32_t distance=g_eax,radius=g_ecx;
    MEM32(sp-8)=radius-distance;
    g_ecx=initsvc_i16(g_esi+26);
    FcRadiusResponse response=fc_radius_response(radius,distance,(int16_t)g_ecx);
    MEM32(sp+4)=response.scale;
    g_edx=response.high;
    g_eax=(uint32_t)((int32_t)response.product>>16);
    player_shift(g_eax,(response.product>>15)&1);
    g_ebx=MEM32(sp+8);
    MEM32(sp-24)=g_ebx;
    MEM32(sp-28)=g_esi;
    MEM32(sp-32)=g_edi;
    MEM32(sp-36)=10;
    initsvc_store16(g_esi+26,g_eax);
    initsvc_callback(0x423e24,g_edi+4,sp-40,4);
    player_test(g_eax);
    if (!g_eax) return;
    MEM32(sp-24)=g_ebx;
    MEM32(sp-28)=g_esi;
    MEM32(sp-32)=g_edi;
    MEM32(sp-36)=11;
    initsvc_callback(0x423e33,g_edi+4,sp-40,4);
}

void fc_guest_radiusmethod(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebp;
    g_ebp=sp-4;
    MEM32(sp-8)=g_ecx;
    MEM32(sp-12)=g_ebx;
    MEM32(sp-16)=g_esi;
    g_esi=MEM32(sp+4);
    MEM32(sp-20)=g_edi;
    g_eax=initsvc_word(g_esi+176);
    if ((int32_t)g_eax>0) {
        g_ecx=initsvc_word(g_esi+192);
        g_edx=initsvc_i16(g_esi+26);
        player_add(g_esi,80);
        g_esi+=80;
        INITSVC_INVOKE(sp-20,0x423da5,FC_ENTRY(fc_guest_effectarea),g_esi,g_edx,g_eax,g_ecx);
    } else init_radius_target(sp);
    g_edi=MEM32(sp-20);
    g_esi=MEM32(sp-16);
    g_ebx=MEM32(sp-12);
    g_ebp=MEM32(sp-4);
    g_esp=sp+4;
}

/* The overlay sees only live actors with an enabled marker and
   a nonempty display descriptor. An invisible actor stays in the list. */
void fc_guest_actormarkers(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=initsvc_word(0x50e400);
    player_test(g_esi);
    if (g_esi) {
        MEM32(sp-8)=g_edi;
        g_edi=MEM32(sp+12);
        MEM32(sp-12)=g_ebp;
        g_ebp=MEM32(sp+4);
        MEM32(sp-16)=g_ebx;
        g_ebx=MEM32(sp+8);
        do {
            g_eax=initsvc_word(g_esi+8);
            if ((int32_t)g_eax>0) {
                g_eax=fc_frame_low8(g_eax,initsvc_byte(g_esi+35));
                if ((uint8_t)g_eax && !(initsvc_byte(g_esi+36)&48)) {
                    g_eax=initsvc_word(g_esi+40);
                    player_test(g_eax);
                    if (g_eax) INITSVC_INVOKE(sp-16,0x43bf99,FC_ENTRY(fc_guest_radarunits),g_esi,g_ebp,g_ebx,g_edi);
                }
            }
            g_esi=initsvc_word(g_esi);
            player_test(g_esi);
        } while (g_esi);
        g_ebx=MEM32(sp-16);
        g_ebp=MEM32(sp-12);
        g_edi=MEM32(sp-8);
    }
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

/* The caller can resume any of the six command handlers with a live
   four-register save frame. A successful allocation publishes the pool
   before returning a Boolean to the caller. */
static void init_dome_create(uint32_t sp) {
    INITSVC_INVOKE(sp-16,0x4198cb,FC_ENTRY(fc_guest_ringattach),g_esi);
    g_eax=fc_frame_low16(g_eax,initsvc_half(g_esi+18));
    g_ecx=fc_frame_low16(g_ecx,initsvc_half(g_esi+120));
    g_edx=fc_frame_low16(g_edx,initsvc_half(g_esi+122));
    initsvc_store16(g_esi+154,g_eax);
    uint32_t options=initsvc_half(g_esi+152);
    g_eax=fc_frame_low16(g_eax,options);
    fc_frame_test8(g_eax,64);
    initsvc_store16(g_esi+114,0);
    initsvc_store16(g_esi+118,20);
    initsvc_store16(g_esi+124,g_ecx);
    initsvc_store16(g_esi+126,g_edx);
    if (options&64) {
        uint32_t flags=2;
        if (options&256) flags|=16;
        if (options&128) flags|=1;
        MEM8(sp+16)=(uint8_t)flags;
        uint32_t modes=initsvc_half(g_esi+26);
        player_flags(FK_NARROW(FK_TEST,16),modes<<16,0x01040000,0);
        if (modes&0x104) {
            flags|=8;
            MEM8(sp+16)=(uint8_t)flags;
            fc_frame_test8(flags,flags);
        }
        g_ecx=MEM32(sp+16);
        INITSVC_INVOKE(sp-16,0x419934,FC_ENTRY(fc_guest_areameshcreate),256,g_ecx);
        initsvc_store(g_esi+156,g_eax);
        player_test(g_eax);
        if (!g_eax) return;
    }
    g_eax=1;
}

enum DomeAction {
    DOME_CREATE, DOME_IGNORE_FIRST, DOME_READY, DOME_IGNORE_LAST, DOME_RELEASE, DOME_COMMON
};

static enum DomeAction dome_action(uint32_t command) {
    switch (command) {
    case 0: return DOME_CREATE;
    case 1: return DOME_IGNORE_FIRST;
    case 6: return DOME_READY;
    case 9: return DOME_IGNORE_LAST;
    case 10: return DOME_RELEASE;
    default: return DOME_COMMON;
    }
}

static void init_dome_command(enum DomeAction action,uint32_t sp) {
    switch (action) {
    case DOME_CREATE:
        init_dome_create(sp);
        break;
    case DOME_RELEASE: {
        uint32_t flags=initsvc_byte(g_esi+152);
        fc_frame_test8(flags,64);
        if (flags&64) {
            g_eax=initsvc_word(g_esi+156);
            player_test(g_eax);
            if (g_eax) INITSVC_INVOKE(sp-16,0x419969,FC_ENTRY(fc_guest_areameshfree),g_eax);
        }
        INITSVC_INVOKE(sp-16,0x419972,FC_ENTRY(fc_guest_poolfree),g_esi);
        g_eax=0;
        player_test(0);
        break;
    }
    case DOME_IGNORE_FIRST:
    case DOME_IGNORE_LAST:
        g_eax=0;
        player_test(0);
        break;
    case DOME_READY: {
        uint32_t value=initsvc_half(g_esi+134);
        player_flags(FK_NARROW(FK_CMP,16),value<<16,0,0);
        g_eax=value==0;
        break;
    }
    case DOME_COMMON:
        INITSVC_INVOKE(sp-16,0x41999d,FC_ENTRY(fc_guest_effectcommon),g_edi,g_esi,g_ebp,g_ebx);
        break;
    }
    fc_frame_return(sp);
}

void fc_guest_initdome(void) {
    uint32_t sp=g_esp;
    fc_frame_save(sp);
    g_ebx=MEM32(sp+16);
    g_ebp=MEM32(sp+12);
    g_esi=MEM32(sp+8);
    g_edi=MEM32(sp+4);
    INITSVC_INVOKE(sp-16,0x419898,FC_ENTRY(fc_guest_effectprefix),g_edi,g_esi,g_ebp,g_ebx);
    if (g_eax) {
        g_eax=0;
        player_test(0);
        fc_frame_return(sp);
    } else if (g_edi>10) {
        player_sub(g_edi,10);
        init_dome_command(DOME_COMMON,sp);
    } else {
        player_test(0);
        g_eax=dome_action(g_edi);
        FC_SWITCH(0x4199ac+4*g_eax);
        init_dome_command(g_eax,sp);
    }
}
void fc_guest_resume_initdome_0(void) { init_dome_command(DOME_CREATE,g_esp+16); }
void fc_guest_resume_initdome_1(void) { init_dome_command(DOME_RELEASE,g_esp+16); }
void fc_guest_resume_initdome_2(void) { init_dome_command(DOME_IGNORE_FIRST,g_esp+16); }
void fc_guest_resume_initdome_3(void) { init_dome_command(DOME_READY,g_esp+16); }
void fc_guest_resume_initdome_4(void) { init_dome_command(DOME_IGNORE_LAST,g_esp+16); }
void fc_guest_resume_initdome_5(void) { init_dome_command(DOME_COMMON,g_esp+16); }

/* Resolve the attachment first. The distance test subtracts the signed
   radius in sixteenths before deciding whether to submit the dome. */
static void queue_dome(uint32_t sp) {
    MEM8(sp+4)=(uint8_t)(initsvc_byte(g_esi+26)&4);
    g_eax=initsvc_word(g_esi+28);
    player_test(g_eax);
    g_ecx=g_eax?initsvc_word(g_eax+52):0;
    g_edx=g_esi+52;
    MEM32(sp-32)=g_edx;
    g_edx=fc_frame_low8(g_edx,initsvc_byte(g_esi+14));
    MEM32(sp-36)=g_eax;
    g_eax=MEM32(sp+4);
    MEM32(sp-40)=g_eax;
    g_eax=fc_frame_low16(g_eax,initsvc_half(g_esi+26));
    MEM32(sp-44)=g_edx;
    MEM32(sp-48)=g_eax;
    MEM32(sp-52)=g_ecx;
    initsvc_call(0x418d39,FC_ENTRY(fc_guest_effectanchor),sp-56,6);

    g_edi=g_eax;
    uint32_t x=initsvc_word(g_ebx);
    g_ebp=initsvc_word(g_ebx+4);
    MEM32(sp-12)=initsvc_word(g_edi+36)-x;
    g_edx=initsvc_word(g_edi+40);
    uint32_t z=initsvc_word(g_ebx+8);
    g_edx-=g_ebp;
    g_ebp=fc_frame_low16(g_ebp,initsvc_half(g_esi+18));
    MEM32(sp-8)=g_edx;
    g_eax=initsvc_word(g_edi+44);
    player_sub(g_eax,z);
    g_eax-=z;
    g_ecx=sp-12;
    MEM32(sp-32)=g_ecx;
    MEM32(sp-4)=g_eax;
    initsvc_call(0x418d6f,FC_ENTRY(fc_guest_length),sp-36,1);
    g_edx=(uint32_t)(int16_t)g_ebp<<4;
    g_eax-=g_edx;
    if ((int32_t)g_eax>=0x20000) return;
    player_sub(g_eax,0x20000);

    /* Each channel occupies only the low byte of its argument. */
    g_eax=fc_frame_low8(g_eax,initsvc_byte(g_esi+143));
    g_ecx=fc_frame_low8(g_ecx,initsvc_byte(g_esi+142));
    g_edx=fc_frame_low8(g_edx,initsvc_byte(g_esi+141));
    MEM32(sp-32)=g_eax;
    g_eax=fc_frame_low8(g_eax,initsvc_byte(g_esi+139));
    MEM32(sp-36)=g_ecx;
    g_ecx=fc_frame_low8(g_ecx,initsvc_byte(g_esi+138));
    MEM32(sp-40)=g_edx;
    g_edx=fc_frame_low8(g_edx,initsvc_byte(g_esi+137));
    MEM32(sp-44)=g_eax;
    g_eax=initsvc_word(g_esi+156);
    MEM32(sp-48)=g_ecx;
    MEM32(sp-52)=g_edx;
    MEM32(sp-56)=g_ebp;
    MEM32(sp-60)=g_edi;
    MEM32(sp-64)=g_eax;
    initsvc_call(0x418db9,FC_ENTRY(fc_guest_domedraw),sp-68,9);
}

void fc_guest_queueeffect(void) {
    uint32_t sp=g_esp;
    MEM32(sp-16)=g_esi;
    g_esi=MEM32(sp+4);
    if (g_esi) {
        MEM32(sp-20)=g_edi;
        MEM32(sp-24)=g_ebp;
        MEM32(sp-28)=g_ebx;
        g_ebx=MEM32(sp+8);
        do {
            if (!(initsvc_byte(g_esi+15)&8)) {
                uint32_t options=initsvc_byte(g_esi+152);
                if (options&64) queue_dome(sp);
                else {
                    fc_frame_test8(options,64);
                    INITSVC_INVOKE(sp-28,0x418dc5,FC_ENTRY(fc_guest_ringdraw),g_esi,g_ebx);
                }
            }
            g_esi=initsvc_word(g_esi);
        } while (g_esi);
        g_ebx=MEM32(sp-28);
        g_ebp=MEM32(sp-24);
        g_edi=MEM32(sp-20);
    }
    g_esi=MEM32(sp-16);
    player_add(sp-12,12);
    g_esp=sp+4;
}

#include "rendering/effects/native_generation.h"
#include "gameplay/actors/rewrite_actor_selection.h"

static int dual_visible(uint32_t f);
static const PcSelection paired_selection={
    FC_TWO_CENTERS,initsvc_word,initsvc_byte,initsvc_store,dual_visible
};

/* The second camera can admit an actor the first cannot see. When it
   is already close to the first camera the original skips that test.
   Both cameras use the same fixed-point range approximation as solo. */
static void dual_measure(uint32_t f) {
    g_ebp=initsvc_word(g_esi+PC_ACTOR_X);
    g_ebx=initsvc_word(g_esi+PC_ACTOR_Z);
    FcSelectionDistance first=fc_selection_distance(g_ebp-MEM32(f+PC_PICK_X),g_ebx-MEM32(f+PC_PICK_Z));
    MEM32(f+PC_PAIR_DX)=first.distance-first.depth_term;
    g_edi=first.depth_term;
    g_ecx=first.distance;
    if (!fc_selection_near(g_ecx)) {
        g_ebp-=MEM32(f+PC_PAIR_X);
        g_ebx-=MEM32(f+PC_PAIR_Z);
        FcSelectionDistance second=fc_selection_distance(g_ebp,g_ebx);
        g_edi=second.distance;
        g_ebp=second.depth_term;
        g_ecx=fc_selection_closer(g_ecx,g_edi);
    }
}

static void dual_audible(uint32_t f) {
    if (!fc_selection_near(g_ecx)) {
        if (g_eax&FC_ACTOR_CHANNEL_ACTIVE) {
            player_flags(FK_TEST,g_eax,FC_ACTOR_CHANNEL_ACTIVE,0);
            g_edx=initsvc_i8(g_esi+PC_ACTOR_CHANNEL_HANDLE);
            g_eax=initsvc_word(g_esi+PC_ACTOR_ID);
            INITSVC_INVOKE(f,0x43b9db,FC_ENTRY(fc_guest_channelstop),g_eax,g_edx);
            g_eax=initsvc_word(g_esi+PC_ACTOR_FLAGS)&~FC_ACTOR_CHANNEL_ACTIVE;
            initsvc_store(g_esi+PC_ACTOR_FLAGS,g_eax);
        }
        return;
    }
    pc_selection_script(&paired_selection,f);
    g_ecx=fc_frame_low8(g_ecx,initsvc_byte(g_esi+PC_ACTOR_CHANNEL));
    if (!(uint8_t)g_ecx) return;
    if (g_eax&FC_ACTOR_CHANNEL_ACTIVE) {
        player_flags(FK_TEST,g_eax,FC_ACTOR_CHANNEL_ACTIVE,0);
        g_ecx=initsvc_i8(g_esi+PC_ACTOR_CHANNEL_HANDLE);
        g_edx=initsvc_word(g_esi+PC_ACTOR_Z);
        g_eax=initsvc_word(g_esi+PC_ACTOR_X);
        MEM32(f-4)=g_ecx;
        g_ecx=initsvc_word(g_esi+PC_ACTOR_ID);
        MEM32(f-8)=UINT32_MAX;
        MEM32(f-12)=g_edx;
        MEM32(f-16)=g_eax;
        MEM32(f-20)=g_ecx;
        initsvc_call(0x43b9c1,FC_ENTRY(fc_guest_association_move),f-24,5);
    } else {
        uint32_t z=initsvc_word(g_esi+PC_ACTOR_Z);
        g_ecx=initsvc_word(g_esi+PC_ACTOR_X);
        g_edx=initsvc_word(g_esi+PC_ACTOR_ID);
        MEM32(f-4)=UINT32_MAX;
        MEM32(f-8)=z;
        player_test(0);
        g_eax=initsvc_byte(g_esi+PC_ACTOR_CHANNEL);
        MEM32(f-12)=g_ecx;
        MEM32(f-16)=g_edx;
        MEM32(f-20)=g_eax;
        initsvc_call(0x43b995,FC_ENTRY(fc_guest_association_add),f-24,5);
        initsvc_store8(g_esi+PC_ACTOR_CHANNEL_HANDLE,g_eax);
        if ((int8_t)g_eax>=0) {
            g_eax=initsvc_word(g_esi+PC_ACTOR_FLAGS)|FC_ACTOR_CHANNEL_ACTIVE;
            initsvc_store(g_esi+PC_ACTOR_FLAGS,g_eax);
        }
    }
}

static int dual_visible(uint32_t f) {
    g_eax=initsvc_word(g_esi+PC_ACTOR_ID);
    if (!fc_roster_member(g_eax)) return 0;
    dual_measure(f);
    if (!pc_select_actor(&paired_selection,f)) {
        if (g_eax&FC_ACTOR_CHANNEL_ACTIVE) {
            player_flags(FK_TEST,g_eax,FC_ACTOR_CHANNEL_ACTIVE,0);
            g_ecx=initsvc_i8(g_esi+PC_ACTOR_CHANNEL_HANDLE);
            g_edx=initsvc_word(g_esi+PC_ACTOR_ID);
            INITSVC_INVOKE(f,0x43b921,FC_ENTRY(fc_guest_channelstop),g_edx,g_ecx);
            g_eax=initsvc_word(g_esi+PC_ACTOR_FLAGS)&~FC_ACTOR_CHANNEL_ACTIVE;
            initsvc_store(g_esi+PC_ACTOR_FLAGS,g_eax);
        }
        return 0;
    }
    dual_audible(f);
    return 1;
}

static void dual_pass(uint32_t f,enum PcSelectionStart phase) {
    pc_build_selection(&paired_selection,f,phase);
    if (g_eax) INITSVC_INVOKE(f,0x43ba41,FC_ENTRY(fc_guest_actorscript),g_eax);
    fc_frame_return(f+16);
    player_add(f+16,44);
    g_esp+=44;
}

void fc_guest_dualcamera(void) {
    uint32_t f=g_esp-60;
    uint32_t session=initsvc_word(PC_SESSION);
    fc_frame_save(f+16);
    pc_selection_capacity(&paired_selection,session);
    uint32_t first=initsvc_word(PC_PLAYER_ACTORS);
    g_edx=0;
    MEM32(f+PC_PAIR_BEST)=0;
    MEM32(f+PC_PAIR_DISTANCE)=0x40000000;
    MEM32(f+PC_PICK_X)=initsvc_word(first+PC_ACTOR_X);
    MEM32(f+PC_PICK_Z)=initsvc_word(first+PC_ACTOR_Z);
    uint32_t second=initsvc_word(PC_PLAYER_ACTORS+4);
    MEM32(f+PC_PAIR_X)=initsvc_word(second+PC_ACTOR_X);
    MEM32(f+PC_PAIR_Z)=initsvc_word(second+PC_ACTOR_Z);
    uint32_t shared=initsvc_word(PC_SELECTION_FOCUS);
    if (shared) {
        MEM32(f+PC_PICK_X)=MEM32(f+PC_PAIR_X)=initsvc_word(shared+PC_ACTOR_X);
        MEM32(f+PC_PICK_Z)=MEM32(f+PC_PAIR_Z)=initsvc_word(shared+PC_ACTOR_Z);
    }
    MEM32(f+PC_PAIR_DUE)=0;
    MEM32(f+PC_PICK_RADIUS)=FC_SELECTION_RADIUS;
    dual_pass(f,PC_PICK_BEGIN);
}
void fc_guest_resume_dualcamera_0(void) { dual_pass(g_esp,PC_PICK_BEGIN); }
void fc_guest_resume_dualcamera_1(void) { dual_pass(g_esp,PC_PICK_VISIT); }
void fc_guest_resume_dualcamera_2(void) {
    initsvc_store(g_esi+PC_ACTOR_FLAGS,g_eax);
    dual_pass(g_esp,PC_PICK_APPEND);
}
void fc_guest_resume_dualcamera_3(void) { dual_pass(g_esp,PC_PICK_APPEND); }

/* A section contains 16 by 16 tiles. The screen window spans 24 tile
   intervals in X and 16 or 32 in Z. The last row check includes +25
   when a selected section still contains it. */
enum TacticalPhase { TACT_COLUMN, TACT_LOAD, TACT_REGION, TACT_NEXT_ROW, TACT_ROW,
                     TACT_ADVANCE, TACT_VERTICAL, TACT_VIEW, TACT_OUTLINE };
enum {
    TC_WIDTH=16, TC_ROW=20, TC_COLUMN=24, TC_Z_WORLD=28, TC_GRID_X=32,
    TC_SECTION_X=36, TC_ORIGIN_X=40, TC_X_WORLD=44, TC_TILE_X=48,
    TC_FINAL_Z=52, TC_BOX_X=56, TC_BOX_Y=60, TC_BASE_X=64, TC_START_X=68,
    TC_DELTA=72, TC_PAD_X=76, TC_PAD_Z=80, TC_SECTION=84, TC_FINAL_X=88,
    TC_FIRST_Z=92, TC_LOW=96, TC_HIGH=104, TC_PLAYER=116, TC_ORIGIN_Z=120
};
#define TC(field) MEM32(frame+TC_##field)

static void tactical_section(uint32_t frame) {
    g_ecx=initsvc_word(PC_TERRAIN_GRID);
    uint32_t width=initsvc_word(g_ecx+PC_TERRAIN_WIDTH);
    uint32_t descriptor=initsvc_word(g_ecx+pc_terrain_cell_offset(g_eax,g_esi,width));
    g_ecx=initsvc_word(PC_TERRAIN_SECTIONS);
    g_ebx=initsvc_word(g_ecx+pc_terrain_section_offset(descriptor));
    TC(SECTION)=g_ebx;

    g_eax=initsvc_i8(g_ebx+879);
    player_sub(g_eax,UINT32_MAX);
    if (g_eax!=UINT32_MAX) {
        g_edx=initsvc_i8(0x50dc61);
        player_sub(g_eax,g_edx);
        if (g_eax!=g_edx) {
            initsvc_store8(0x50dc61,g_eax);
            g_ecx=initsvc_word(0x50dc64+4*g_eax);
            INITSVC_INVOKE(frame,0x451b74,FC_ENTRY(fc_guest_terrainlight),g_ecx);
        }
    }
    g_edx=initsvc_i8(g_ebx+969);
    INITSVC_INVOKE(frame,0x451b84,FC_ENTRY(fc_guest_uvoffset),g_edx);
    g_edx=(g_eax&255)<<8;
    g_eax=initsvc_i8(g_ebx+968);
    TC(TILE_X)=g_edx;
    INITSVC_INVOKE(frame,0x451b9c,FC_ENTRY(fc_guest_uvoffset),g_eax);
    initsvc_store16(0x4a3ab8,TC(TILE_X)|g_eax);
    g_edx=g_edi*0xa0000;
    g_eax=TC(BASE_X);
    g_ecx=TC(SECTION_X);
    TC(ROW)=0;
    TC(TILE_X)=g_eax;
    TC(START_X)=g_edx;
    TC(X_WORLD)=g_ecx;
}

/* Cull against the inclusive window before reading a tile descriptor. */
static void tactical_strip(uint32_t frame) {
    g_ebx=g_ebp*0xa0000;
    g_ebp=TC(Z_WORLD);
    g_esi<<=4;
    for (g_edi=0;g_edi<16;++g_edi) {
        uint32_t dz=g_esi-TC(ORIGIN_Z);
        if ((int32_t)dz>=0) {
            if ((int32_t)dz>(int32_t)TC(WIDTH)) break;
            MEM32(frame-4)=TC(DELTA)-TC(PAD_X);
            uint32_t coord=g_ebp-g_ebx;
            player_sub(coord,TC(PAD_Z));
            MEM32(frame-8)=coord-TC(PAD_Z);
            g_edx=TC(SECTION);
            g_eax=TC(ROW);
            g_ecx=g_edi+g_eax;
            MEM32(frame-12)=g_ecx;
            MEM32(frame-16)=g_edx;
            initsvc_call(0x451c33,FC_ENTRY(fc_guest_radartile),frame-20,4);
        }
        g_ebp+=0xa0000;
        ++g_esi;
    }
    g_edi=TC(ORIGIN_X);
    g_ebp=TC(ORIGIN_Z);
    g_esi=TC(COLUMN);
}

static void tactical_terrain(uint32_t frame,enum TacticalPhase phase) {
    for (;;) {
        if (phase==TACT_COLUMN) {
            TC(COLUMN)=g_esi;
            if ((int32_t)g_esi>(int32_t)g_ebx) phase=TACT_ADVANCE;
            else {
                TC(BASE_X)=g_eax<<4;
                TC(Z_WORLD)=g_esi*0xa00000;
                phase=TACT_REGION;
            }
        }
        if (phase!=TACT_ADVANCE) {
            if (phase==TACT_LOAD) g_eax=TC(GRID_X);
            if (phase==TACT_REGION || phase==TACT_LOAD) tactical_section(frame);
            if (phase==TACT_NEXT_ROW) g_edx=TC(START_X);
            for (;;) {
                g_eax-=g_edi;
                TC(DELTA)=g_ecx-g_edx;
                if ((int32_t)g_eax>25) break;
                if ((int32_t)g_eax>=0) tactical_strip(frame);
                g_ecx=TC(X_WORLD)+0xa0000;
                g_edx=TC(ROW)+16;
                g_eax=TC(TILE_X)+1;
                TC(X_WORLD)=g_ecx;
                TC(TILE_X)=g_eax;
                TC(ROW)=g_edx;
                if ((int32_t)g_edx>=256) break;
                g_edx=TC(START_X);
            }
            g_ecx=TC(Z_WORLD)+0xa00000;
            g_eax=TC(FINAL_Z);
            ++g_esi;
            TC(COLUMN)=g_esi;
            TC(Z_WORLD)=g_ecx;
            if ((int32_t)g_esi<=(int32_t)g_eax) {
                phase=TACT_LOAD;
                continue;
            }
            g_ecx=TC(FINAL_X);
            g_esi=TC(FIRST_Z);
            g_ebx=g_eax;
            g_eax=TC(GRID_X);
        }
        g_edx=TC(SECTION_X)+0xa00000;
        ++g_eax;
        TC(GRID_X)=g_eax;
        TC(SECTION_X)=g_edx;
        if ((int32_t)g_eax>(int32_t)g_ecx) break;
        phase=TACT_COLUMN;
    }
}

static uint32_t tactical_edge(uint32_t pos) {
    if ((int32_t)pos<0) return 0;
    return pos>53?53:pos;
}
static uint32_t tactical_extent(uint32_t factor,uint32_t span) {
    uint32_t scaled=(uint32_t)((int32_t)factor>>8)*span;
    return (uint32_t)((int32_t)scaled>>24);
}

static void tactical_overlay(uint32_t frame,enum TacticalPhase phase) {
    if (phase<TACT_VERTICAL) {
        g_ebx=TC(PLAYER);
        g_edx=TC(WIDTH)<<13;
        g_edi=g_edx;
        g_eax=initsvc_word(g_ebx+172);
        g_ecx=TC(LOW)+g_edi;
        g_edx=MEM32(frame+TC_LOW+4);
        player_add(g_edx,0x30000);
        g_edx+=0x30000;
        TC(HIGH)=g_ecx;
        MEM32(frame+TC_HIGH+4)=g_edx;
        g_ecx=initsvc_i8(g_eax+193);
        g_edx=frame+TC_HIGH;
        g_eax=frame+TC_LOW;
        INITSVC_INVOKE(frame,0x451d1b,FC_ENTRY(fc_guest_actormarkers),g_eax,g_edx,g_ecx);
        g_edx=TC(LOW);
        g_eax=frame+TC_BOX_Y;
        g_ecx=frame+TC_BOX_X;
        INITSVC_INVOKE(frame,0x451d37,FC_ENTRY(fc_guest_radarmap),g_ecx,g_eax,g_edx,MEM32(frame+TC_LOW+4));
        g_eax=tactical_extent(initsvc_word(0x4a3af8),g_edi);
        g_ecx=tactical_edge(TC(BOX_X)+g_eax);
    }
    if (phase<=TACT_VERTICAL) {
        uint32_t factor=initsvc_word(0x4a3afc);
        g_ecx-=g_eax;
        TC(BOX_X)=g_ecx;
        g_edx=tactical_extent(factor,0x30000);
        g_esi=tactical_edge(TC(BOX_Y)+g_edx);
    }
    if (phase<=TACT_VIEW) {
        g_ebp=initsvc_word(g_ebx+172);
        g_esi-=g_edx;
        TC(BOX_Y)=g_esi;
        g_ebp=initsvc_byte(g_ebp+193) && initsvc_byte(0x511f54)?100:0;
    }
    MEM32(frame-4)=1;
    MEM32(frame-8)=g_edx*2;
    MEM32(frame-12)=g_eax*2;
    player_add(g_ecx,g_ebp);
    g_ecx+=g_ebp;
    g_edx=2*g_esi+6;
    g_eax=2*g_ecx+6;
    MEM32(frame-16)=g_edx;
    MEM32(frame-20)=g_eax;
    MEM32(frame-24)=0x7fff;
    initsvc_call(0x451dd6,FC_ENTRY(fc_guest_meterpanel),frame-28,6);
    g_edx=initsvc_word(g_ebx+172);
    g_ecx=frame+TC_LOW;
    g_eax=initsvc_word(g_edx+768);
    INITSVC_INVOKE(frame,0x451df6,FC_ENTRY(fc_guest_radarheading),g_eax,g_ecx,g_edi,0x30000);
    fc_frame_return(frame+16);
    player_add(frame+16,96);
    g_esp+=96;
}

static void tactical_redraw(uint32_t frame,enum TacticalPhase phase) {
    if (phase<=TACT_ADVANCE) tactical_terrain(frame,phase);
    tactical_overlay(frame,phase);
}

void fc_guest_drawtactical(void) {
    uint32_t frame=g_esp-112;
    uint32_t width=initsvc_byte(0x511f54)?16:32;
    fc_frame_save(frame+16);
    TC(WIDTH)=width;
    g_ebx=TC(ORIGIN_Z);
    g_esi=width/2;
    g_ecx=g_esi*0xa0000;
    g_eax=0;
    g_edi=g_edx=width<<12;
    player_add(g_edx,0);
    INITSVC_INVOKE(frame,0x451a6a,FC_ENTRY(fc_guest_radarbounds),g_ebx,g_edi);
    uint32_t z=initsvc_word(g_ebx+8);
    TC(LOW)=z-g_edi;
    TC(PAD_Z)=(z&8191)*80;
    uint32_t x=initsvc_word(g_ebx);
    initsvc_store8(0x50dc61,255);
    MEM32(frame+TC_LOW+4)=x-0x18000;
    TC(PAD_X)=(x&8191)*80;
    g_edi=(uint32_t)((int32_t)x>>13)-12;
    g_ebp=(uint32_t)((int32_t)z>>13)-g_esi;
    TC(ORIGIN_Z)=g_ebp;
    TC(ORIGIN_X)=g_edi;
    g_eax=(uint32_t)((int32_t)g_edi>>4);
    TC(GRID_X)=g_eax;
    g_ecx=(uint32_t)((int32_t)(g_edi+24)>>4);
    TC(FINAL_X)=g_ecx;
    g_esi=(uint32_t)((int32_t)g_ebp>>4);
    g_ebx=(uint32_t)((int32_t)(width+g_ebp)>>4);
    g_edx=g_eax*0xa00000;
    TC(FIRST_Z)=g_esi;
    TC(FINAL_Z)=g_ebx;
    TC(SECTION_X)=g_edx;
    tactical_redraw(frame,TACT_COLUMN);
}
void fc_guest_resume_drawtactical_0(void) { tactical_redraw(g_esp,TACT_COLUMN); }
void fc_guest_resume_drawtactical_1(void) { tactical_redraw(g_esp,TACT_LOAD); }
void fc_guest_resume_drawtactical_2(void) { tactical_redraw(g_esp,TACT_REGION); }
void fc_guest_resume_drawtactical_3(void) { tactical_redraw(g_esp,TACT_NEXT_ROW); }
void fc_guest_resume_drawtactical_4(void) { tactical_redraw(g_esp,TACT_ROW); }
void fc_guest_resume_drawtactical_5(void) { tactical_redraw(g_esp,TACT_ADVANCE); }
void fc_guest_resume_drawtactical_6(void) { tactical_redraw(g_esp,TACT_VERTICAL); }
void fc_guest_resume_drawtactical_7(void) { tactical_redraw(g_esp,TACT_VIEW); }
void fc_guest_resume_drawtactical_8(void) { tactical_redraw(g_esp,TACT_OUTLINE); }
#undef TC
