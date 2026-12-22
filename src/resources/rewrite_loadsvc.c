/* Mission data published into the game registry. */
#include "native_loadsvc.h"
#include "rendering/rewrite_draw_layout.h"
#include "gameplay/weapons/rewrite_pulse_layout.h"
#include "gameplay/physics/rewrite_contact_layout.h"
#include "rendering/models/rewrite_model_layout.h"
#include "rendering/effects/rewrite_sprite_layout.h"
#include "rendering/effects/rewrite_effect_layout.h"
#include "gameplay/weapons/rewrite_dispatch_layout.h"
#include "gameplay/ai/rewrite_route_layout.h"
#include "rewrite_resource_layout.h"
#include "gameplay/actors/actor_class.h"
#include "rewrite_loadsvc_frame.h"

static inline void definition_status(void) {
    player_flags(FK_NARROW(FK_TEST,24),g_eax<<24,g_eax<<24,0);
}

/* Copy in field order. A byte copy or an overlap-safe bulk move would
   have different reads when two records share memory. */
static inline void copy_definition(void) {
    for (;g_ecx;--g_ecx) {
        uint32_t field=loadsvc_word(g_esi);
        loadsvc_store(g_edi,field);
        g_esi+=4;
        g_edi+=4;
    }
}

static inline void register_definition(uint32_t bytes,uint32_t query,uint32_t allocate,
                                       uint32_t publish,int cloud) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    LOADSVC_INVOKE(sp-4,query,FC_ENTRY(fc_guest_proximityplace),g_esi);
    definition_status();
    if (!(uint8_t)g_eax) {
        /* The cloud path saves the destination register earlier and
           assumes allocation succeeds. The other three test the result. */
        if (cloud) MEM32(sp-8)=g_edi;
        LOADSVC_INVOKE(sp-(cloud?8:4),allocate,FC_ENTRY(fc_guest_poolalloc),bytes,2);
        if (!cloud) player_test(g_eax);
        if (cloud || g_eax) {
            if (!cloud) MEM32(sp-8)=g_edi;
            g_ecx=bytes/4;
            g_edi=g_eax;
            if (!cloud) MEM32(sp-12)=g_eax;
            copy_definition();
            if (cloud) MEM32(sp-12)=g_eax;
            loadsvc_call(publish,FC_ENTRY(fc_guest_effectpublish),sp-16,1);
            g_edi=MEM32(sp-8);
        }
    }
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_ringdef(void) { register_definition(84,0x4196a6,0x4196b6,0x4196cd,0); }
void fc_guest_clouddef(void) { register_definition(96,0x42ad16,0x42ad27,0x42ad39,1); }
void fc_guest_visualdef(void) { register_definition(88,0x43cd96,0x43cda6,0x43cdbd,0); }
void fc_guest_linkfragmentdef(void) { register_definition(76,0x43f116,0x43f126,0x43f13d,0); }

static inline void unpack_definition(uint32_t body,uint32_t dispatch,uint32_t release,
                                     void (*install)(void)) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    g_eax=loadsvc_word(g_esi+28);
    g_ecx=loadsvc_word(g_esi+32);
    g_edx=loadsvc_word(g_esi);
    LOADSVC_INVOKE(sp-4,body,FC_ENTRY(fc_guest_chunkbody),g_edx,g_ecx,0x74414354,g_eax);
    /* Registration includes the word immediately preceding the body. */
    player_sub(g_eax,4);
    g_eax-=4;
    LOADSVC_INVOKE(sp-4,dispatch,install,g_eax);
    LOADSVC_INVOKE(sp-4,release,FC_ENTRY(fc_guest_poolfree),g_esi);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_load_ring_effect(void) { unpack_definition(0x419a95,0x419aa1,0x419aaa,FC_ENTRY(fc_guest_ringdef)); }
void fc_guest_load_cloud_effect(void) { unpack_definition(0x42b885,0x42b891,0x42b89a,FC_ENTRY(fc_guest_clouddef)); }
void fc_guest_load_visual_effect(void) { unpack_definition(0x44a285,0x44a291,0x44a29a,FC_ENTRY(fc_guest_visualdef)); }
void fc_guest_load_strand_or_pieces_effect(void) { unpack_definition(0x438ef5,0x438f01,0x438f0a,FC_ENTRY(fc_guest_linkfragmentdef)); }

/* Items in a batch have an eight-byte header and a tag in the payload.
   The first tag changes the definition context for the rest of the batch.
   A bad tag stops immediately, leaving that context in place. */
enum DefinitionTag {
    RECORD_CONTEXT, RECORD_VISUAL_A, RECORD_LINK_FRAGMENT_A, RECORD_VISUAL_B,
    RECORD_LINK_FRAGMENT_B, RECORD_AGGREGATE, RECORD_RING, RECORD_VISUAL_C,
    RECORD_CLOUD, RECORD_READ, RECORD_ADVANCE, RECORD_REJECT
};

static void read_definitions(uint32_t frame,enum DefinitionTag step) {
    for (;;) {
        if (step==RECORD_READ) {
            g_edi=loadsvc_word(g_esi+4);
            g_esi+=8;
            g_eax=loadsvc_byte(g_esi+4)-0x56;
            player_sub(g_eax,8);
            step=RECORD_REJECT;
            if (g_eax<=8) {
                FC_SWITCH(0x42c0a4+4*g_eax);
                step=(enum DefinitionTag)g_eax;
            }
        }
        switch (step) {
        case RECORD_CONTEXT:
            g_eax=loadsvc_word(g_esi+20);
            loadsvc_store(PC_FX_BANK,g_eax);
            break;
        case RECORD_VISUAL_A:   LOADSVC_INVOKE(frame,0x42c07c,FC_ENTRY(fc_guest_visualdef),g_esi); break;
        case RECORD_LINK_FRAGMENT_A: LOADSVC_INVOKE(frame,0x42c074,FC_ENTRY(fc_guest_linkfragmentdef),g_esi); break;
        case RECORD_VISUAL_B:   LOADSVC_INVOKE(frame,0x42c06c,FC_ENTRY(fc_guest_visualdef),g_esi); break;
        case RECORD_LINK_FRAGMENT_B: LOADSVC_INVOKE(frame,0x42c05c,FC_ENTRY(fc_guest_linkfragmentdef),g_esi); break;
        case RECORD_AGGREGATE:  LOADSVC_INVOKE(frame,0x42c064,FC_ENTRY(fc_guest_aggregatebind),g_esi); break;
        case RECORD_RING:      LOADSVC_INVOKE(frame,0x42c054,FC_ENTRY(fc_guest_ringdef),g_esi); break;
        case RECORD_VISUAL_C:   LOADSVC_INVOKE(frame,0x42c04c,FC_ENTRY(fc_guest_visualdef),g_esi); break;
        case RECORD_CLOUD:     LOADSVC_INVOKE(frame,0x42c044,FC_ENTRY(fc_guest_clouddef),g_esi); break;
        case RECORD_ADVANCE:    break;
        default:
            g_eax=fc_frame_low8(g_eax,0);
            player_flags(FK_NARROW(FK_TEST,24),0,0,0);
            fc_frame_return(frame+16);
            return;
        }
        g_ebx-=g_edi;
        g_esi+=g_edi-8;
        player_test(g_ebx);
        if ((int32_t)g_ebx<=0) break;
        step=RECORD_READ;
    }
    loadsvc_store(PC_FX_BANK,g_ebp);
    g_eax=fc_frame_low8(g_eax,1);
    fc_frame_return(frame+16);
}

void fc_guest_batchrecords(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebx;
    g_ebx=MEM32(sp+8);
    MEM32(sp-8)=g_ebp;
    g_ebp=loadsvc_word(PC_FX_BANK);
    MEM32(sp-12)=g_esi;
    g_esi=MEM32(sp+4);
    MEM32(sp-16)=g_edi;
    loadsvc_store(PC_FX_BANK,0);
    read_definitions(sp-16,RECORD_READ);
}
void fc_guest_resume_batchrecords_0(void) { read_definitions(g_esp,RECORD_READ); }
void fc_guest_resume_batchrecords_1(void) { read_definitions(g_esp,RECORD_CONTEXT); }
void fc_guest_resume_batchrecords_2(void) { read_definitions(g_esp,RECORD_CLOUD); }
void fc_guest_resume_batchrecords_3(void) { read_definitions(g_esp,RECORD_VISUAL_C); }
void fc_guest_resume_batchrecords_4(void) { read_definitions(g_esp,RECORD_RING); }
void fc_guest_resume_batchrecords_5(void) { read_definitions(g_esp,RECORD_LINK_FRAGMENT_B); }
void fc_guest_resume_batchrecords_6(void) { read_definitions(g_esp,RECORD_AGGREGATE); }
void fc_guest_resume_batchrecords_7(void) { read_definitions(g_esp,RECORD_VISUAL_B); }
void fc_guest_resume_batchrecords_8(void) { read_definitions(g_esp,RECORD_LINK_FRAGMENT_A); }
void fc_guest_resume_batchrecords_9(void) { read_definitions(g_esp,RECORD_VISUAL_A); }
void fc_guest_resume_batchrecords_10(void) { read_definitions(g_esp+4,RECORD_ADVANCE); }
void fc_guest_resume_batchrecords_11(void) { read_definitions(g_esp,RECORD_ADVANCE); }
void fc_guest_resume_batchrecords_12(void) { read_definitions(g_esp,RECORD_REJECT); }

void fc_guest_loadbatch(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    g_eax=loadsvc_word(g_esi+32);
    g_ecx=loadsvc_word(g_esi);
    LOADSVC_INVOKE(sp-4,0x42bfec,FC_ENTRY(fc_guest_batchrecords),g_ecx,g_eax);
    LOADSVC_INVOKE(sp-4,0x42bff5,FC_ENTRY(fc_guest_poolfree),g_esi);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

static void store_definition_ticks(uint32_t address,int16_t units) {
    g_edx=(uint32_t)fc_definition_ticks(units);
    /* Keep the signed division adjustment and its final condition codes. */
    g_eax=units<0;
    player_add(g_edx-g_eax,g_eax);
    loadsvc_store16(address,g_edx);
}

void fc_guest_scale_fire_config(void) {
    uint32_t sp=g_esp;
    g_ecx=MEM32(sp+4);
    MEM32(sp-4)=g_esi;
    uint32_t speed=pc_shot_field(g_ecx,PC_SHOT_PREDICTION_RATE);
    uint32_t acceleration=pc_shot_field(g_ecx,PC_SHOT_ACCELERATION);
    uint32_t lifetime=pc_shot_field(g_ecx,PC_SHOT_MINE_LIFETIME);
    int16_t rate=(int16_t)loadsvc_half(speed);
    int16_t change=(int16_t)loadsvc_half(acceleration);
    loadsvc_store16(speed,fc_definition_speed(rate));
    if (change) loadsvc_store16(acceleration,fc_definition_acceleration(change));
    int16_t duration=(int16_t)loadsvc_half(lifetime);
    g_esi=MEM32(sp-4);
    store_definition_ticks(lifetime,duration);
    g_esp=sp+4;
}

/* Read both intervals before writing either one. Class 98 visits rest
   then shot. Class 99 visits interval then reload, in reverse byte order. */
static void scale_firing_intervals(uint32_t first,uint32_t second) {
    int16_t a=(int16_t)loadsvc_half(first);
    int16_t b=(int16_t)loadsvc_half(second);
    g_ecx=(uint32_t)(int32_t)b<<12;
    loadsvc_store16(first,fc_definition_ticks(a));
    store_definition_ticks(second,b);
}

void fc_guest_scale_weapon_variant(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    g_eax=g_esi+PC_SHOT_AMOUNT;
    LOADSVC_INVOKE(sp-4,0x458d39,FC_ENTRY(fc_guest_scale_fire_config),g_eax);
    scale_firing_intervals(g_esi+PC_VARIANT_INTERVAL,g_esi+PC_VARIANT_RELOAD);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

/* Both Cact kinds skip a 16-byte prefix in the tACT body. Each aRSL
   link is a tag and number. A zero number leaves an empty slot. */
enum {
    DEFINITION_PREFIX=16, DEFINITION_LINKS=4, DEFINITION_LINK_BYTES=8,
    TAG_TACT=0x74414354, TAG_ARSL=0x6152534c
};
enum DefinitionKind { ACTOR_FIRE_CONFIG, PLAYER_WEAPON };

static void definition_body(uint32_t frame,uint32_t site) {
    g_eax=loadsvc_word(g_ebp+28);
    g_ecx=loadsvc_word(g_ebp+32);
    g_edx=loadsvc_word(g_ebp);
    LOADSVC_INVOKE(frame,site,FC_ENTRY(fc_guest_chunkbody),g_edx,g_ecx,TAG_TACT,g_eax);
}

static void resolve_definition_links(uint32_t frame,uint32_t dest,enum DefinitionKind kind) {
    int player=kind==PLAYER_WEAPON;
    uint32_t number=loadsvc_word(g_ebp+28);
    uint32_t bytes=loadsvc_word(g_ebp+32);
    uint32_t start=loadsvc_word(g_ebp);
    if (player) { g_edx=number; g_eax=bytes; g_ecx=start; }
    else { g_ecx=number; g_edx=bytes; g_eax=start; }
    LOADSVC_INVOKE(frame,player?0x458ce5:0x44ec21,FC_ENTRY(fc_guest_chunkheader),start,bytes,TAG_ARSL,number);
    g_edi=dest;
    g_esi=g_eax+PC_CHUNK_HEADER_BYTES;
    for (g_ebx=DEFINITION_LINKS;g_ebx;--g_ebx) {
        g_eax=loadsvc_word(g_esi+4);
        player_test(g_eax);
        if (g_eax) {
            uint32_t key=loadsvc_word(g_esi);
            if (player) g_edx=key;
            else g_ecx=key;
            LOADSVC_INVOKE(frame,player?0x458d06:0x44ec3f,FC_ENTRY(fc_guest_descriptorfind),key,g_eax);
        }
        loadsvc_store(g_edi,g_eax);
        g_edi+=4;
        player_add(g_esi,DEFINITION_LINK_BYTES);
        g_esi+=DEFINITION_LINK_BYTES;
        player_flags(FK_DEC,g_ebx,1,g_flag_cf);
    }
}

/* Class 98 appends a row directly. Only the player loader below tests
   its capacity before copying a definition. */
void fc_guest_load_actor_fire_config(void) {
    uint32_t sp=g_esp;
    g_eax=loadsvc_word(PC_CADENCE_CONFIG_COUNT);
    fc_frame_save(sp);
    g_ebp=MEM32(sp+4);
    g_esi=g_eax;
    player_flags(FK_INC,g_eax,1,g_flag_cf);
    loadsvc_store(PC_CADENCE_CONFIG_COUNT,++g_eax);
    definition_body(sp-16,0x44eba6);
    g_ebx=pc_fire_config(g_esi);
    g_esi=g_eax+DEFINITION_PREFIX;
    g_ecx=PC_FIRE_DESCRIPTORS/4;
    g_edi=g_ebx;
    g_eax=g_ebx+PC_SHOT_AMOUNT;
    copy_definition();
    LOADSVC_INVOKE(sp-16,0x44ebcc,FC_ENTRY(fc_guest_scale_fire_config),g_eax);
    scale_firing_intervals(g_ebx+PC_FIRE_REST_TICKS,g_ebx+PC_FIRE_SHOT_TICKS);
    resolve_definition_links(sp-16,g_ebx+PC_FIRE_DESCRIPTORS,ACTOR_FIRE_CONFIG);
    LOADSVC_INVOKE(sp-16,0x44ec57,FC_ENTRY(fc_guest_poolfree),g_ebp);
    fc_frame_return(sp);
}

/* Player weapon definitions have two variants per menu ID. Actor
   cadence records above have a separate key, count and timing layout. */
void fc_guest_load_player_weapon(void) {
    uint32_t sp=g_esp,frame=sp-16;
    g_eax=loadsvc_word(PC_WEAPON_COUNT);
    MEM32(sp-4)=g_ebp;
    g_ebp=MEM32(sp+4);
    player_sub(g_eax,PC_WEAPON_LIMIT);
    if ((int32_t)g_eax<PC_WEAPON_LIMIT) {
        MEM32(sp-8)=g_edi;
        MEM32(sp-12)=g_esi;
        g_esi=g_eax;
        player_flags(FK_INC,g_eax,1,g_flag_cf);
        loadsvc_store(PC_WEAPON_COUNT,++g_eax);
        MEM32(frame)=g_ebx;
        definition_body(frame,0x458c8f);
        uint32_t stride=(PC_WEAPON_BYTES/4)*g_esi;
        g_ebx=4*stride;
        player_shift(g_ebx,(stride>>30)&1);
        g_esi=g_eax+DEFINITION_PREFIX;
        g_ecx=PC_WEAPON_DESCRIPTOR_A/4;
        g_edi=PC_WEAPON_TABLE+g_ebx;
        g_eax=pc_variant(g_edi,FC_AMMO_PRIMARY);
        copy_definition();
        LOADSVC_INVOKE(frame,0x458cbd,FC_ENTRY(fc_guest_scale_weapon_variant),g_eax);
        g_ecx=pc_variant(PC_WEAPON_TABLE+g_ebx,FC_AMMO_BOOST);
        LOADSVC_INVOKE(frame,0x458ccc,FC_ENTRY(fc_guest_scale_weapon_variant),g_ecx);
        resolve_definition_links(frame,PC_WEAPON_TABLE+g_ebx+PC_WEAPON_DESCRIPTOR_A,PLAYER_WEAPON);
        g_ebx=MEM32(frame);
        g_esi=MEM32(sp-12);
        g_edi=MEM32(sp-8);
    }
    LOADSVC_INVOKE(sp-4,0x458d21,FC_ENTRY(fc_guest_poolfree),g_ebp);
    g_ebp=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_resourceduplicate(void) {
    uint32_t sp=g_esp;
    g_eax=loadsvc_word(0x4a2c4c);
    g_ecx=MEM32(sp+4);
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    player_test(g_eax);
    /* A duplicate still walks the registry before releasing the incoming
       descriptor. Never unlink the original, even when both keys match. */
    if (g_eax) {
        g_edx=loadsvc_word(g_ecx+24);
        do {
            if (loadsvc_word(g_eax+24)==g_edx) {
                g_esi=loadsvc_word(g_eax+28);
                g_edi=loadsvc_word(g_ecx+28);
                player_sub(g_esi,g_edi);
                if (g_esi==g_edi) break;
            }
            g_eax=loadsvc_word(g_eax+12);
            player_test(g_eax);
        } while (g_eax);
    }
    LOADSVC_INVOKE(sp-8,0x44adf9,FC_ENTRY(fc_guest_poolfree),g_ecx);
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_loadsequence(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    LOADSVC_INVOKE(sp-4,0x436d56,FC_ENTRY(fc_guest_descriptorhas),g_esi);
    definition_status();
    if ((uint8_t)g_eax) {
        LOADSVC_INVOKE(sp-4,0x436d8b,FC_ENTRY(fc_guest_resourceduplicate),g_esi);
    } else {
        MEM32(sp-8)=g_esi;
        loadsvc_store(g_esi+8,0);
        loadsvc_call(0x436d6a,FC_ENTRY(fc_guest_descriptoradd),sp-12,1);
        g_eax=loadsvc_word(g_esi);
        g_ecx=loadsvc_word(g_eax+8);
        loadsvc_store(PC_SPRITE_TYPE_COUNT,g_ecx);
        g_edx=loadsvc_word(g_esi);
        player_add(g_edx,8);
        g_edx+=8;
        loadsvc_store(PC_SPRITE_BITMAPS,g_edx);
    }
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

static void resolve_graph_node(uint32_t frame) {
    /* This is an in-place conversion. Save X and Z in world units
       before replacing the file's Z, X, height fields with X, Y, Z. */
    uint32_t input=g_esi-PC_FILE_NODE_X;
    uint32_t point=frame+12;
    g_ecx=loadsvc_i16(input+PC_FILE_NODE_X)<<8;
    MEM32(point)=g_ecx;
    g_eax=loadsvc_i16(input+PC_FILE_NODE_Z)<<8;
    MEM32(point+8)=g_eax;
    g_edx=loadsvc_i16(input+PC_FILE_NODE_HEIGHT);
    g_eax=g_edx&15;
    if (g_eax==5) g_eax=g_edx<<4;
    else {
        if (g_eax==0) { g_eax=UINT32_MAX; player_test(g_eax); }
        else if (g_eax==1) { player_sub(1,1); g_eax=UINT32_MAX-1; }
        else { player_sub(g_eax,2); g_eax-=2; }
        g_ecx=point;
        LOADSVC_INVOKE(frame,0x44199f,FC_ENTRY(fc_guest_floorshift),g_ecx,g_eax);
        g_ecx=MEM32(point);
    }
    g_eax+=127;
    uint32_t node=g_esi-PC_FILE_NODE_X;
    g_esi+=PC_NODE_BYTES;
    g_ecx=(uint32_t)((int32_t)g_ecx>>8);
    g_eax=(uint32_t)((int32_t)g_eax>>8);
    loadsvc_store16(node+PC_NODE_X,g_ecx);
    loadsvc_store16(node+PC_NODE_Y,g_eax);
    g_edx=(uint32_t)((int32_t)MEM32(point+8)>>8);
    loadsvc_store16(node+PC_NODE_Z,g_edx);
    g_edx=fc_frame_low8(g_edx,loadsvc_byte(node+PC_NODE_TAIL)&g_ebx);
    player_flags(FK_NARROW(FK_TEST,24),g_edx<<24,g_edx<<24,0);
    loadsvc_store8(node+PC_NODE_TAIL,g_edx);
    player_flags(FK_DEC,g_edi,1,0);
    --g_edi;
}

void fc_guest_load_route_graph(void) {
    uint32_t sp=g_esp,frame=sp-24;
    player_sub(sp,12);
    MEM32(sp-16)=g_ebx;
    MEM32(sp-20)=g_esi;
    g_esi=MEM32(sp+4);
    MEM32(frame)=g_edi;
    LOADSVC_INVOKE(frame,0x44190b,FC_ENTRY(fc_guest_descriptorhas),g_esi);
    definition_status();
    if ((uint8_t)g_eax) {
        LOADSVC_INVOKE(frame,0x4419dd,FC_ENTRY(fc_guest_resourceduplicate),g_esi);
    } else {
        MEM32(frame-4)=g_esi;
        loadsvc_store(g_esi+8,0);
        loadsvc_call(0x441923,FC_ENTRY(fc_guest_descriptoradd),frame-8,1);
        g_eax=loadsvc_word(g_esi);
        g_ecx=loadsvc_word(PC_GRAPH_COUNT);
        g_eax+=PC_CHUNK_HEADER_BYTES;
        loadsvc_store(pc_route_graph_slot(g_ecx),g_eax);
        loadsvc_store(PC_GRAPH_COUNT,++g_ecx);
        g_ecx=loadsvc_i16(g_eax+PC_ROUTE_COUNT);
        if ((int32_t)g_ecx>0) {
            g_esi=pc_route_node(g_eax,0)+PC_FILE_NODE_X;
            g_edi=g_ecx;
            g_ebx=fc_frame_low8(g_ebx,0xf0);
            do { resolve_graph_node(frame); } while (g_edi);
        }
    }
    g_edi=MEM32(frame);
    g_esi=MEM32(sp-20);
    g_ebx=MEM32(sp-16);
    player_add(sp-12,12);
    g_esp=sp+4;
}

static void template_period(uint32_t frame) {
    g_ecx=0;
    loadsvc_store(g_esi+4,g_edi);
    loadsvc_store(g_esi+8,0);
    uint16_t period=(uint16_t)(5*loadsvc_half(g_edi+12));
    g_eax=fc_frame_low16(g_eax,period);
    loadsvc_store16(g_edi+22,0);
    loadsvc_store16(g_edi+12,period);
    if ((int16_t)period<0) {
        /* Negative periods start at the full delay without an RNG draw. */
        g_eax=0-g_eax;
        loadsvc_store16(g_edi+12,g_eax);
        loadsvc_store16(g_edi+20,g_eax);
    } else {
        player_flags(FK_NARROW(FK_CMP,16),g_eax<<16,0,0);
        loadsvc_call(0x44f059,FC_ENTRY(fc_guest_rng_draw_primary),frame-4,0);
        g_ecx=loadsvc_i16(g_edi+12);
        g_edx=g_ecx?g_eax%g_ecx:0;
        loadsvc_store16(g_edi+20,g_edx);
    }
    g_eax=g_esi+56;
    loadsvc_store(g_edi+24,g_eax);
    g_edx=loadsvc_word(g_esi+48);
    player_add(g_edx,g_eax);
    g_edx+=g_eax;
    loadsvc_store(g_edi+28,g_edx);
}
static void template_references(uint32_t frame) {
    g_eax=loadsvc_word(g_esi+28);
    g_ecx=loadsvc_word(g_esi+32);
    g_edx=loadsvc_word(g_esi);
    LOADSVC_INVOKE(frame,0x44f088,FC_ENTRY(fc_guest_chunkheader),g_edx,g_ecx,0x6152534c,g_eax);
    g_ecx=loadsvc_word(g_esi+32);
    g_edx=loadsvc_word(g_esi);
    g_ebx=g_eax;
    g_eax=loadsvc_word(g_esi+28);
    LOADSVC_INVOKE(frame,0x44f0a2,FC_ENTRY(fc_guest_chunkbody),g_edx,g_ecx,0x74414354,g_eax);
    g_eax-=4;
    g_ebp=g_ebx+8;
    loadsvc_store(g_edi+40,g_eax);
    loadsvc_store(g_edi+36,g_ebp);
    uint32_t length=loadsvc_word(g_ebx+4);
    MEM32(frame+20)=0;
    g_eax=(length-12)>>3;
    loadsvc_store(g_ebp,g_eax);
    if (!g_eax) return;
    g_ebx=g_ebp+8;
    do {
        g_eax=loadsvc_word(g_ebx);
        if (g_eax) {
            player_test(g_eax);
            MEM32(frame-4)=g_eax;
            g_eax=loadsvc_word(g_ebx-4);
            MEM32(frame-8)=g_eax;
            loadsvc_call(0x44f0da,FC_ENTRY(fc_guest_descriptorfind),frame-12,2);
            loadsvc_store(g_ebx,g_eax);
        }
        g_eax=MEM32(frame+20);
        g_ecx=loadsvc_word(g_ebp);
        ++g_eax;
        g_ebx+=8;
        MEM32(frame+20)=g_eax;
    } while (g_eax<g_ecx);
}

void fc_guest_loadtemplate(void) {
    uint32_t sp=g_esp,frame=sp-16;
    fc_frame_save(sp);
    g_esi=MEM32(sp+4);
    LOADSVC_INVOKE(frame,0x44eff9,FC_ENTRY(fc_guest_descriptoradd),g_esi);
    g_eax=loadsvc_word(0x4a2fbc);
    g_ecx=loadsvc_word(g_eax);
    loadsvc_store(g_eax+4*g_ecx+4,g_esi);
    g_eax=loadsvc_word(0x4a2fbc);
    g_edx=loadsvc_word(g_eax);
    player_flags(FK_INC,g_edx,1,g_flag_cf);
    loadsvc_store(g_eax,++g_edx);
    g_edx=loadsvc_word(g_esi+28);
    g_eax=loadsvc_word(g_esi+32);
    g_ecx=loadsvc_word(g_esi);
    LOADSVC_INVOKE(frame,0x44f026,FC_ENTRY(fc_guest_chunkheader),g_ecx,g_eax,0x74534143,g_edx);
    g_edi=g_eax;
    template_period(frame);
    template_references(frame);
    g_ecx=loadsvc_word(g_edi+40);
    player_test(0);
    g_edx=loadsvc_byte(g_ecx+4);
    LOADSVC_INVOKE(frame,0x44f100,FC_ENTRY(fc_guest_resolve_actor_method),g_edx);
    loadsvc_store(g_edi+32,g_eax);
    loadsvc_store(g_edi+44,g_esi);
    fc_frame_return(sp);
}

void fc_guest_clearareasample(void) {
    g_eax=MEM32(g_esp+4);
    g_ecx=0;
    player_test(0);
    loadsvc_store(g_eax+PC_ENDPOINT_DEADLINE,0);
    loadsvc_store16(g_eax+PC_ENDPOINT_ANGLE_Y,0);
    loadsvc_store16(g_eax+PC_ENDPOINT_ANGLE_X,0);
    loadsvc_store8(g_eax+PC_ENDPOINT_TURN,1);
    loadsvc_store8(g_eax+PC_ENDPOINT_FLAGS,0);
    loadsvc_store(g_eax+PC_ENDPOINT_DX,0);
    loadsvc_store(g_eax+PC_ENDPOINT_DY,0);
    loadsvc_store(g_eax+PC_ENDPOINT_DZ,65536);
    g_esp+=4;
}

static inline uint32_t area_handle(void) {
    return loadsvc_word(PC_PULSE_SLOTS+4*g_esi);
}

/* One render state per source, with twelve samples. A continuation
   enters here after the dome pointer and both colors are stored. */
static void bind_area_source(uint32_t frame) {
    g_eax=area_handle();
    loadsvc_store(g_eax+PC_PULSE_OWNER,g_edi);
    g_ecx=area_handle();
    g_edx=loadsvc_word(g_edi+PC_ACTOR_ID);
    loadsvc_store(g_ecx+PC_PULSE_OWNER_ID,g_edx);
    loadsvc_store16(area_handle()+PC_PULSE_FLAGS,g_ebx);
    loadsvc_store(area_handle()+PC_PULSE_DEADLINE,g_ebx);
    uint32_t radius=loadsvc_half(g_edi+PC_ACTOR_MODEL+PC_SHAPE_RADIUS);
    loadsvc_store16(area_handle()+PC_PULSE_GOAL,2*radius);
    g_edi=0;
    player_test(0);
    loadsvc_store16(area_handle()+PC_PULSE_RADIUS,g_ebx);
    loadsvc_store16(area_handle()+PC_PULSE_VELOCITY,g_ebx);
    loadsvc_store16(area_handle()+PC_PULSE_AMOUNT,g_ebx);
    loadsvc_store(area_handle()+PC_PULSE_NEXT_DRAIN,g_ebx);
    loadsvc_store(area_handle()+PC_PULSE_WEAPON_SLOT,g_ebp);
    g_eax=area_handle();
    loadsvc_store8(g_eax+PC_PULSE_FLASH_DRAWS,g_ebx);
    do {
        g_ecx=area_handle();
        g_edx=g_edi+g_ecx+PC_PULSE_ENDPOINTS;
        LOADSVC_INVOKE(frame,0x44c198,FC_ENTRY(fc_guest_clearareasample),g_edx);
        g_edi+=PC_ENDPOINT_BYTES;
        player_sub(g_edi,PC_PULSE_ENDPOINT_BYTES);
    } while ((int32_t)g_edi<PC_PULSE_ENDPOINT_BYTES);
    g_eax=area_handle();
    fc_frame_return(frame+16);
}

void fc_guest_reservearea(void) {
    uint32_t sp=g_esp,frame=sp-16;
    fc_frame_save(sp);
    g_ebx=g_esi=0;
    g_eax=PC_PULSE_SLOTS;
    while (loadsvc_word(g_eax)) {
        g_eax+=4;
        if (++g_esi==PC_PULSE_SLOT_COUNT) {
            g_eax=0;
            player_test(0);
            fc_frame_return(sp);
            return;
        }
    }
    player_sub(0,0);
    LOADSVC_INVOKE(frame,0x44bf9a,FC_ENTRY(fc_guest_poolalloc),PC_PULSE_BYTES,2);
    g_edi=MEM32(sp+4);
    g_ebp=MEM32(sp+8);
    loadsvc_store(PC_PULSE_SLOTS+g_esi*4,g_eax);
    unsigned type=loadsvc_byte(g_edi+PC_ACTOR_CLASS);
    int player=type==FC_CLASS_PLAYER,alternate=0;
    if (player) {
        g_eax=loadsvc_word(g_edi+PC_ACTOR_PLAYER);
        MEM32(frame-4)=9;
        MEM32(frame-8)=256;
        uint32_t ammo=loadsvc_half(pc_ammo(g_eax,g_ebp,FC_AMMO_BOOST));
        player_flags(FK_NARROW(FK_CMP,16),ammo<<16,0,0);
        alternate=fc_ready_bank((int16_t)ammo);
        loadsvc_call(alternate?0x44bfd2:0x44c03b,FC_ENTRY(fc_guest_areameshcreate),frame-12,2);
    } else {
        fc_frame_cmp8(type,FC_CLASS_PLAYER);
        LOADSVC_INVOKE(frame,0x44c0a7,FC_ENTRY(fc_guest_areameshcreate),512,13);
    }
    loadsvc_store(area_handle()+PC_PULSE_DOME,g_eax);
    FcAreaPalette colors=fc_area_palette(player,alternate);
    for (unsigned i=0;i<3;i++) loadsvc_store8(area_handle()+PC_PULSE_FLASH_COLOR+i,colors.boost[i]);
    for (unsigned i=0;i<3;i++) loadsvc_store8(area_handle()+PC_PULSE_COLOR+i,colors.base[i]);
    bind_area_source(frame);
}

void fc_guest_resume_reservearea_0(void) { bind_area_source(g_esp); }

enum LoadAmmoStep { AMMO_OPTIONS=FC_AMMO_LIMIT+1, AMMO_FETCH };

static void setup_ammo(uint32_t frame,unsigned step) {
    for (;;) {
        if (step==AMMO_FETCH) {
            g_edx=fc_frame_low8(g_edx,loadsvc_byte(pc_weapon_id(g_edi,g_esi)));
            LOADSVC_INVOKE(frame,0x458da6,FC_ENTRY(fc_guest_firelookup),g_edx);
            g_ebx=MEM32(frame+24);
            g_ecx=loadsvc_i16(pc_variant(g_eax,FC_AMMO_PRIMARY)+PC_VARIANT_START);
            g_ebx=loadsvc_word(g_ebx+PC_ACTOR_PLAYER);
            g_edx=loadsvc_i16(pc_variant(g_eax,FC_AMMO_BOOST)+PC_VARIANT_START);
            uint32_t side=loadsvc_byte(g_ebx+PC_PLAYER_INDEX);
            g_ebx=loadsvc_word(PC_SESSION);
            g_ebx=loadsvc_word(pc_weapon_option(g_ebx,side));
            step=AMMO_OPTIONS;
        }
        if (step==AMMO_OPTIONS) {
            step=FC_AMMO_NORMAL;
            if (g_ebx<=3) {
                FC_SWITCH(0x458e78+4*g_ebx);
                step=g_ebx;
            }
        }
        g_ecx=fc_supply_scale(g_ecx,step).scaled;
        g_edx=fc_supply_scale(g_edx,step).scaled;
        loadsvc_store16(g_ebp-PC_AMMO_BANK_BYTES,g_ecx);
        loadsvc_store16(g_ebp,g_edx);
        g_ecx=fc_frame_low8(g_ecx,loadsvc_byte(pc_variant(g_eax,FC_AMMO_PRIMARY)+PC_VARIANT_BURST));
        g_edx=MEM32(frame+16);
        g_ebx=0;
        loadsvc_store8(pc_weapon_burst(g_edi,g_esi),g_ecx);
        loadsvc_store(g_edx,0);
        g_ecx=fc_frame_low8(g_ecx,loadsvc_byte(pc_variant(g_eax,FC_AMMO_PRIMARY)+PC_VARIANT_FLAGS));
        if (g_ecx&4) loadsvc_store8(g_edi+PC_WEAPON_LATCH,0);
        uint32_t kind=loadsvc_byte(pc_variant(g_eax,FC_AMMO_PRIMARY)+PC_VARIANT_KIND);
        if (kind==13) {
            player_flags(FK_NARROW(FK_CMP,24),kind<<24,13u<<24,0);
            g_eax=MEM32(frame+24);
            LOADSVC_INVOKE(frame,0x458e3f,FC_ENTRY(fc_guest_reservearea),g_eax,g_esi);
        }
        g_ecx=MEM32(frame+16)+4;
        ++g_esi;
        g_ebp+=2;
        player_sub(g_esi,FC_WEAPON_SLOTS);
        MEM32(frame+16)=g_ecx;
        if ((int32_t)g_esi>=FC_WEAPON_SLOTS) break;
        step=AMMO_FETCH;
    }
    loadsvc_store(g_edi+PC_WEAPON_PENDING,g_ebx);
    /* A fresh loadout resets all three fields, unlike a lost lock. */
    loadsvc_store(g_edi+PC_PLAYER_TARGET,g_ebx);
    loadsvc_store(g_edi+PC_PLAYER_EXCLUDE,g_ebx);
    loadsvc_store(g_edi+PC_PLAYER_TARGET_ID,UINT32_MAX);
    g_ecx=MEM32(frame+16);
    fc_frame_return(frame+16);
    g_esp+=4;
}
void fc_guest_loadammo(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ecx;
    g_eax=MEM32(sp+4);
    fc_frame_save(sp-4);
    g_edi=loadsvc_word(g_eax+PC_ACTOR_PLAYER);
    g_esi=0;
    player_test(0);
    g_ecx=pc_weapon_cooldown(g_edi,0);
    g_ebp=pc_ammo(g_edi,0,FC_AMMO_BOOST);
    MEM32(sp-4)=g_ecx;
    setup_ammo(sp-20,AMMO_FETCH);
}
void fc_guest_resume_loadammo_0(void) { setup_ammo(g_esp,AMMO_FETCH); }
void fc_guest_resume_loadammo_1(void) { setup_ammo(g_esp,AMMO_OPTIONS); }
void fc_guest_resume_loadammo_2(void) { setup_ammo(g_esp,FC_AMMO_QUARTER); }
void fc_guest_resume_loadammo_3(void) { setup_ammo(g_esp,FC_AMMO_HALF); }
void fc_guest_resume_loadammo_4(void) { setup_ammo(g_esp,FC_AMMO_LIMIT); }
void fc_guest_resume_loadammo_5(void) { setup_ammo(g_esp,FC_AMMO_NORMAL); }

/* Cobj scratch belongs to the loader. setmodeltables installs four
   persistent bank pointers. The remaining slots retain addresses in
   the current payload. Only four optional pointers reset on entry. */
static const uint32_t cobj_slot[]={
    [FC_COBJ_SHADE]=0x4a0564, [FC_COBJ_LINKS]=0x4a0568,
    [FC_COBJ_BOXES]=0x4a056c, [FC_COBJ_MATERIALS]=0x4a0570,
    [FC_COBJ_VERTICES]=0x4a0574, [FC_COBJ_PALETTE]=0x4a0584,
    [FC_COBJ_CLIPS]=0x4a0588, [FC_COBJ_REFERENCES]=0x4a058c,
    [FC_COBJ_HIERARCHY]=0x4a0590, [FC_COBJ_RADII]=0x4a0594,
    [FC_COBJ_POSE_CHANNELS]=0x4a0598, [FC_COBJ_NORMALS]=0x4a059c,
    [FC_COBJ_MATERIAL_CHANNELS]=0x4a05a0, [FC_COBJ_HEADER]=0x4a05a4
};
enum {
    PC_COBJ_MATERIAL_BYTES=0x4a0578,
    PC_COBJ_PALETTE_HEAD=0x4a057c, PC_COBJ_CHANNEL_HEAD=0x4a0580
};

static const FcModelStorage model_storage={loadsvc_read,loadsvc_write};

static void save_model_chunk(void) {
    uint32_t chunk=g_ecx;
    uint32_t tag=g_eax=loadsvc_word(chunk);
    uint32_t span=g_ebx=loadsvc_word(chunk+FC_COBJ_SPAN);
    uint32_t index=g_edi=loadsvc_word(chunk+FC_COBJ_INDEX);
    g_edx=chunk+FC_COBJ_INDEX;
    g_esi=chunk+FC_COBJ_BODY;
    FcModelChunk part=fc_model_chunk(tag);
    if (part.section==FC_COBJ_UNKNOWN) return;

    uint32_t slot=cobj_slot[part.section],retained=chunk+part.offset;
    if (fc_model_geometry(part.section)) {
        g_edx=loadsvc_word(slot);
        loadsvc_store(g_edx+4*index,retained);
    } else if (part.section==FC_COBJ_REFERENCES) {
        g_eax=loadsvc_word(slot);
        loadsvc_store(g_eax+4*index,retained);
    } else {
        /* DmnA reuses the index word as a clip count. LTD3 also saves
           the payload byte length for the later material walk. */
        if (part.section==FC_COBJ_CLIPS)
            loadsvc_store(retained,(span-FC_COBJ_BODY)/FC_COBJ_CLIP_BYTES);
        loadsvc_store(slot,retained);
        if (part.section==FC_COBJ_MATERIALS)
            loadsvc_store(PC_COBJ_MATERIAL_BYTES,span-FC_COBJ_BODY);
    }
}

static void locate_chunks(uint32_t frame,int read_first) {
    for (;;) {
        if (read_first) save_model_chunk();
        g_edx=MEM32(frame+24);
        FcModelAdvance step=fc_model_advance(g_ebp,g_ecx,g_ebx,g_edx);
        g_ecx=step.next;
        g_eax=step.consumed;
        player_sub(g_eax,g_edx);
        if (!step.more) break;
        read_first=1;
    }
    g_ebx=MEM32(frame);
    g_esi=MEM32(frame+4);
    g_edi=MEM32(frame+8);
    g_ebp=MEM32(frame+12);
    g_esp=frame+20;
}
void fc_guest_modellocate(void) {
    uint32_t sp=g_esp;
    g_edx=MEM32(sp+8);
    MEM32(sp-4)=g_ebp;
    g_ebp=MEM32(sp+4);
    g_eax=0;
    player_sub(g_edx,0);
    loadsvc_store(cobj_slot[FC_COBJ_CLIPS],0);
    loadsvc_store(cobj_slot[FC_COBJ_SHADE],0);
    loadsvc_store(cobj_slot[FC_COBJ_MATERIAL_CHANNELS],0);
    loadsvc_store(cobj_slot[FC_COBJ_PALETTE],0);
    g_ecx=g_ebp;
    if (!g_edx) {
        g_ebp=MEM32(sp-4);
        g_esp=sp+4;
        return;
    }
    MEM32(sp-8)=g_edi;
    MEM32(sp-12)=g_esi;
    MEM32(sp-16)=g_ebx;
    locate_chunks(sp-16,1);
}
/* At the indexed-store continuation the bank, index and body are
   already captured. Both later entries must skip the chunk read. */
void fc_guest_resume_modellocate_0(void) { locate_chunks(g_esp,1); }
void fc_guest_resume_modellocate_1(void) {
    loadsvc_store(g_edx+4*g_edi,g_esi);
    locate_chunks(g_esp,0);
}
void fc_guest_resume_modellocate_2(void) { locate_chunks(g_esp,0); }

void fc_guest_modelkind(void) {
    uint32_t sp=g_esp;
    uint32_t table=g_eax=MEM32(sp+4);
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    g_ecx=loadsvc_word(table);
    FcModelChunk target=fc_model_chunk(g_ecx);
    if (fc_model_geometry(target.section)) {
        FcModelTable result=fc_model_bind_table(&model_storage,table,cobj_slot[target.section]);
        g_ecx=result.cursor;
        g_edx=result.bound;
    }
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    g_eax=0;
    player_test(0);
    g_esp=sp+4;
}

enum {
    PC_COBJ_DATA=0, PC_COBJ_DESCRIPTOR_STATE=8, /* on the incoming descriptor */
    PC_COBJ_ID=28, PC_COBJ_BYTES=32
};
void fc_guest_loadmodel(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ecx;
    MEM32(sp-8)=g_esi;
    g_esi=MEM32(sp+4);
    MEM32(sp-12)=g_esi;
    MEM32(sp-4)=0;
    loadsvc_call(0x419b0f,FC_ENTRY(fc_guest_descriptorhas),sp-16,1);
    definition_status();
    if ((uint8_t)g_eax) {
        /* The registry already owns this type and ID. Release the
           incoming descriptor without decoding or replacing the first. */
        LOADSVC_INVOKE(sp-8,0x419b4d,FC_ENTRY(fc_guest_resourceduplicate),g_esi);
    } else {
        uint32_t id=g_eax=loadsvc_word(g_esi+PC_COBJ_ID);
        uint32_t bytes=g_ecx=loadsvc_word(g_esi+PC_COBJ_BYTES);
        uint32_t data=g_edx=loadsvc_word(g_esi+PC_COBJ_DATA);
        g_eax=sp-4;
        LOADSVC_INVOKE(sp-8,0x419b2b,FC_ENTRY(fc_guest_modeldecode),g_eax,data,bytes,id);
        /* Publish the interior header in the original allocation. */
        g_ecx=MEM32(sp-4);
        loadsvc_store(g_esi+PC_COBJ_DATA,g_ecx);
        loadsvc_store(g_esi+PC_COBJ_DESCRIPTOR_STATE,0);
        LOADSVC_INVOKE(sp-8,0x419b41,FC_ENTRY(fc_guest_descriptoradd),g_esi);
    }
    g_esi=MEM32(sp-8);
    g_ecx=MEM32(sp-4);
    g_esp=sp+4;
}

/* LAD3 joins the palette animation list. Complete the link to the
   primitive data before exposing this node to the animation pass. */
static void finish_model(uint32_t frame) {
    uint32_t model=g_esi;
    uint32_t animation=g_eax=loadsvc_word(cobj_slot[FC_COBJ_PALETTE]);
    if (animation) {
        g_ecx=loadsvc_word(model+PC_MODEL_LINKS)+4;
        loadsvc_store(animation+4,g_ecx);
        g_edx=fc_model_prepend(&model_storage,PC_COBJ_PALETTE_HEAD,animation);
    }
    uint32_t flags=loadsvc_word(model+PC_MODEL_FEATURES);
    fc_frame_test32(flags,PC_MODEL_ARTICULATED);
    if (flags&PC_MODEL_ARTICULATED) {
        g_eax=loadsvc_word(cobj_slot[FC_COBJ_HIERARCHY]);
        loadsvc_store(model+PC_MODEL_HIERARCHY,g_eax);
        g_ecx=loadsvc_word(cobj_slot[FC_COBJ_POSE_CHANNELS]);
        loadsvc_store(model+PC_MODEL_POSE_CHANNELS,g_ecx);
    }
    g_edx=loadsvc_word(cobj_slot[FC_COBJ_CLIPS]);
    g_ecx=MEM32(frame+20);
    loadsvc_store(model+PC_MODEL_CLIPS,g_edx);
    g_eax=loadsvc_word(cobj_slot[FC_COBJ_SHADE]);
    loadsvc_store(model+PC_MODEL_SHADE,g_eax);
    loadsvc_store(g_ecx,model);
    fc_frame_return(frame+16);
}

static void bind_material_channels(uint32_t frame) {
    /* EBX is zero on ordinary entry. A continuation supplies the live
       sentinel and initial index. Keep this list distinct from LAD3. */
    uint32_t channels=g_edi=loadsvc_word(cobj_slot[FC_COBJ_MATERIAL_CHANNELS]);
    uint32_t features=g_ebp=loadsvc_word(g_esi+PC_MODEL_FEATURES);
    int present=channels!=g_ebx;
    loadsvc_store(g_esi+PC_MODEL_MATERIAL_CHANNELS,channels);
    if (present) g_ecx=channels+FC_COBJ_BODY;
    loadsvc_store(g_esi+PC_MODEL_FEATURES,pc_model_channel_flags(features,present));
    if (!present) return;

    g_eax=fc_model_prepend(&model_storage,PC_COBJ_CHANNEL_HEAD,channels);
    uint32_t count=g_eax=loadsvc_word(channels+FC_COBJ_INDEX);
    uint32_t index=g_ebx,record=g_ecx;
    MEM32(frame+32)=index;
    /* The initial signed count fixes the first frame address. Reread
       the stack index and live count after every in-place binding. */
    uint32_t frames=g_ebp=record+FC_COBJ_CHANNEL_BYTES*count;
    while (fc_model_more_channels(index,count)) {
        fc_model_bind_channel(&model_storage,record,frames,g_esi+PC_MODEL_MATERIALS);
        index=g_eax=MEM32(frame+32);
        count=g_edx=loadsvc_word(channels+FC_COBJ_INDEX);
        g_eax=++index;
        record+=FC_COBJ_CHANNEL_BYTES;
        g_ecx=record;
        MEM32(frame+32)=index;
    }
}

enum MaterialCursor { MATERIAL_READ, MATERIAL_SHORT, MATERIAL_TEXTURE, MATERIAL_NEXT };
static void bind_materials(uint32_t frame,enum MaterialCursor step) {
    for (;;) {
        if (step==MATERIAL_READ) {
            g_edx=loadsvc_byte(g_eax);
            unsigned bytes=fc_model_material_bytes((uint8_t)g_edx);
            /* The PC leaves the cursor fixed on an unsupported tag.
               MATERIAL_NEXT is also the initial empty-range check. */
            if (bytes) {
                FC_SWITCH(0x419d34+4*g_edx);
                step=bytes==FC_COBJ_SHORT?MATERIAL_SHORT:MATERIAL_TEXTURE;
            }
        }
        if (step==MATERIAL_SHORT) g_eax+=FC_COBJ_SHORT;
        if (step==MATERIAL_TEXTURE) {
            uint32_t index=loadsvc_word(g_eax+FC_COBJ_SHEET);
            g_edx=loadsvc_word(fc_draw_sheet_slot(index));
            uint8_t tag=fc_model_install_sheet(&model_storage,g_eax,g_edx,(uint8_t)g_ebx);
            g_edx=fc_frame_low8(g_edx,tag);
            g_eax+=FC_COBJ_TEXTURE;
        }
        if (g_eax>=g_ecx) break;
        step=MATERIAL_READ;
    }
    bind_material_channels(frame);
    finish_model(frame);
}

/* The model points to the count word. modelkind receives the preceding
   kind word. The saved argument precedes the field store even on alias. */
static void bind_model_table(uint32_t frame,uint32_t offset,uint32_t index,uint32_t site) {
    g_ecx=loadsvc_word(cobj_slot[FC_COBJ_REFERENCES]);
    g_eax=loadsvc_word(g_ecx+4*index);
    MEM32(frame-4)=g_eax;
    g_edx=g_eax+4;
    loadsvc_store(g_esi+offset,g_edx);
    loadsvc_call(site,FC_ENTRY(fc_guest_modelkind),frame-8,1);
}

void fc_guest_modeldecode(void) {
    uint32_t sp=g_esp,frame=sp-16;
    g_eax=MEM32(sp+16);
    g_ecx=MEM32(sp+12);
    g_edx=MEM32(sp+8);
    fc_frame_save(sp);
    LOADSVC_INVOKE(frame,0x419b73,FC_ENTRY(fc_guest_modellocate),g_edx,g_ecx,g_eax);
    g_esi=loadsvc_word(cobj_slot[FC_COBJ_HEADER]);
    g_ecx=loadsvc_word(cobj_slot[FC_COBJ_BOXES]);
    loadsvc_store(g_esi+PC_MODEL_BOXES,g_ecx);
    g_edx=pc_model_box_stride(loadsvc_word(g_esi+PC_MODEL_FEATURES));
    player_shift(g_edx,0);
    loadsvc_store(g_ecx+PC_BOX_STRIDE,g_edx);

    /* Capture the normal index before publishing materials and links.
       Vertices and radii see changes from each preceding table call. */
    g_ecx=loadsvc_word(cobj_slot[FC_COBJ_MATERIALS]);
    g_eax=loadsvc_word(g_esi+PC_MODEL_NORMALS);
    loadsvc_store(g_esi+PC_MODEL_MATERIALS,g_ecx);
    g_edx=loadsvc_word(cobj_slot[FC_COBJ_LINKS]);
    loadsvc_store(g_esi+PC_MODEL_LINKS,g_edx);
    bind_model_table(frame,PC_MODEL_NORMALS,g_eax,0x419bc3);
    g_eax=loadsvc_word(g_esi+PC_MODEL_VERTICES);
    bind_model_table(frame,PC_MODEL_VERTICES,g_eax,0x419bde);
    g_eax=loadsvc_word(g_esi+PC_MODEL_RADII);
    bind_model_table(frame,PC_MODEL_RADII,g_eax,0x419bf9);

    g_eax=loadsvc_word(g_esi+PC_MODEL_MATERIALS);
    g_edi=loadsvc_word(PC_COBJ_MATERIAL_BYTES);
    g_ecx=g_eax+g_edi;
    g_ebx=0;
    bind_materials(frame,MATERIAL_NEXT);
}
void fc_guest_resume_modeldecode_0(void) { bind_materials(g_esp,MATERIAL_READ); }
void fc_guest_resume_modeldecode_1(void) { bind_materials(g_esp,MATERIAL_SHORT); }
void fc_guest_resume_modeldecode_2(void) { bind_materials(g_esp,MATERIAL_TEXTURE); }
void fc_guest_resume_modeldecode_3(void) { bind_materials(g_esp,MATERIAL_NEXT); }
void fc_guest_resume_modeldecode_4(void) { finish_model(g_esp); }
