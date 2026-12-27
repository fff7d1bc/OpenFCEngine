/* PC transport for the effect lists and actor attachments. */
#include "native_genservice.h"
#include "gameplay/weapons/native_projectile.h"
#include "native_glow_rules.h"
#include "native_cloud.h"
#include "rewrite_cloud_layout.h"
#include "rendering/rewrite_draw_layout.h"
#include "rewrite_effect_layout.h"
#include "gameplay/combat/rewrite_impact_layout.h"
#include "gameplay/combat/rewrite_health_frame.h"
#include "native_effectsvc.h"
#include "native_ribbon.h"
#include "rewrite_ribbon_layout.h"
#include "rendering/view/rewrite_view_layout.h"
#include "math/native_vector.h"
#include "rewrite_genservice_frame.h"
#ifndef FC_CLASSIFIER
#define FC_CLASSIFIER(address) ((void)0)
#endif
#ifdef FC_DESKTOP_PLAYER
#include "rendering/opengl/wide.h"
#include "rendering/opengl/local_lights.h"
#endif

static inline void generator_notify(uint32_t f,uint32_t site,uint32_t target,
                                    uint32_t method,uint32_t self,uint32_t data,uint32_t extra) {
    MEM32(f-4)=extra;
    MEM32(f-8)=data;
    MEM32(f-12)=self;
    MEM32(f-16)=method;
    genservice_callback(site,target,f-20,4);
}

/* Link at the front. The unknown-family arm uses the original argument
   as the bucket index. Keep this unusual behavior for imported data. */
static void generator_publish(uint32_t bucket,int clear) {
    g_eax=bucket;
    if (clear) player_test(0);
    uint32_t head=pc_fx_bucket(bucket);
    g_edx=genservice_word(head);
    genservice_store(g_ecx+PC_FX_NEXT,g_edx);
    genservice_store(head,g_ecx);
    g_esp+=4;
}
void fc_guest_effectlink(void) {
    g_ecx=MEM32(g_esp+4);
    uint32_t source=genservice_word(g_ecx+PC_FX_DEFINITION);
    genservice_store(g_ecx+PC_FX_NEXT,0);
    g_edx=genservice_byte(source+PC_FX_DEF_KIND);
    uint32_t n=g_edx-FC_EFFECT_RIBBON;
    player_sub(n,FC_EFFECT_LAST_SLOT);
    if (n<=FC_EFFECT_LAST_SLOT) FC_SWITCH(0x42d8e4+n*4);
    uint32_t slot=fc_generator_bucket(g_edx,MEM32(g_esp+4));
    generator_publish(slot,g_edx==FC_EFFECT_SPRITE);
}
void fc_guest_resume_effectlink_0(void) { generator_publish(FC_BUCKET_SPRITE,1); }
void fc_guest_resume_effectlink_1(void) { generator_publish(FC_BUCKET_GLOW,0); }
void fc_guest_resume_effectlink_2(void) { generator_publish(FC_BUCKET_RING,0); }
void fc_guest_resume_effectlink_3(void) { generator_publish(FC_BUCKET_CLOUD,0); }
void fc_guest_resume_effectlink_4(void) { generator_publish(FC_BUCKET_PIECES,0); }
void fc_guest_resume_effectlink_5(void) { generator_publish(FC_BUCKET_RIBBON,0); }
void fc_guest_resume_effectlink_6(void) { generator_publish(FC_BUCKET_STRAND,0); }
void fc_guest_resume_effectlink_7(void) { generator_publish(MEM32(g_esp+4),0); }

void fc_guest_attachnotify(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    player_test(g_esi);
    if (g_esi) {
        MEM32(sp-8)=g_edi;
        g_edi=MEM32(sp+8);
        do {
            g_eax=genservice_word(g_esi+PC_FX_ATTACHMENT);
            if (g_eax) {
                g_eax=genservice_word(g_eax+PC_FX_LINK_HANDLER);
                player_test(g_eax);
                if (g_eax) generator_notify(sp-8,0x42dd72,g_eax+4,1,g_esi,g_edi,0);
            }
            g_esi=genservice_word(g_esi);
            player_test(g_esi);
        } while (g_esi);
        g_edi=MEM32(sp-8);
    }
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

/* EBP is the address of this bucket's head. Remember the next owner
   before its age callback. The live link after the call is the one
   to publish when removing it, even if the two pointers differ. */
static void generator_age_bucket(uint32_t sp) {
    uint32_t f=sp-16;
    g_esi=genservice_word(g_ebp);
    g_ebx=0;
    player_test(g_esi);
    while (g_esi) {
        g_eax=MEM32(sp+4);
        g_edi=genservice_word(g_esi+PC_FX_NEXT);
        GENSERVICE_INVOKE(f,0x42d6fc,FC_ENTRY(fc_guest_effectperiod),g_esi,g_eax);
        if ((uint8_t)g_eax) {
            player_test(g_ebx);
            if (g_ebx) {
                g_ecx=genservice_word(g_esi+PC_FX_NEXT);
                genservice_store(g_ebx+PC_FX_NEXT,g_ecx);
            } else {
                g_edx=genservice_word(g_esi+PC_FX_NEXT);
                genservice_store(g_ebp,g_edx);
            }
            MEM32(f-4)=0;
            MEM32(f-8)=0;
            MEM32(f-12)=g_esi;
            MEM32(f-16)=FC_FX_METHOD_RELEASE;
            genservice_store(g_esi+PC_FX_NEXT,0);
            genservice_callback(0x42d724,g_esi+PC_FX_METHOD,f-20,4);
        } else g_ebx=g_esi;
        g_esi=g_edi;
        player_test(g_edi);
    }
}

/* Linking overwrites the owner's next pointer. Save it first so that
   the next publication still follows the pending list. */
static void generator_link_pending(uint32_t f) {
    g_eax=genservice_word(PC_FX_NEWEST);
    player_test(g_eax);
    while (g_eax) {
        g_esi=genservice_word(g_eax+PC_FX_NEXT);
        GENSERVICE_INVOKE(f,0x42d7eb,FC_ENTRY(fc_guest_effectlink),g_eax);
        g_eax=g_esi;
        player_test(g_esi);
        genservice_store(PC_FX_NEWEST,g_eax);
    }
}

void fc_guest_effecttick(void) {
    uint32_t sp=g_esp,f=sp-16;
    fc_frame_save(sp);
    g_edi=MEM32(sp+4);
    GENSERVICE_INVOKE(f,0x42d6d9,FC_ENTRY(fc_guest_areatick),g_edi);
    genservice_call(0x42d6e1,FC_ENTRY(fc_guest_attachmenttick),f-4,0);

    g_ebp=PC_FX_ACTIVE;
    do {
        generator_age_bucket(sp);
        g_edi=MEM32(sp+4);
        g_ebp+=4;
    } while (g_ebp<PC_FX_ACTIVE_END);
    player_sub(g_ebp,PC_FX_ACTIVE_END);

    /* Age every list before advancing any geometry. Some updates replace
       a list head. Read it again for cleanup and attachment callbacks. */
    GENSERVICE_INVOKE(f,0x42d744,FC_ENTRY(fc_guest_strandtick),g_edi);
    GENSERVICE_INVOKE(f,0x42d74d,FC_ENTRY(fc_guest_boltupdate),g_edi);
    g_eax=genservice_word(pc_fx_bucket(FC_BUCKET_RING));
    GENSERVICE_INVOKE(f,0x42d75c,FC_ENTRY(fc_guest_ringstep),g_eax,g_edi);
    g_ecx=genservice_word(pc_fx_bucket(FC_BUCKET_CLOUD));
    GENSERVICE_INVOKE(f,0x42d76c,FC_ENTRY(fc_guest_streakadvance),g_ecx,g_edi);
    g_edx=genservice_word(pc_fx_bucket(FC_BUCKET_SPRITE));
    GENSERVICE_INVOKE(f,0x42d77c,FC_ENTRY(fc_guest_spriteupdate),g_edx,g_edi);
    g_eax=genservice_word(pc_fx_bucket(FC_BUCKET_PIECES));
    GENSERVICE_INVOKE(f,0x42d78b,FC_ENTRY(fc_guest_fragupdate),g_eax,g_edi);
    g_ecx=genservice_word(pc_fx_bucket(FC_BUCKET_PIECES));
    GENSERVICE_INVOKE(f,0x42d79a,FC_ENTRY(fc_guest_fragcleanup),g_ecx);
    g_edx=genservice_word(pc_fx_bucket(FC_BUCKET_GLOW));
    GENSERVICE_INVOKE(f,0x42d7aa,FC_ENTRY(fc_guest_glow_update),g_edx,g_edi);
    g_eax=genservice_word(pc_fx_bucket(FC_BUCKET_RIBBON));
    GENSERVICE_INVOKE(f,0x42d7b9,FC_ENTRY(fc_guest_ribbonstep),g_eax,g_edi);
    g_ecx=genservice_word(pc_fx_bucket(FC_BUCKET_RIBBON));
    GENSERVICE_INVOKE(f,0x42d7c9,FC_ENTRY(fc_guest_attachnotify),g_ecx,g_edi);
    g_eax=genservice_word(PC_FX_PROXIMITY);
    player_test(g_eax);
    if (g_eax) genservice_call(0x42d7da,FC_ENTRY(fc_guest_effectnear),f-4,0);
    generator_link_pending(f);
    fc_frame_return(sp);
}

void fc_guest_boltclear(void) {
    GENSERVICE_INVOKE(g_esp,0x43c115,FC_ENTRY(fc_guest_recordrelease),0x4a2aa0);
    g_esp+=4;
}

static void generator_retire_list(uint32_t f,uint32_t site) {
    player_test(g_eax);
    while (g_eax) {
        g_esi=genservice_word(g_eax+PC_FX_NEXT);
        generator_notify(f,site,g_eax+PC_FX_METHOD,FC_FX_METHOD_RELEASE,g_eax,0,0);
        g_eax=g_esi;
        player_test(g_esi);
    }
}
static void generator_drop_page(uint32_t f,uint32_t first,uint32_t site,int counted) {
    g_esi=first;
    if (counted) g_edi=FC_GENERATOR_PAGE;
    do {
        g_eax=genservice_word(g_esi);
        player_test(g_eax);
        if (g_eax) GENSERVICE_INVOKE(f,site,FC_ENTRY(fc_guest_poolfree),g_eax);
        genservice_store(g_esi,0);
        g_esi+=4;
        if (counted) --g_edi;
    } while (g_esi!=first+4*FC_GENERATOR_PAGE);
}
void fc_guest_effectrelease(void) {
    uint32_t sp=g_esp,f=sp-16;
    fc_frame_save(sp);
    /* Finish every chain before zeroing the seven heads. A handler
       can still see the other buckets during its last callback. */
    g_edi=PC_FX_ACTIVE;
    do {
        g_eax=genservice_word(g_edi);
        generator_retire_list(f,0x42e008);
        g_edi+=4;
    } while (g_edi!=PC_FX_ACTIVE_END);
    g_eax=g_ecx=0;
    for (unsigned i=0;i<FC_GENERATOR_HEADS;++i) genservice_store(pc_fx_bucket(i),0);
    g_eax=genservice_word(PC_FX_NEWEST);
    generator_retire_list(f,0x42e03f);
    genservice_store(PC_FX_NEWEST,0);

    g_ebp=0;
    g_ebx=PC_FX_DEFINITIONS;
    do {
        g_eax=MEM32(sp+4);
        if (g_eax==2 || g_eax==g_ebp) generator_drop_page(f,g_ebx,0x42e077,1);
        g_ebx+=4*FC_GENERATOR_PAGE;
        ++g_ebp;
    } while (g_ebx<PC_FX_MODES);
    generator_drop_page(f,PC_FX_AGGREGATES,0x42e0a6,0);
    g_esi=genservice_word(PC_FX_PROXIMITY);
    player_test(g_esi);
    while (g_esi) {
        g_eax=genservice_word(g_esi+PC_FX_REQUEST_OVERRIDES);
        g_edi=genservice_word(g_esi+PC_FX_REQUEST_NEXT);
        player_test(g_eax);
        if (g_eax) GENSERVICE_INVOKE(f,0x42e0d3,FC_ENTRY(fc_guest_poolfree),g_eax);
        GENSERVICE_INVOKE(f,0x42e0dc,FC_ENTRY(fc_guest_poolfree),g_esi);
        g_esi=g_edi;
        player_test(g_edi);
    }
    genservice_store(PC_FX_PROXIMITY,0);
    genservice_call(0x42e0f4,FC_ENTRY(fc_guest_attachmentclear),f-4,0);
    genservice_call(0x42e0f9,FC_ENTRY(fc_guest_boltclear),f-4,0);
    genservice_call(0x42e0fe,FC_ENTRY(fc_guest_areapoolclear),f-4,0);
    fc_frame_return(sp);
}

void fc_guest_boltupdate(void) {
    uint32_t sp=g_esp,f=sp-16;
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    g_esi=genservice_word(0x4a2aa4);
    g_ebx=0;
    player_test(g_esi);
    if (g_esi) {
        MEM32(sp-12)=g_edi;
        MEM32(sp-16)=g_ebp;
        g_ebp=MEM32(sp+4);
        do {
            g_edi=genservice_word(g_esi);
            GENSERVICE_INVOKE(f,0x43c2a8,FC_ENTRY(fc_guest_linefade),g_esi,g_ebp);
            fc_frame_cmp8(g_eax,1);
            if ((uint8_t)g_eax==1) g_ebx=g_esi;
            else GENSERVICE_INVOKE(f,0x43c2bb,FC_ENTRY(fc_guest_recordreturn),0x4a2aa0,g_ebx,g_esi);
            g_esi=g_edi;
            player_test(g_edi);
        } while (g_esi);
        g_ebp=MEM32(sp-16);
        g_edi=MEM32(sp-12);
    }
    g_esi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_boltpass(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=genservice_word(0x4a2aa4);
    player_test(g_esi);
    if (g_esi) {
        MEM32(sp-8)=g_edi;
        g_edi=MEM32(sp+4);
        do {
            GENSERVICE_INVOKE(sp-8,0x43c392,FC_ENTRY(fc_guest_linedraw),g_esi,g_edi);
            g_esi=genservice_word(g_esi);
            player_test(g_esi);
        } while (g_esi);
        g_edi=MEM32(sp-8);
    }
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

/* Establish one camera-space origin shared by the independent passes.
   The original uses the tracked actor when available. */
static void generator_draw_passes(uint32_t f) {
    g_eax=f;
    GENSERVICE_INVOKE(f,0x42ddcc,FC_ENTRY(fc_guest_strandpass),g_eax);
    g_ecx=f;
    GENSERVICE_INVOKE(f,0x42ddd9,FC_ENTRY(fc_guest_boltpass),g_ecx);
    g_edx=f;
    GENSERVICE_INVOKE(f,0x42dde6,FC_ENTRY(fc_guest_areadraw),g_edx);
    g_eax=f;
    GENSERVICE_INVOKE(f,0x42ddf3,FC_ENTRY(fc_guest_modelpass),g_eax);
    g_edx=genservice_word(pc_fx_bucket(FC_BUCKET_PIECES));
    g_ecx=f;
    GENSERVICE_INVOKE(f,0x42de07,FC_ENTRY(fc_guest_fragdraw),g_edx,g_ecx);
    g_ecx=genservice_word(pc_fx_bucket(FC_BUCKET_RING));
    g_eax=f;
    GENSERVICE_INVOKE(f,0x42de1b,FC_ENTRY(fc_guest_queueeffect),g_ecx,g_eax);
    g_eax=genservice_word(pc_fx_bucket(FC_BUCKET_CLOUD));
    g_edx=f;
    GENSERVICE_INVOKE(f,0x42de2e,FC_ENTRY(fc_guest_streakpass),g_eax,g_edx);
    g_edx=genservice_word(pc_fx_bucket(FC_BUCKET_GLOW));
    g_ecx=f;
    GENSERVICE_INVOKE(f,0x42de42,FC_ENTRY(fc_guest_glowpass),g_edx,g_ecx);
    g_ecx=genservice_word(pc_fx_bucket(FC_BUCKET_RIBBON));
    g_eax=f;
    GENSERVICE_INVOKE(f,0x42de56,FC_ENTRY(fc_guest_ribbonmesh),g_ecx,g_eax);
    player_add(f,12);
    g_esp=f+16;
}
static void generator_origin(uint32_t f) {
    player_test(g_eax);
    if (g_eax) {
        player_add(g_eax,80);
        g_eax+=80;
        g_ecx=genservice_word(g_eax);
        MEM32(f)=g_ecx;
        g_edx=genservice_word(g_eax+4);
        MEM32(f+4)=g_edx;
        g_eax=genservice_word(g_eax+8);
        MEM32(f+8)=g_eax;
    } else {
        g_edx=MEM32(f+16);
        g_ecx=f;
        GENSERVICE_INVOKE(f,0x42ddbf,FC_ENTRY(fc_guest_effectcenter),g_edx,g_ecx);
    }
    generator_draw_passes(f);
}
void fc_guest_effectrender(void) {
    g_eax=genservice_word(0x511c08);
    generator_origin(g_esp-12);
}
void fc_guest_resume_effectrender_0(void) { generator_origin(g_esp); }
void fc_guest_resume_effectrender_1(void) { generator_draw_passes(g_esp); }

static void generator_draw_visible(uint32_t f) {
    uint32_t model=g_eax;
    uint32_t x=genservice_word(model+40),dx=genservice_word(g_edi);
    MEM32(f+16)=x-dx;
    uint32_t y=genservice_word(model+44),dy=genservice_word(g_edi+4);
    uint32_t dz=genservice_word(g_edi+8);
    MEM32(f+20)=y-dy;
    uint32_t z=genservice_word(model+48);
    g_ecx=f+16;
    g_edx=y-dy;
    g_eax=z-dz;
    player_sub(z,dz);
    MEM32(f+24)=g_eax;
    GENSERVICE_INVOKE(f,0x42decf,FC_ENTRY(fc_guest_length),g_ecx);
    g_edx=genservice_word(g_esi+52);
    g_eax-=genservice_word(g_edx+64);
    if ((int32_t)g_eax>=0x20000) return;

    /* Some entries override the draw state. Re-read the pair after the
       draw because the child may have changed the effect. */
    g_eax=fc_frame_low8(g_eax,genservice_byte(g_esi+64));
    if (!(uint8_t)g_eax) g_ecx=fc_frame_low8(g_ecx,genservice_byte(g_esi+65));
    if ((uint8_t)g_eax || (uint8_t)g_ecx) {
        player_flags(FK_TEST,g_eax,255,0);
        g_eax&=255;
        g_ecx=genservice_byte(g_esi+65);
        GENSERVICE_INVOKE(f,0x42defe,FC_ENTRY(fc_guest_uvpair),g_eax,g_ecx);
    }
    g_ecx=genservice_word(g_esi+52);
    player_test(0);
    g_edx=genservice_byte(g_esi+66);
    g_eax=f+12;
    GENSERVICE_INVOKE(f,0x42df15,FC_ENTRY(fc_guest_admitmodel),g_ecx,g_eax,g_edx);
    g_eax=fc_frame_low8(g_eax,genservice_byte(g_esi+64));
    if (!(uint8_t)g_eax) g_eax=fc_frame_low8(g_eax,genservice_byte(g_esi+65));
    if ((uint8_t)g_eax) {
        fc_frame_test8(g_eax,g_eax);
        GENSERVICE_INVOKE(f,0x42df2f,FC_ENTRY(fc_guest_uvpair),0,0);
    }
    g_eax=genservice_word(g_esi+52);
    uint32_t flags=genservice_byte(g_eax+74);
    if (flags&16) {
        fc_frame_test8(flags,g_ebx);
        GENSERVICE_INVOKE(f,0x42df40,FC_ENTRY(fc_guest_castshade),g_eax);
    }
}
void fc_guest_modelpass(void) {
    uint32_t sp=g_esp,f=sp-28;
    MEM32(sp-20)=g_esi;
    g_esi=genservice_word(0x4a13e4);
    MEM32(f+12)=0;
    if (g_esi) {
        MEM32(sp-24)=g_edi;
        g_edi=MEM32(sp+4);
        MEM32(sp-28)=g_ebx;
        g_ebx=fc_frame_low8(g_ebx,16);
        do {
            g_eax=genservice_word(g_esi+52);
            if (g_eax && (genservice_byte(g_esi+57)&2)) generator_draw_visible(f);
            g_esi=genservice_word(g_esi);
        } while (g_esi);
        g_ebx=MEM32(sp-28);
        g_edi=MEM32(sp-24);
    }
    g_esi=MEM32(sp-20);
    player_add(sp-16,16);
    g_esp=sp+4;
}

void fc_guest_bandlookup(void) {
    uint32_t sp=g_esp;
    g_eax=genservice_word(pc_impact_aggregate(MEM32(sp+4)));
    enum FcInjuryColumn column=g_eax?fc_injury_column(MEM32(sp+12)):FC_INJURY_SKIP;
    if (column==FC_INJURY_SKIP) {
        if (g_eax) g_ecx=0;
        g_eax=fc_frame_low8(g_eax,0);
        fc_frame_test8(0,0);
    } else {
        uint32_t channel=MEM32(sp+8);
        player_flags(FK_TEST,channel,255,0);
        if (column==FC_INJURY_HIGH) {
            g_ecx=0;
            g_edx=(uint8_t)channel;
        } else g_ecx=(uint8_t)channel;
        uint32_t id=genservice_byte(g_eax+pc_impact_channel(channel)+column);
        g_eax=fc_frame_low8(g_eax,id);
    }
    g_esp=sp+4;
}

#include "rewrite_effect_cancel.h"

void fc_guest_cancelactor(void) {
    static const PcEffectCancel by_actor={
        FC_FX_CANCEL_BY_ACTOR,genservice_word,genservice_byte,
        genservice_store,genservice_store8,genservice_call,
        .stop=0x42bce0,.free_head=0x42bd32,.free_after=0x42bd1b
    };
    uint32_t sp=g_esp,f=sp-20;
    MEM32(f+PC_CANCEL_PREVIOUS)=g_ecx;
    MEM32(sp-8)=g_ebx;
    MEM32(sp-12)=g_ebp;
    g_ebp=MEM32(sp+4);
    MEM32(sp-16)=g_esi;
    MEM32(sp-20)=g_edi;
    pc_cancel_effects(&by_actor,f);
    fc_frame_restore(sp-4);
    g_ecx=MEM32(f+PC_CANCEL_PREVIOUS);
    g_esp=sp+4;
}

/* The actor argument becomes the shifting mask. The mask argument then
   holds the ID. Both the channel and ID overwrite only their low byte. */
enum { INJURY_HAD_ID=15, INJURY_CHANNEL=16, INJURY_MASK=24, INJURY_ID=28 };

static void injury_channel(void *context,enum FcImpactPass pass) {
    uint32_t f=*(const uint32_t *)context;
    int fallback=pass==FC_IMPACT_RETRY_ZERO;
    uint32_t channel=0;
    if (!fallback) {
        fc_frame_test8(MEM8(f+INJURY_MASK),1);
        channel=g_eax=MEM32(f+INJURY_CHANNEL);
    }
    uint32_t selector=genservice_byte(g_esi+PC_IMPACT_SELECTOR);
    if (fallback) g_eax=fc_frame_low8(g_eax,selector);
    else g_ecx=fc_frame_low8(g_ecx,selector);
    GENSERVICE_INVOKE(f,fallback?0x42bbfb:0x42bbab,FC_ENTRY(fc_guest_bandlookup),
                      fallback?g_eax:g_ecx,channel,g_edi);
    MEM8(f+INJURY_ID)=(uint8_t)g_eax;
    fc_frame_test8(g_eax,g_eax);
    if (!(uint8_t)g_eax) return;

    /* The fifth argument stays on the stack during bank selection.
       A nonzero ID counts even if the request then returns zero. */
    MEM32(f-4)=0;
    GENSERVICE_INVOKE(f-4,fallback?0x42bc0e:0x42bbbe,FC_ENTRY(fc_guest_matches_player_impact),g_esi);
    uint32_t id=MEM32(f+INJURY_ID);
    if (fallback) g_ecx=id;
    else g_edx=id;
    MEM32(f-8)=g_eax;
    MEM32(f-12)=0;
    MEM32(f-16)=id;
    MEM32(f-20)=g_esi;
    genservice_call(fallback?0x42bc1f:0x42bbcf,FC_ENTRY(fc_guest_effectrequest),f-24,5);
    if (!fallback) MEM8(f+INJURY_HAD_ID)=1;
}

static FcImpactCursor injury_advance(void *context) {
    uint32_t f=*(const uint32_t *)context;
    uint16_t remaining=MEM16(f+INJURY_MASK)>>1;
    MEM16(f+INJURY_MASK)=remaining;
    g_ebx=fc_frame_low8(g_ebx,g_ebx+1);
    MEM8(f+INJURY_CHANNEL)=(uint8_t)g_ebx;
    return (FcImpactCursor){remaining,(uint8_t)g_ebx};
}

static int injury_had_id(void *context) {
    uint32_t f=*(const uint32_t *)context;
    g_eax=fc_frame_low8(g_eax,MEM8(f+INJURY_HAD_ID));
    fc_frame_test8(g_eax,g_eax);
    return (uint8_t)g_eax!=0;
}

void fc_guest_healthpublish(void) {
    uint32_t sp=g_esp,f=sp-20;
    MEM32(sp-12)=g_esi;
    g_esi=MEM32(sp+4);
    MEM32(sp-16)=g_edi;
    MEM8(f+INJURY_HAD_ID)=0;
    player_sub(sp,8);

    /* Cancel even on recovery. Sample health only after cancellation. */
    GENSERVICE_INVOKE(sp-16,0x42bb5f,FC_ENTRY(fc_guest_cancelactor),g_esi);
    int32_t maximum=(int32_t)genservice_i16(g_esi+PC_ACTOR_MAX_HEALTH);
    int32_t health=(int32_t)genservice_i16(g_esi+PC_ACTOR_HEALTH);
    enum FcHealthBand band;
    band=pc_health_band(sp-16,health,maximum);
    /* A clear return exposes all three values. A lookup inherits the
       high bytes of the signed health when setting the selector. */
    g_eax=band;
    g_ecx=health;
    if (band==FC_HEALTH_BAND_CLEAR) g_edx=band;
    else {
        const FcImpactChannels channels={&f,injury_channel,injury_advance,injury_had_id};
        g_edi=band;
        g_edx=MEM32(sp+8); /* original mask */
        MEM32(f)=g_ebx;
        g_ebx=fc_frame_low8(g_ebx,0);
        genservice_store8(PC_FX_INJURY_PUBLISH,1);
        MEM32(f+INJURY_MASK)=g_edx;
        MEM8(f+INJURY_CHANNEL)=0;
        fc_impact_channels((uint16_t)g_edx,&channels);
        genservice_store8(PC_FX_INJURY_PUBLISH,0);
        g_ebx=MEM32(f);
    }
    g_edi=MEM32(sp-16);
    g_esi=MEM32(sp-12);
    player_add(sp-8,8);
    g_esp=sp+4;
}

static void generator_ribbon_velocity(uint32_t f) {
    g_eax=genservice_word(g_edi+PC_FX_ATTACHMENT);
    if (g_eax) {
        g_eax=genservice_word(g_eax+PC_FX_LINK_HANDLER);
        player_test(g_eax);
        if (g_eax) generator_notify(f,0x449c1d,g_eax+4,4,g_edi,g_ecx,1);
    }
    if (!g_eax) g_eax=g_edi+PC_RIBBON_FLOW;
    uint32_t flags=genservice_byte(g_edi+PC_FX_POLICY_HIGH);
    fc_frame_test8(flags,1);
    g_ebp=g_esi+PC_LEAF_VELOCITY;
    MEM32(f-4)=1;
    MEM32(f-8)=g_ebp;
    MEM32(f-12)=g_eax;
    if (flags&1) MEM32(f-16)=g_eax=g_edi+PC_FX_POSE;
    else MEM32(f-16)=g_ecx=MEM32(f+28);
    genservice_call(0x449c45,FC_ENTRY(fc_guest_model_vector),f-20,4);
    uint32_t strength=genservice_half(g_edi+PC_RIBBON_JITTER);
    fc_frame_cmp16(strength,0);
    if (!strength) return;
    /* Each axis consumes a separate random word and reads the signed
       amplitude after the draw. Keep the low sixteen bits of the sum. */
    static const uint32_t sites[]={0x449c57,0x449c70,0x449c89};
    for (unsigned i=0;i<3;i++) {
        genservice_call(sites[i],FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);
        uint32_t amount=genservice_i16(g_edi+PC_RIBBON_JITTER);
        if (i==1) g_ecx=amount;
        else g_edx=amount;
        g_eax=fc_ribbon_jitter(g_eax,(int16_t)amount);
        uint32_t at=g_ebp+2*i;
        uint32_t old=genservice_half(at);
        player_flags(FK_NARROW(FK_ADD,16),old<<16,g_eax<<16,old+(uint16_t)g_eax>65535);
        genservice_store16(at,old+g_eax);
    }
}

void fc_guest_ribbonbirth(void) {
    uint32_t sp=g_esp,f=sp-12;
    g_ecx=MEM32(sp+12);
    MEM32(sp-4)=g_ebp;
    MEM32(sp-8)=g_esi;
    g_esi=MEM32(sp+8);
    MEM32(sp-12)=g_edi;
    g_edi=MEM32(sp+4);
    genservice_store16(g_esi+PC_LEAF_FLAGS,0);
    for (unsigned i=0;i<3;++i) {
        g_edx=genservice_word(g_ecx+4*i);
        genservice_store(g_esi+PC_LEAF_X+4*i,g_edx);
    }
    g_eax=fc_frame_low16(g_esi+PC_LEAF_X,genservice_half(g_edi+PC_FX_WIDTH));
    genservice_store16(g_esi+PC_LEAF_RADIUS,g_eax);
    genservice_store8(g_esi+PC_LEAF_STAGE,0);
    g_edx=fc_frame_low8(g_edx,genservice_byte(g_edi+PC_RIBBON_RED));
    genservice_store8(g_esi+PC_LEAF_RED,g_edx);
    g_eax=fc_frame_low8(g_eax,genservice_byte(g_edi+PC_RIBBON_GREEN));
    genservice_store8(g_esi+PC_LEAF_GREEN,g_eax);
    g_edx=fc_frame_low8(g_edx,genservice_byte(g_edi+PC_RIBBON_BLUE));
    genservice_store8(g_esi+PC_LEAF_BLUE,g_edx);
    genservice_store8(g_esi+PC_LEAF_LIFE,0);
    /* Only the animated texture path initializes the leaf's frame clock. */
    g_eax=fc_frame_low8(g_eax,genservice_byte(g_edi+PC_RIBBON_TEXTURE));
    if ((int8_t)g_eax<0) {
        g_eax=FC_RIBBON_INTERVAL;
        genservice_store8(g_esi+PC_LEAF_FRAME_COUNT,FC_RIBBON_FRAME_COUNT);
        genservice_store8(g_esi+PC_LEAF_FIRST_FRAME,FC_RIBBON_FIRST_FRAME);
        genservice_store16(g_esi+PC_LEAF_INTERVAL,FC_RIBBON_INTERVAL);
        genservice_store8(g_esi+PC_LEAF_FRAME,FC_RIBBON_FIRST_FRAME);
        genservice_store16(g_esi+PC_LEAF_TIMER,FC_RIBBON_INTERVAL);
    }
    if (genservice_byte(g_edi+PC_RIBBON_FLAGS_HIGH)&(FC_RIBBON_MOVING>>8))
        generator_ribbon_velocity(f);
    /* A velocity callback may have changed the sprite choice. */
    uint32_t mode=genservice_byte(g_edi+PC_RIBBON_FLAGS);
    fc_frame_test8(mode,FC_RIBBON_SPRITES);
    if (mode&FC_RIBBON_SPRITES) GENSERVICE_INVOKE(f,0x449cac,FC_ENTRY(fc_guest_ribbonspawn),g_esi);
    g_edi=MEM32(sp-12);
    g_esi=MEM32(sp-8);
    g_ebp=MEM32(sp-4);
    g_esp=sp+4;
}

static void generator_contact(uint32_t f,uint32_t site,uint32_t actor,uint32_t amount) {
    /* Byte seven is padding, left exactly as the previous caller had it. */
    MEM32(f+16)=0;
    MEM16(f+20)=(uint16_t)amount;
    MEM8(f+22)=8;
    MEM32(f+24)=0;
    generator_notify(f,site,actor+4,14,actor,f+16,0);
}

static void generator_link_contact(uint32_t f,int second) {
    g_eax=genservice_word(g_esi+(second?8:4));
    if (!g_eax || !genservice_word(g_eax+4) || !(genservice_byte(g_eax+24)&4)) return;
    g_ecx=genservice_word(g_eax+4);
    uint32_t type=genservice_byte(g_ecx+22);
    g_ecx=fc_frame_low8(g_ecx,type);
    fc_frame_cmp8(type,type==2||type==15?type:7);
    uint32_t amount=1000;
    if (type!=2 && type!=15 && type!=7) {
        if (second) g_edx=fc_frame_low16(g_edx,genservice_half(g_esi+36));
        amount=g_edx;
    }
    g_eax=genservice_word(g_eax+4);
    if (second) g_ecx=f+16;
    else g_edx=f+16;
    generator_contact(f,second?0x43d8ed:0x43d896,g_eax,amount);
}

static void generator_snap_ends(uint32_t f) {
    g_edx=genservice_word(g_edi);
    g_eax=genservice_word(g_esi+4);
    GENSERVICE_INVOKE(f,0x43d90b,FC_ENTRY(fc_guest_lineends),g_esi,g_eax,g_edx,0);
    fc_frame_cmp16(g_eax,65535);
    if ((uint16_t)g_eax!=65535) {
        uint32_t amount=genservice_half(g_esi+36);
        g_edx=(uint32_t)(int16_t)g_eax;
        g_ecx=f+16;
        g_eax=genservice_word(0x511fd0+g_edx*4);
        generator_contact(f,0x43d941,g_eax,amount);
    }
    g_edx=3*genservice_i16(g_edi+8);
    uint32_t base=genservice_word(g_edi);
    g_ecx=genservice_word(g_esi+8);
    g_eax=base+4*g_edx;
    GENSERVICE_INVOKE(f,0x43d95a,FC_ENTRY(fc_guest_lineends),g_esi,g_ecx,g_eax,base);
    fc_frame_cmp16(g_eax,65535);
    if ((uint16_t)g_eax!=65535) {
        g_edx=fc_frame_low16(g_edx,genservice_half(g_esi+36));
        g_ecx=f+16;
        g_eax=genservice_word(0x511fd0+4*(uint32_t)(int16_t)g_eax);
        generator_contact(f,0x43d990,g_eax,g_edx);
    }
}

static void generator_plan_strand(uint32_t f,FcGeneratorTables *tables) {
    uint32_t amplitude=genservice_i16(g_esi+22);
    uint32_t segments=genservice_i16(g_edi+8);
    MEM32(f+32)=fc_shift_signed(amplitude,7);
    uint32_t base=genservice_word(g_edi),end=base+12*segments;
    g_ebx=genservice_word(base);
    uint32_t x=genservice_word(end);
    MEM32(f+72)=x-g_ebx;
    uint32_t y=genservice_word(end+4);
    MEM32(f+76)=y-genservice_word(base+4);
    uint32_t z=genservice_word(end+8);
    g_edx=genservice_word(base+8);
    g_eax=base;
    g_ecx=z-g_edx;
    player_sub(z,g_edx);
    g_edx=f+72;
    MEM32(f+80)=g_ecx;
    GENSERVICE_INVOKE(f,0x43d9d3,FC_ENTRY(fc_guest_guidance),g_edx);
    segments=genservice_i16(g_edi+8);
    uint32_t direction[3];
    for (unsigned j=0;j<3;j++) {
        direction[j]=MEM32(f+72+4*j);
        tables->walk[0][0][j]=MEM32(f+88+4*j);
    }
    fc_generator_tables(tables,direction,g_eax,(int32_t)segments,(int32_t)amplitude);
    MEM32(f+28)=fc_shift_signed(tables->transverse[1],4);
    MEM32(f+36)=fc_shift_signed(tables->transverse[2],4);
    /* Publish the initial vector, then advance one vector at a time.
       The PC accesses the remaining entries through indirect pointers. */
    for (unsigned t=0;t<3;t++) {
        uint32_t first=f+(t==0?148:t==1?88:184);
        const uint32_t (*steps)[3]=t?tables->walk[t-1]:tables->along;
        uint32_t count=t?5:3;
        for (unsigned j=0;j<3;j++) MEM32(first+4*j)=steps[0][j];
        for (unsigned n=1;n<count;n++) for (unsigned j=0;j<3;j++) {
            uint32_t dst=first+12*n+4*j;
            uint32_t previous=genservice_word(dst-12);
            genservice_store(dst,previous+(steps[1][j]-steps[0][j]));
        }
    }
}

static uint32_t generator_pick(uint32_t f,uint32_t site,uint32_t range) {
    genservice_call(site,FC_ENTRY(fc_guest_rng_draw_secondary),f-4,0);
    player_test(0);
    g_ecx=range;
    g_edx=g_eax%range;
    g_eax/=range;
    return g_edx;
}

static void generator_strand_points(uint32_t f,const FcGeneratorTables *tables) {
    uint32_t points=genservice_word(g_edi);
    g_esi=0;
    g_ebp=4096;
    MEM32(f+32)=g_ebp;
    MEM32(f+40)=1;
    MEM32(f+44)=genservice_word(points);
    uint32_t y=genservice_word(points+4);
    g_ecx=genservice_i16(g_edi+8);
    MEM32(f+48)=y;
    MEM32(f+52)=genservice_word(points+8);
    for (unsigned j=0;j<3;j++) MEM32(f+16+4*j)=MEM32(f+60+4*j)=0;
    int32_t count=(int32_t)g_ecx;
    g_eax=count?(uint32_t)(4096/count):0;
    g_edx=count?(uint32_t)(4096%count):0;
    MEM32(f+84)=g_eax;
    player_sub(g_ecx,1);
    if (count<=1) return;
    g_ebx=12;
    MEM32(f+28)=6;
    do {
        g_esi=generator_pick(f,0x43dca3,5);
        unsigned right=generator_pick(f,0x43dcb3,5);
        MEM32(f+36)=right;
        unsigned forward=generator_pick(f,0x43dcc5,3);
        MEM32(f+56)=forward;
        MEM32(f+36)=12*forward;
        uint32_t jitter[3];
        for (unsigned j=0;j<3;++j) {
            uint32_t first=f+16+4*j,second=f+60+4*j;
            MEM32(first)+=tables->walk[0][g_esi][j];
            MEM32(second)+=tables->walk[1][right][j];
            jitter[j]=fc_generator_jitter(MEM32(first),MEM32(second),g_ebp);
        }
        /* Keep the two passes separate. All three initial components
           are published before the first transverse adjustment. */
        for (unsigned j=0;j<3;++j) {
            uint32_t dst=genservice_word(g_edi)+g_ebx+4*j;
            genservice_store(dst,MEM32(f+44+4*j)+tables->along[forward][j]);
        }
        for (unsigned j=0;j<3;++j) {
            uint32_t dst=genservice_word(g_edi)+g_ebx+4*j;
            genservice_store(dst,genservice_word(dst)+jitter[j]);
        }
        for (unsigned j=0;j<3;++j) MEM32(f+44+4*j)+=tables->along[1][j];
        g_ebp-=MEM32(f+84);
        MEM32(f+32)=g_ebp;
        g_esi=jitter[2];
        uint32_t source=MEM32(f+248);
        uint32_t motion=genservice_i16(source+20);
        if (motion) {
            MEM32(f+56)=motion;
            for (unsigned j=0;j<3;++j) {
                uint32_t dest=genservice_word(g_edi+4)+MEM32(f+28)+2*j;
                uint32_t speed=fc_generator_speed(jitter[j],motion);
                genservice_store16(dest,speed);
                if (j==2) g_esi=speed;
            }
        }
        g_eax=MEM32(f+40)+1;
        g_ebx+=12;
        g_ecx=genservice_i16(g_edi+8);
        g_edx=MEM32(f+28)+6;
        player_sub(g_eax,g_ecx);
        MEM32(f+40)=g_eax;
        MEM32(f+28)=g_edx;
    } while ((int32_t)g_eax<(int32_t)g_ecx);
}

void fc_guest_strandadvance(void) {
    uint32_t sp=g_esp,f=sp-244;
    fc_frame_save(sp-228);
    g_esi=MEM32(sp+4);
    g_edi=MEM32(sp+8);
    g_ebp=0;
    genservice_store8(g_edi+12,genservice_byte(g_esi+26));
    g_ecx=fc_frame_low8(g_ecx,genservice_byte(g_esi+27));
    genservice_store8(g_edi+13,g_ecx);
    genservice_store8(g_edi+14,genservice_byte(g_esi+28));
    g_edx=fc_frame_low16(g_edx,genservice_half(g_esi+36));
    g_ebx=fc_frame_low8(g_ebx,8);
    if ((int16_t)g_edx>0) {
        generator_link_contact(f,0);
        generator_link_contact(f,1);
    }
    uint32_t refresh=MEM8(sp+12);
    if (refresh) {
        fc_frame_test8(refresh,refresh);
        generator_snap_ends(f);
    }
    FcGeneratorTables tables;
    generator_plan_strand(f,&tables);
    generator_strand_points(f,&tables);
    fc_frame_return(sp-228);
    player_add(sp-228,228);
    g_esp=sp+4;
}

static void generator_glow_action(uint32_t f,enum FcGlowAction action) {
    switch (action) {
    case FC_GLOW_START:
        g_edx=fc_frame_low16(g_edx,genservice_half(g_esi+26));
        fc_frame_test8(g_edx,4);
        if (!(g_edx&4)) goto reset;
        g_eax=genservice_word(g_esi+28);
        player_test(g_eax);
        g_ecx=g_eax?genservice_word(g_eax+52):0;
        /* fall through */
    case FC_GLOW_RESUME_TRANSFORM:
        g_edi=g_esi+52;
        MEM32(f-4)=g_edi;
        MEM32(f-8)=g_eax;
        g_eax=fc_frame_low8(g_eax,genservice_byte(g_esi+14));
        MEM32(f-12)=1;
        MEM32(f-16)=g_eax;
        MEM32(f-20)=g_edx;
        MEM32(f-24)=g_ecx;
        genservice_call(0x43cfde,FC_ENTRY(fc_guest_effectanchor),f-28,6);
        g_ecx=g_esi+148;
        GENSERVICE_INVOKE(f,0x43cff1,FC_ENTRY(fc_guest_model_vector),g_eax,g_ecx,g_ecx,1);
    reset:
        GENSERVICE_INVOKE(f,0x43cffa,FC_ENTRY(fc_guest_glow_initialize),g_esi);
        g_eax=1;
        break;
    case FC_GLOW_RELEASE:
        GENSERVICE_INVOKE(f,0x43d00d,FC_ENTRY(fc_guest_poolfree),g_esi);
        /* fall through */
    case FC_GLOW_IGNORE:
        g_eax=0;
        player_test(0);
        break;
    case FC_GLOW_ACCEPT:
        g_eax=1;
        break;
    case FC_GLOW_RELAY:
        GENSERVICE_INVOKE(f,0x43d02a,FC_ENTRY(fc_guest_effectcommon),g_edi,g_esi,g_ebp,g_ebx);
        break;
    }
    fc_frame_return(f+16);
}
void fc_guest_glowmethod(void) {
    uint32_t sp=g_esp,f=sp-16;
    fc_frame_save(sp);
    g_ebx=MEM32(sp+16);
    g_ebp=MEM32(sp+12);
    g_esi=MEM32(sp+8);
    g_edi=MEM32(sp+4);
    GENSERVICE_INVOKE(f,0x43cf88,FC_ENTRY(fc_guest_effectprefix),g_edi,g_esi,g_ebp,g_ebx);
    if (g_eax) {
        generator_glow_action(f,FC_GLOW_IGNORE);
        return;
    }
    /* Higher commands forward directly with the compare flags intact.
       Every in-range command publishes a selector, including relays. */
    player_sub(g_edi,FC_GLOW_RELEASE_COMMAND);
    enum FcGlowAction action=FC_GLOW_RELAY;
    if (g_edi<=FC_GLOW_RELEASE_COMMAND) {
        player_test(0);
        FC_CLASSIFIER(0x43d04c+g_edi);
        g_eax=fc_glow_action(g_edi);
        FC_SWITCH(0x43d038+4*g_eax);
        action=(enum FcGlowAction)g_eax;
    }
    generator_glow_action(f,action);
}
void fc_guest_resume_glowmethod_0(void) { generator_glow_action(g_esp,FC_GLOW_START); }
void fc_guest_resume_glowmethod_1(void) { generator_glow_action(g_esp,FC_GLOW_RESUME_TRANSFORM); }
void fc_guest_resume_glowmethod_2(void) { generator_glow_action(g_esp,FC_GLOW_RELEASE); }
void fc_guest_resume_glowmethod_3(void) { generator_glow_action(g_esp,FC_GLOW_IGNORE); }
void fc_guest_resume_glowmethod_4(void) { generator_glow_action(g_esp,FC_GLOW_ACCEPT); }
void fc_guest_resume_glowmethod_5(void) { generator_glow_action(g_esp,FC_GLOW_RELAY); }

#ifdef FC_DESKTOP_PLAYER
/* Both fan paths preserve the resolved pose in EDI and owner in ESI.
   A detached link stores a transform in place of its actor pointer. */
static void generator_glow_light(enum fc_light_kind kind,uint32_t first) {
    int radius=(int16_t)MEM16(g_esi+PC_FX_WIDTH)*16;
    uint32_t link=MEM32(g_esi+PC_FX_ATTACHMENT);
    uint32_t actor=link && !MEM8(link+PC_FX_LINK_KIND)?MEM32(link+PC_FX_LINK_OWNER):0;
    int shell=actor && MEM8(actor+PC_ACTOR_CLASS)==FC_CLASS_SPLIT;
    uint32_t color=fc_light_fan_color(MEM32(fc_draw_colour(first,0)),
                                      MEM32(fc_draw_colour(first,1)),shell);
    fc_light_emit(kind,fc_light_position_at(g_edi+36),radius,color);
}
#endif

/* Keep the stock choice between fan and star. The alpha and radius fields
   occupy packed lanes and several selector combinations share the fan. */
static void generator_glow_packet(uint32_t f) {
    g_eax=fc_frame_low16(g_eax,genservice_half(g_esi+140));
    uint32_t color=0;
    int star=!(g_eax&2) && (g_eax&4);
    if (g_eax&2) {
        g_ecx=genservice_i16(g_esi+144);
        g_edx=genservice_byte(g_esi+143);
        color=g_ecx=(g_ecx<<8)|g_edx;
    } else if (star) {
        g_edx=genservice_i16(g_esi+144);
        g_ecx=genservice_i16(g_esi+18);
        g_eax=genservice_byte(g_esi+143);
        color=g_edx=(g_edx<<8)|g_eax;
        g_eax=genservice_word(g_esi+124);
        MEM32(f-4)=color;
        player_test(0);
        g_edx=genservice_byte(g_esi+142);
        MEM32(f-8)=512;
        MEM32(f-12)=g_ecx;
        g_ecx=genservice_word(g_esi+120);
        MEM32(f-16)=g_edx;
        MEM32(f-20)=g_eax;
        g_edx=f+16;
        MEM32(f-24)=g_ecx;
        MEM32(f-28)=g_edx;
        genservice_call(0x43cd41,FC_ENTRY(fc_guest_glowstar),f-32,7);
        return;
    }
    MEM32(f-4)=color;
    g_eax=genservice_i16(g_esi+18);
    g_edx=genservice_word(g_esi+124);
    player_test(0);
    g_ecx=genservice_byte(g_esi+142);
    MEM32(f-8)=512;
    MEM32(f-12)=g_eax;
    g_eax=genservice_word(g_esi+120);
    MEM32(f-16)=g_ecx;
    MEM32(f-20)=g_edx;
    g_ecx=f+16;
    MEM32(f-24)=g_eax;
    MEM32(f-28)=g_ecx;
#ifdef FC_DESKTOP_PLAYER
    uint32_t first=MEM32(FC_DRAW_CURSOR);
#endif
    genservice_call(0x43cd6a,FC_ENTRY(fc_guest_glowfan),f-32,7);
#ifdef FC_DESKTOP_PLAYER
    if (MEM32(FC_DRAW_CURSOR)>first) {
        fc_wide_flash_depth(first,MEM32(FC_DRAW_CURSOR),g_esi,(int16_t)MEM16(f+20));
        generator_glow_light(FC_LIGHT_GLOW,first);
    }
#endif
}

static void generator_glow_instance(uint32_t f) {
    g_eax=genservice_word(g_esi+28);
    player_test(g_eax);
    g_ecx=g_eax?genservice_word(g_eax+52):0;
    g_edx=g_esi+52;
    MEM32(f-4)=g_edx;
    g_edx=fc_frame_low16(g_edx,genservice_half(g_esi+26));
    MEM32(f-8)=g_eax;
    g_eax=fc_frame_low8(g_eax,genservice_byte(g_esi+14));
    MEM32(f-12)=0;
    MEM32(f-16)=g_eax;
    MEM32(f-20)=g_edx;
    MEM32(f-24)=g_ecx;
    genservice_call(0x43cc01,FC_ENTRY(fc_guest_effectanchor),f-28,6);
    g_edi=g_eax;
    uint32_t x=genservice_word(g_ebp),y=genservice_word(g_ebp+4);
    MEM32(f+24)=genservice_word(g_edi+36)-x;
    uint32_t py=genservice_word(g_edi+40),z=genservice_word(g_ebp+8);
    g_ecx=py-y;
    MEM32(f+28)=g_ecx;
    uint32_t pz=genservice_word(g_edi+44);
    g_edx=pz-z;
    player_sub(pz,z);
    g_eax=f+24;
    MEM32(f+32)=g_edx;
    GENSERVICE_INVOKE(f,0x43cc34,FC_ENTRY(fc_guest_length),g_eax);
    g_ecx=genservice_i16(g_esi+18)<<4;
    g_eax-=g_ecx;
    if ((int32_t)g_eax>=0x20000) return;

    g_eax=genservice_word(PC_VIEW);
    g_edx=genservice_word(g_edi+36);
    MEM32(f-4)=1;
    g_ecx=genservice_word(g_eax+PC_VIEW_EYE);
    g_eax+=PC_VIEW_MATRIX;
    MEM32(f+24)=g_edx-g_ecx;
    g_ecx=genservice_word(g_edi+40);
    g_edx=genservice_word(g_eax+PC_VIEW_EYE_FROM_MATRIX+4);
    MEM32(f+28)=g_ecx-g_edx;
    g_edx=genservice_word(g_edi+44);
    g_ecx=genservice_word(g_eax+PC_VIEW_EYE_FROM_MATRIX+8);
    player_sub(g_edx,g_ecx);
    MEM32(f+32)=g_edx-g_ecx;
    g_ecx=f+36;
    g_edx=f+24;
    MEM32(f-8)=g_ecx;
    MEM32(f-12)=g_edx;
    MEM32(f-16)=g_eax;
    genservice_call(0x43cc89,FC_ENTRY(fc_guest_transform_many),f-20,4);
    MEM16(f+16)=(uint16_t)fc_shift_signed(MEM32(f+36),4);
    g_eax=genservice_i16(g_esi+18)<<4;
    MEM16(f+18)=(uint16_t)fc_shift_signed(MEM32(f+40),4);
    g_ecx=f+16;
    uint32_t depth=MEM32(f+44);
    g_edx=fc_shift_signed(depth,4);
    player_shift(g_edx,(depth>>3)&1);
    MEM16(f+20)=(uint16_t)g_edx;
    GENSERVICE_INVOKE(f,0x43ccc2,FC_ENTRY(fc_guest_clipradius),g_ecx,g_eax);
#ifdef FC_DESKTOP_PLAYER
    if (!(uint8_t)g_eax) {
        uint32_t first=fc_wide_glow(g_esi,f+16);
        if (first) generator_glow_light(FC_LIGHT_WIDE_GLOW,first);
    }
#endif
    fc_frame_cmp8(g_eax,2);
    if ((uint8_t)g_eax!=2) return;
    g_edx=f+52;
    g_eax=f+16;
    GENSERVICE_INVOKE(f,0x43ccde,FC_ENTRY(fc_guest_projectpoints),g_eax,g_edx,1);
    generator_glow_packet(f);
}
void fc_guest_glowpass(void) {
    uint32_t sp=g_esp,f=sp-48;
    MEM32(sp-36)=g_esi;
    g_esi=MEM32(sp+4);
    if (g_esi) {
        MEM32(sp-40)=g_edi;
        MEM32(sp-44)=g_ebp;
        g_ebp=MEM32(sp+8);
        MEM32(sp-48)=g_ebx;
        g_ebx=fc_frame_low8(g_ebx,8);
        do {
            if (!(genservice_byte(g_esi+15)&8)) generator_glow_instance(f);
            g_esi=genservice_word(g_esi);
        } while (g_esi);
        g_ebx=MEM32(sp-48);
        g_ebp=MEM32(sp-44);
        g_edi=MEM32(sp-40);
    }
    g_esi=MEM32(sp-36);
    player_add(sp-32,32);
    g_esp=sp+4;
}

void fc_guest_strandpass(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=genservice_word(0x4a2ab0);
    player_test(g_esi);
    if (g_esi) {
        MEM32(sp-8)=g_edi;
        g_edi=MEM32(sp+4);
        do {
            g_eax=genservice_word(g_esi+4);
            if (!g_eax) g_eax=genservice_word(g_esi+8);
            player_test(g_eax);
            if (g_eax) GENSERVICE_INVOKE(sp-8,0x43e2e9,FC_ENTRY(fc_guest_stranddraw),g_esi,g_edi);
            else GENSERVICE_INVOKE(sp-8,0x43e2e0,FC_ENTRY(fc_guest_thinstrokes),g_esi,g_edi);
            g_esi=genservice_word(g_esi);
            player_test(g_esi);
        } while (g_esi);
        g_edi=MEM32(sp-8);
    }
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

static void generator_streak_list(int draw) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    player_test(g_esi);
    if (g_esi) {
        MEM32(sp-8)=g_edi;
        g_edi=MEM32(sp+8);
        MEM32(sp-12)=g_ebx;
        g_ebx=fc_frame_low8(g_ebx,draw?8:1);
        do {
            uint32_t status=genservice_byte(g_esi+15);
            if (!(status&8)) {
                if (draw) {
                    fc_frame_test8(status,8);
                    GENSERVICE_INVOKE(sp-12,0x42aa88,FC_ENTRY(fc_guest_streakpoint),g_esi,g_edi);
                } else {
                    g_eax=fc_frame_low8(g_eax,genservice_byte(g_esi+141));
                    fc_frame_test8(g_ebx,g_eax);
                    if (g_eax&1) GENSERVICE_INVOKE(sp-12,0x42a133,FC_ENTRY(fc_guest_cloudmotion),g_esi,g_edi);
                    else GENSERVICE_INVOKE(sp-12,0x42a13a,FC_ENTRY(fc_guest_cloudstep),g_esi,g_edi);
                }
            }
            g_esi=genservice_word(g_esi);
            player_test(g_esi);
        } while (g_esi);
        g_ebx=MEM32(sp-12);
        g_edi=MEM32(sp-8);
    }
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}
void fc_guest_streakadvance(void) { generator_streak_list(0); }
void fc_guest_streakpass(void) { generator_streak_list(1); }

enum GeneratorPointStage { POINT_BASIS,POINT_CAMERA,POINT_PROJECT,POINT_EMIT,POINT_NEXT };

static int generator_point_basis(uint32_t f) {
    uint32_t flags=genservice_byte(g_ebx+27);
    fc_frame_test8(flags,1);
    uint32_t origin=MEM32(f+96);
    if (flags&1) {
        GENSERVICE_INVOKE(f,0x42aac5,FC_ENTRY(fc_guest_ribbonpose),g_ebx);
        g_esi=g_eax;
        g_eax=origin;
        uint32_t x=genservice_word(g_esi+36);
        g_edx=genservice_word(origin);
        g_edi=genservice_word(origin+4);
        MEM32(f+28)=x-g_edx;
        MEM32(f+32)=genservice_word(g_esi+40)-g_edi;
        uint32_t z=genservice_word(g_esi+44);
        g_edx=genservice_word(origin+8);
        player_sub(z,g_edx);
        g_ecx=z-g_edx;
        g_edx=f+28;
        MEM32(f+36)=g_ecx;
        GENSERVICE_INVOKE(f,0x42aafb,FC_ENTRY(fc_guest_length),g_edx);
        if ((int32_t)g_eax>=0x20000) return 0;
        g_eax=genservice_word(PC_VIEW);
        g_ecx=genservice_word(g_esi+36);
        MEM32(f-4)=3;
        g_edx=genservice_word(g_eax+PC_VIEW_EYE);
        g_eax+=PC_VIEW_MATRIX;
        MEM32(f+28)=g_ecx-g_edx;
        g_edx=genservice_word(g_esi+40);
        g_edi=genservice_word(g_eax+PC_VIEW_EYE_FROM_MATRIX+4);
        MEM32(f+32)=g_edx-g_edi;
        z=genservice_word(g_esi+44);
        g_edx=genservice_word(g_eax+PC_VIEW_EYE_FROM_MATRIX+8);
        player_sub(z,g_edx);
        g_ecx=z-g_edx;
        g_edx=f+40;
        MEM32(f-8)=g_edx;
        MEM32(f-12)=g_esi;
        MEM32(f-16)=g_eax;
        MEM32(f+36)=g_ecx;
        genservice_call(0x42ab49,FC_ENTRY(fc_guest_transform_many),f-20,4);
        g_eax=genservice_word(PC_VIEW);
    } else {
        g_eax=origin;
        g_ecx=genservice_word(g_ebx+40);
        g_edx=genservice_word(origin);
        g_edi=genservice_word(origin+8);
        g_ecx-=g_edx;
        g_edx=genservice_word(g_ebx+44);
        MEM32(f+28)=g_ecx;
        g_edx-=genservice_word(origin+4);
        uint32_t z=genservice_word(g_ebx+48);
        MEM32(f+32)=g_edx;
        g_edx=f+28;
        player_sub(z,g_edi);
        g_ecx=z-g_edi;
        MEM32(f+36)=g_ecx;
        GENSERVICE_INVOKE(f,0x42ab87,FC_ENTRY(fc_guest_length),g_edx);
        if ((int32_t)g_eax>=0x20000) return 0;
        g_eax=genservice_word(PC_VIEW);
        g_ecx=genservice_word(g_ebx+40);
        g_edx=genservice_word(g_ebx+44);
        g_edi=genservice_word(g_eax+PC_VIEW_EYE);
        MEM32(f+28)=g_ecx-g_edi;
        g_edi=f+40;
        g_esi=genservice_word(g_eax+PC_VIEW_EYE+4);
        g_ecx=genservice_word(g_ebx+48);
        MEM32(f+32)=g_edx-g_esi;
        g_edx=genservice_word(g_eax+PC_VIEW_EYE+8);
        MEM32(f+36)=g_ecx-g_edx;
        g_esi=g_eax+PC_VIEW_MATRIX;
        for (g_ecx=9;g_ecx;--g_ecx) {
            genservice_store(g_edi,genservice_word(g_esi));
            g_edi+=4;
            g_esi+=4;
        }
    }
    return 1;
}

static int generator_point_project(uint32_t f) {
    g_edx=f+20;
    g_eax=g_ebp+PC_CELL_X;
    g_ecx=f+40;
    GENSERVICE_INVOKE(f,0x42ac0d,FC_ENTRY(fc_guest_model_local),g_ecx,g_eax,g_edx,1);
    g_edx=f+19;
    g_eax=f+20;
    GENSERVICE_INVOKE(f,0x42ac21,FC_ENTRY(fc_guest_projectpoints),g_eax,g_edx,1);
    g_eax=fc_frame_low16(g_eax,MEM16(f+20));
    if ((uint16_t)g_eax>=2560) {
#ifdef FC_DESKTOP_PLAYER
        fc_wide_cloud(g_ebx,g_ebp,f+20,MEM8(f+92));
#endif
        return 0;
    }
    g_eax=fc_frame_low16(g_eax,MEM16(f+22));
    if ((uint16_t)g_eax>=1920 || (int16_t)MEM16(f+24)<=256) return 0;
    g_edx=fc_cloud_size(genservice_half(g_ebp+PC_CELL_AGE_SIZE));
    g_eax=genservice_word(FC_DRAW_CURSOR);
    genservice_store(FC_DRAW_CURSOR,g_eax+FC_DRAW_PACKET_BYTES);
    uint32_t mode=genservice_byte(g_ebx+PC_CLOUD_DRAW);
    g_ecx=fc_cloud_blend(mode);
    return 1;
}
static void generator_point_packet(uint32_t f) {
    genservice_store8(g_eax+6,g_ecx);
    g_ecx=fc_frame_low8(g_ecx,MEM8(f+92)|0x35);
    genservice_store16(g_eax+44,g_edx);
    genservice_store8(g_eax+4,g_ecx);
    genservice_store16(g_eax+46,g_edx);
    g_edx=fc_frame_low8(g_edx,genservice_byte(g_ebp+PC_CELL_RED));
    genservice_store8(g_eax+25,g_edx);
    g_ecx=fc_frame_low8(g_ecx,genservice_byte(g_ebp+PC_CELL_GREEN));
    genservice_store8(g_eax+26,g_ecx);
    g_edx=fc_frame_low8(g_edx,genservice_byte(g_ebp+PC_CELL_BLUE));
    genservice_store8(g_eax+27,g_edx);
    g_ecx=fc_frame_low16(g_ecx,fc_shift_signed((uint32_t)(int16_t)MEM16(f+20),2));
    genservice_store16(g_eax+40,g_ecx);
    g_edx=fc_frame_low16(g_edx,fc_shift_signed((uint32_t)(int16_t)MEM16(f+22),2));
    genservice_store16(g_eax+42,g_edx);
    g_ecx=(uint32_t)(int16_t)MEM16(f+24)-256;
    genservice_store(g_eax,g_ecx);
}
static void generator_draw_points(uint32_t f,enum GeneratorPointStage stage) {
    int accepted=1;
    if (stage==POINT_BASIS) {
        if (!generator_point_basis(f)) { accepted=0; goto done; }
        stage=POINT_CAMERA;
    }
    if (stage==POINT_CAMERA) {
        g_edx=f+76;
        g_ecx=f+28;
        player_add(g_eax,PC_VIEW_MATRIX);
        g_eax+=PC_VIEW_MATRIX;
        GENSERVICE_INVOKE(f,0x42abed,FC_ENTRY(fc_guest_transform_many),g_eax,g_ecx,g_edx,1);
        player_test(g_ebp);
        if (!g_ebp) goto done;
        stage=POINT_PROJECT;
    }
    do {
        if (stage==POINT_EMIT || (stage==POINT_PROJECT && generator_point_project(f)))
            generator_point_packet(f);
        g_ebp=genservice_word(g_ebp+PC_CELL_NEXT);
        player_test(g_ebp);
        stage=POINT_PROJECT;
    } while (g_ebp);
done:
    g_eax=fc_frame_low8(g_eax,accepted);
    fc_frame_return(f+16);
    player_add(f+16,72);
    g_esp=f+92;
}
void fc_guest_streakpoint(void) {
    uint32_t f=g_esp-88;
    fc_frame_save(f+16);
    g_ebx=MEM32(f+92);
    g_eax=fc_frame_low8(g_eax,genservice_byte(g_ebx+PC_CLOUD_DRAW)&8);
    g_ebp=genservice_word(g_ebx+PC_CLOUD_ACTIVE);
    MEM8(f+92)=(uint8_t)g_eax;
    generator_draw_points(f,POINT_BASIS);
}
void fc_guest_resume_streakpoint_0(void) { generator_draw_points(g_esp,POINT_CAMERA); }
void fc_guest_resume_streakpoint_1(void) { generator_draw_points(g_esp,POINT_PROJECT); }
void fc_guest_resume_streakpoint_2(void) { generator_draw_points(g_esp,POINT_EMIT); }
void fc_guest_resume_streakpoint_3(void) { generator_draw_points(g_esp,POINT_NEXT); }

/* Only startup can resume inside a method. These are PC entry points
   in a single start request, distinct from the service's method codes. */
enum GeneratorRibbonStart {
    RIBBON_START,RIBBON_SOCKET,RIBBON_POSITION,RIBBON_TRANSFORM,RIBBON_ALLOC,RIBBON_BIRTH
};

static void generator_ribbon_callback(uint32_t f,uint32_t method) {
    g_eax=genservice_word(g_ebp+PC_FX_ATTACHMENT);
    if (g_eax) g_eax=genservice_word(g_eax+PC_FX_LINK_HANDLER);
    player_test(g_eax);
    if (g_eax) generator_notify(f,method==3?0x44a0d0:0x44a192,g_eax+4,method,g_ebp,0,0);
}

static void generator_ribbon_position(uint32_t f) {
    if (g_ecx) {
        g_eax=fc_frame_low8(g_eax,genservice_byte(g_ebp+PC_FX_SELECTOR));
        if ((uint8_t)g_eax<=3) {
            fc_frame_cmp8(g_eax,3);
            g_eax=(uint8_t)g_eax;
            g_edx=f+64;
            GENSERVICE_INVOKE(f,0x44a03a,FC_ENTRY(fc_guest_frame_socket),g_ecx,g_eax,g_edx);
            g_esi=g_ebp+PC_FX_POSE;
            g_edi=f+28;
            for (g_ecx=9;g_ecx;--g_ecx) {
                genservice_store(g_edi,genservice_word(g_esi));
                g_edi+=4;
                g_esi+=4;
            }
            g_eax=f+28;
            return;
        }
    }
    g_eax=g_ebx;
}

static void generator_ribbon_offset(void) {
    if (genservice_byte(g_ebp+PC_RIBBON_FLAGS)&FC_RIBBON_FIXED_OFFSET) {
        g_eax+=36;
        g_ecx=g_ebp+PC_RIBBON_OFFSET;
        g_edx=genservice_word(g_eax);
        genservice_store(g_ecx,g_edx);
        g_edx=genservice_word(g_eax+4);
        genservice_store(g_ecx+4,g_edx);
        g_eax=genservice_word(g_eax+8);
        genservice_store(g_ecx+8,g_eax);
    } else {
        g_ecx=genservice_word(g_eax+36);
        g_edi=genservice_word(g_ebx+36);
        g_ecx-=g_edi;
        genservice_store(g_ebp+PC_RIBBON_OFFSET,g_ecx);
        g_edx=genservice_word(g_eax+40);
        g_edx-=genservice_word(g_ebx+40);
        genservice_store(g_ebp+PC_RIBBON_OFFSET+4,g_edx);
        g_eax=genservice_word(g_eax+44);
        g_eax-=genservice_word(g_ebx+44);
        genservice_store(g_ebp+PC_RIBBON_OFFSET+8,g_eax);
    }
}

static void generator_ribbon_allocate(uint32_t f) {
    generator_ribbon_callback(f,3);
    g_edx=g_ebp+PC_RIBBON_POOL;
    GENSERVICE_INVOKE(f,0x44a0da,FC_ENTRY(fc_guest_recordtake),g_edx);
    g_edi=g_eax;
    if (!g_edi) return;
    uint32_t attached=genservice_byte(g_ebp+PC_FX_POLICY_HIGH);
    fc_frame_test8(attached,1);
    if (attached&1) {
        g_eax=f+16;
        g_ecx=g_ebp+PC_RIBBON_TRANSLATION;
        GENSERVICE_INVOKE(f,0x44a0fc,FC_ENTRY(fc_guest_transform_one),g_ebx,g_ecx,g_eax);
        return;
    }
    uint32_t mode=genservice_byte(g_ebp+PC_RIBBON_FLAGS);
    fc_frame_test8(mode,FC_RIBBON_FIXED_OFFSET);
    if (mode&FC_RIBBON_FIXED_OFFSET) {
        g_eax=genservice_word(g_ebp+PC_RIBBON_OFFSET);
        MEM32(f+16)=g_eax;
        g_ecx=genservice_word(g_ebp+PC_RIBBON_OFFSET+4);
        MEM32(f+20)=g_ecx;
        g_edx=genservice_word(g_ebp+PC_RIBBON_OFFSET+8);
        MEM32(f+24)=g_edx;
    } else {
        g_eax=f+16;
        g_esi=g_ebp+PC_RIBBON_OFFSET;
        GENSERVICE_INVOKE(f,0x44a135,FC_ENTRY(fc_guest_transform_many),g_ebx,g_esi,g_eax,1);
        g_ecx=genservice_word(g_ebx+36);
        g_eax=genservice_word(g_esi);
        g_edx=genservice_word(g_ebx+40);
        g_esi=genservice_word(g_ebp+PC_RIBBON_OFFSET+4);
        g_ecx+=g_eax;
        g_eax=genservice_word(g_ebx+44);
        MEM32(f+16)=g_ecx;
        g_ecx=genservice_word(g_ebp+PC_RIBBON_OFFSET+8);
        g_edx+=g_esi;
        player_add(g_eax,g_ecx);
        g_eax+=g_ecx;
        MEM32(f+20)=g_edx;
        MEM32(f+24)=g_eax;
    }
}

static void generator_ribbon_return(uint32_t f) {
    fc_frame_return(f+16);
    player_add(f+16,60);
    g_esp=f+80;
}

static void generator_ribbon_start(uint32_t f,enum GeneratorRibbonStart phase) {
    switch (phase) {
    case RIBBON_START:
        GENSERVICE_INVOKE(f,0x449ffc,FC_ENTRY(fc_guest_ribbonpose),g_ebp);
        g_ebx=g_eax;
        g_eax=fc_frame_low16(g_eax,genservice_half(g_ebp+PC_FX_POLICY));
        if (g_eax&256) {
            g_ecx=genservice_word(g_ebp+PC_FX_ATTACHMENT);
            player_test(g_ecx);
            g_esi=g_ecx?genservice_word(g_ecx+PC_FX_LINK_SOURCE):0;
            goto transform;
        }
        g_eax=genservice_word(g_ebp+PC_FX_ATTACHMENT);
        g_ecx=g_eax?genservice_word(g_eax+PC_FX_LINK_SOURCE):0;
        /* fall through */
    case RIBBON_SOCKET:
        generator_ribbon_position(f);
        /* fall through */
    case RIBBON_POSITION:
        generator_ribbon_offset();
        goto allocate;
    case RIBBON_TRANSFORM:
    transform:
        g_edx=g_ebp+PC_FX_POSE;
        MEM32(f-4)=g_edx;
        MEM32(f-8)=g_ecx;
        g_ecx=fc_frame_low8(g_ecx,genservice_byte(g_ebp+PC_FX_SELECTOR));
        MEM32(f-12)=1;
        MEM32(f-16)=g_ecx;
        MEM32(f-20)=g_eax;
        MEM32(f-24)=g_esi;
        genservice_call(0x44a0b3,FC_ENTRY(fc_guest_effectanchor),f-28,6);
        /* fall through */
    case RIBBON_ALLOC:
    allocate:
        generator_ribbon_allocate(f);
        if (!g_edi) break;
        /* fall through */
    case RIBBON_BIRTH:
        g_ecx=f+16;
        GENSERVICE_INVOKE(f,0x44a168,FC_ENTRY(fc_guest_ribbonbirth),g_ebp,g_edi,g_ecx,g_ebx);
        break;
    }
    /* Even an empty pool acknowledges the start request. */
    g_eax=1;
    generator_ribbon_return(f);
}

static void generator_ribbon_release(uint32_t f) {
    generator_ribbon_callback(f,2);
    uint32_t flags=genservice_byte(g_ebp+PC_RIBBON_FLAGS);
    if (flags&FC_RIBBON_SPRITES) {
        g_esi=genservice_word(g_ebp+PC_RIBBON_FIRST_LEAF);
        player_test(g_esi);
        while (g_esi) {
            GENSERVICE_INVOKE(f,0x44a1a9,FC_ENTRY(fc_guest_ribbonrelease),g_esi);
            /* This teardown follows the live link after sprite removal.
               The step loop instead saves its next leaf on entry. */
            g_esi=genservice_word(g_esi+PC_LEAF_NEXT);
            player_test(g_esi);
        }
    } else fc_frame_test8(flags,FC_RIBBON_SPRITES);
    g_edx=g_ebp+PC_RIBBON_POOL;
    GENSERVICE_INVOKE(f,0x44a1bb,FC_ENTRY(fc_guest_recordrelease),g_edx);
    GENSERVICE_INVOKE(f,0x44a1c4,FC_ENTRY(fc_guest_poolfree),g_ebp);
}

static void generator_ribbon_action(uint32_t f,enum FcRibbonAction action) {
    switch (action) {
    case FC_RIBBON_START:
        generator_ribbon_start(f,RIBBON_START);
        return;
    case FC_RIBBON_RELEASE:
        generator_ribbon_release(f);
        g_eax=0;
        break;
    case FC_RIBBON_STOP:
    case FC_RIBBON_MARK: {
        uint16_t flags=genservice_half(g_ebp+PC_RIBBON_FLAGS)|FC_RIBBON_DRAIN;
        genservice_store16(g_ebp+PC_RIBBON_FLAGS,flags);
        /* Only the explicit stop samples the stored flags a second time. */
        if (action==FC_RIBBON_STOP) {
            flags=genservice_half(g_ebp+PC_RIBBON_FLAGS);
            g_eax=fc_frame_low16(g_eax,flags);
        }
        FcRibbonStop stop=fc_ribbon_stop(action,flags);
        if (stop.remove)
            genservice_store8(g_ebp+PC_FX_FLAGS,genservice_byte(g_ebp+PC_FX_FLAGS)|FC_FX_REMOVE);
        g_eax=stop.acknowledge;
        break;
    }
    case FC_RIBBON_ACCEPT:
        g_eax=1;
        break;
    case FC_RIBBON_IGNORE:
        g_eax=0;
        break;
    case FC_RIBBON_RELAY:
        GENSERVICE_INVOKE(f,0x44a22e,FC_ENTRY(fc_guest_effectcommon),g_esi,g_ebp,g_ebx,g_edi);
        break;
    }
    generator_ribbon_return(f);
}

void fc_guest_ribbonservice(void) {
    uint32_t sp=g_esp,f=sp-76;
    player_sub(sp,60);
    fc_frame_save(f+16);
    g_ebx=MEM32(sp+12);
    g_ebp=MEM32(sp+8);
    g_esi=MEM32(sp+4);
    g_edi=MEM32(sp+16);
    GENSERVICE_INVOKE(f,0x449fcb,FC_ENTRY(fc_guest_effectprefix),g_esi,g_ebp,g_ebx,g_edi);
    enum FcRibbonAction action=FC_RIBBON_IGNORE;
    if (!g_eax) {
        player_sub(g_esi,FC_FX_METHOD_RELEASE);
        if (g_esi<=FC_FX_METHOD_RELEASE) FC_SWITCH(0x44a240+4*g_esi);
        action=fc_ribbon_action(g_esi);
    }
    generator_ribbon_action(f,action);
}

void fc_guest_resume_ribbonservice_0(void) { generator_ribbon_start(g_esp,RIBBON_START); }
void fc_guest_resume_ribbonservice_1(void) { generator_ribbon_start(g_esp,RIBBON_SOCKET); }
void fc_guest_resume_ribbonservice_2(void) { generator_ribbon_start(g_esp,RIBBON_POSITION); }
void fc_guest_resume_ribbonservice_3(void) { generator_ribbon_start(g_esp,RIBBON_TRANSFORM); }
void fc_guest_resume_ribbonservice_4(void) { generator_ribbon_start(g_esp,RIBBON_ALLOC); }
void fc_guest_resume_ribbonservice_5(void) { generator_ribbon_start(g_esp,RIBBON_BIRTH); }
void fc_guest_resume_ribbonservice_6(void) { generator_ribbon_action(g_esp,FC_RIBBON_RELEASE); }
void fc_guest_resume_ribbonservice_7(void) { generator_ribbon_action(g_esp,FC_RIBBON_STOP); }
void fc_guest_resume_ribbonservice_8(void) { generator_ribbon_action(g_esp,FC_RIBBON_ACCEPT); }
void fc_guest_resume_ribbonservice_9(void) { generator_ribbon_action(g_esp,FC_RIBBON_MARK); }
void fc_guest_resume_ribbonservice_10(void) { generator_ribbon_action(g_esp,FC_RIBBON_IGNORE); }
void fc_guest_resume_ribbonservice_11(void) { generator_ribbon_action(g_esp,FC_RIBBON_IGNORE); }
void fc_guest_resume_ribbonservice_12(void) { generator_ribbon_action(g_esp,FC_RIBBON_RELAY); }
