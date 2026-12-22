/* Effects shared by both modes. Keep callback addresses live until the
   original point of invocation, including nested effects. */
#include "native_effectsvc.h"
#include "math/native_integer.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "rewrite_effect_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "math/native_vector.h"
#include "rewrite_effectsvc_frame.h"

static inline void effect_answer(int ok) {
    g_eax=fc_frame_low8(g_eax,ok);
    if (!ok) fc_frame_test8(0,0);
}

static inline void effect_method(uint32_t f,uint32_t site,uint32_t target,
                                 uint32_t method,uint32_t self,uint32_t data,uint32_t extra) {
    MEM32(f-4)=extra;
    MEM32(f-8)=data;
    MEM32(f-12)=self;
    MEM32(f-16)=method;
    effectsvc_callback(site,target,f-20,4);
}

static inline void effect_copy_words(uint32_t dst,uint32_t src,unsigned n) {
    for (unsigned i=0;i<n;++i) {
        uint32_t v=effectsvc_word(src+4*i);
        effectsvc_store(dst+4*i,v);
    }
}

void fc_guest_effectstop(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    effect_method(sp-4,0x42c4ac,g_esi+PC_FX_METHOD,FC_FX_METHOD_STOP,g_esi,0,0);
    effectsvc_store8(g_esi+PC_FX_REPEATS,FC_FX_NO_REPEAT);
    effectsvc_store16(g_esi+PC_FX_DELAY,FC_FX_NO_DELAY);
    uint32_t flags=effectsvc_byte(g_esi+PC_FX_FLAGS)|FC_FX_DELAY_DONE;
    effectsvc_store16(g_esi+PC_FX_REPEAT_TIMER,0);
    g_eax=0xffffff00u|flags;
    fc_frame_test8(flags,flags);
    effectsvc_store8(g_esi+PC_FX_SUCCESSOR,0);
    effectsvc_store8(g_esi+PC_FX_FLAGS,flags);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_effectmode(void) {
    g_eax=fc_effect_bank_offset(MEM32(g_esp+12),MEM32(g_esp+8));
    g_ecx=effectsvc_word(PC_FX_DEFINITIONS+g_eax);
    player_test(g_ecx);
    if (g_ecx) {
        g_ecx=MEM32(g_esp+4);
        g_edx=fc_frame_low8(g_edx,effectsvc_byte(PC_FX_MODES+g_eax));
        uint32_t mode=effectsvc_byte(g_ecx+PC_FX_MODE)|(uint8_t)g_edx;
        fc_frame_test8(mode,mode);
        effectsvc_store8(g_ecx+PC_FX_MODE,mode);
    }
    g_esp+=4;
}

void fc_guest_effectselector(void) {
    uint32_t selector=MEM8(g_esp+8);
    g_eax=effectsvc_word(MEM32(g_esp+4));
    int valid=0;
    if (g_eax && (effectsvc_word(g_eax+12)&0x2000000)) {
        g_eax=effectsvc_word(g_eax+56);
        if (g_eax) {
            g_ecx=fc_frame_low8(g_ecx,selector);
            if ((int8_t)selector>=0) {
                g_edx=effectsvc_word(g_eax);
                g_ecx=selector;
                player_sub(g_ecx,g_edx);
                valid=g_ecx<g_edx;
            }
        }
    } else if (g_eax) {
        g_edx=(uint32_t)(int8_t)selector;
        uint32_t id=effectsvc_byte(g_eax+g_edx+48);
        fc_frame_cmp8(id,255);
        valid=id!=255;
    }
    effect_answer(valid);
    g_esp+=4;
}

void fc_guest_effectcenter(void) {
    uint32_t offset=8*MEM32(g_esp+4);
    g_eax=MEM32(g_esp+8);
    g_edx=effectsvc_word(0x4a39b8+offset);
    effectsvc_store(g_eax+4,0);
    effectsvc_store(g_eax+8,g_edx);
    g_ecx=effectsvc_word(0x4a39bc+offset);
    effectsvc_store(g_eax,g_ecx);
    g_esp+=4;
}

/* The selector has five arrivals besides the public entry. All resume
   with the original 12 bytes of scratch, including untouched padding. */
static void effect_common_finish(uint32_t f,uint32_t answer) {
    g_eax=answer;
    player_add(f,12);
    g_esp=f+16;
}
static void effect_relay_owner(uint32_t f) {
    if (g_eax!=g_edx) {
        g_ecx=effectsvc_word(g_ecx+PC_FX_DEFINITION);
        uint32_t code=effectsvc_half(g_ecx+PC_FX_DEF_RELAY);
        fc_frame_cmp16(code,g_edx);
        if (code!=(uint16_t)g_edx) {
            g_ecx=fc_frame_low16(g_ecx,effectsvc_half(g_ecx+PC_FX_DEF_RELAY));
            MEM32(f)=g_edx;
            MEM32(f+8)=g_edx;
            MEM32(f-4)=g_edx;
            g_edx=f;
            MEM16(f+4)=(uint16_t)g_ecx;
            MEM32(f-8)=g_edx;
            MEM32(f-12)=g_eax;
            MEM32(f-16)=14;
            MEM8(f+6)=1;
            effectsvc_callback(0x42c475,g_eax+PC_ACTOR_METHOD,f-20,4);
        }
    }
    effect_common_finish(f,0);
}
static void effect_common(uint32_t f,uint32_t method) {
    switch (method) {
    case 8:
        g_eax=MEM32(f+20);
        g_ecx=fc_frame_low8(g_ecx,effectsvc_byte(g_eax+PC_FX_FLAGS)|FC_FX_REMOVE);
        effectsvc_store8(g_eax+PC_FX_FLAGS,g_ecx);
        break;
    case 7:
        g_eax=MEM32(f+20);
        if (effectsvc_byte(g_eax+PC_FX_MODE)&FC_FX_MODE_STOP) {
            effectsvc_store8(g_eax+PC_FX_FLAGS,effectsvc_byte(g_eax+PC_FX_FLAGS)|FC_FX_REMOVE);
        }
        effect_common_finish(f,1);
        return;
    case 9:
        g_ecx=MEM32(f+20);
        g_edx=0;
        g_eax=effectsvc_word(g_ecx+PC_FX_ATTACHMENT);
        g_eax=g_eax&&!effectsvc_byte(g_eax+PC_FX_LINK_KIND)?effectsvc_word(g_eax+PC_FX_LINK_OWNER):0;
        effect_relay_owner(f);
        return;
    }
    effect_common_finish(f,0);
}
void fc_guest_effectcommon(void) {
    uint32_t method=MEM32(g_esp+4);
    g_eax=method-6;
    if (g_eax<=3) FC_SWITCH(0x42c484+g_eax*4);
    effect_common(g_esp-12,method);
}
void fc_guest_resume_effectcommon_0(void) { effect_common(g_esp,8); }
void fc_guest_resume_effectcommon_1(void) { effect_common(g_esp,7); }
void fc_guest_resume_effectcommon_2(void) { effect_common(g_esp,9); }
void fc_guest_resume_effectcommon_3(void) { effect_relay_owner(g_esp); }
void fc_guest_resume_effectcommon_4(void) { effect_common_finish(g_esp,0); }

/* Attachments carry either a live actor and identity, or a nine-word
   transform. Overrides are applied only after this distinction is made. */
static void effect_live_attachment(uint32_t f) {
    effectsvc_store(g_ebp+4,g_eax);
    g_ecx=effectsvc_word(g_eax+8);
    effectsvc_store(g_ebp+8,g_ecx);
    g_ecx=effectsvc_word(g_eax+8);
    player_sub(g_ecx,g_esi);
    if (!g_ecx) effectsvc_store(g_ebp+8,UINT32_MAX);
    g_edx=g_eax+40;
    effectsvc_store8(g_ebp+56,0);
    effectsvc_store(g_ebp+52,g_edx);
    g_ecx=fc_frame_low8(g_ecx,effectsvc_byte(g_eax+146));
    effectsvc_store8(g_ebp+64,g_ecx);
    g_edx=fc_frame_low8(g_edx,effectsvc_byte(g_eax+147));
    MEM32(f-4)=g_esi;
    MEM32(f-8)=g_esi;
    MEM32(f-12)=g_eax;
    MEM32(f-16)=16;
    effectsvc_store8(g_ebp+65,g_edx);
    effectsvc_callback(0x42c68e,g_eax+4,f-20,4);
    effectsvc_store8(g_ebp+66,g_eax);
}
static void effect_detached_transform(void) {
    effectsvc_store8(g_ebp+66,1);
    effectsvc_store8(g_ebp+65,0);
    effectsvc_store8(g_ebp+64,0);
    g_esi=g_ebx&&(effectsvc_byte(g_ebx+73)&8)?g_ebx+28:0x48c158;
    g_edi=g_ebp+4;
    effect_copy_words(g_edi,g_esi,9);
    g_esi+=36;
    g_edi+=36;
    g_ecx=0;
    effectsvc_store8(g_ebp+56,1);
}
static void effect_attachment_overrides(void) {
    if (g_ebx) {
        if (effectsvc_byte(g_ebx+73)&64) {
            g_eax=effectsvc_word(g_ebx+68);
            effectsvc_store(g_ebp+52,g_eax);
        }
        g_eax=fc_frame_low8(g_eax,effectsvc_byte(g_ebp+56));
        if ((uint8_t)g_eax && (effectsvc_byte(g_ebx+73)&4)) {
            g_ecx=g_ebx+16;
            g_edx=g_ebp+40;
            effectsvc_store(g_edx,effectsvc_word(g_ecx));
            effectsvc_store(g_edx+4,effectsvc_word(g_ecx+4));
            g_ecx=effectsvc_word(g_ecx+8);
            effectsvc_store(g_edx+8,g_ecx);
        }
    }
    g_eax=effectsvc_word(g_ebp+52);
    uint32_t scale=256;
    if (g_eax) {
        uint32_t model_scale=effectsvc_word(g_eax+64);
        g_edx=fc_shift_signed(model_scale,4);
        player_shift(g_edx,(model_scale>>3)&1);
        scale=g_edx;
    } else if (g_ebx) {
        uint32_t control=effectsvc_byte(g_ebx+73);
        fc_frame_test8(control,1);
        if (control&1) {
            g_ebx=effectsvc_word(g_ebx);
            player_test(g_ebx);
            if ((int32_t)g_ebx>0) {
                player_shift(g_ebx>>4,(g_ebx>>3)&1);
                g_ebx>>=4;
                scale=g_ebx;
            }
        }
    } else player_test(0);
    effectsvc_store16(g_ebp+60,scale);
}
static void effect_publish_attachment(uint32_t f) {
    g_esi=MEM32(f+28);
    g_edi=MEM32(f+24);
    EFFECTSVC_INVOKE(f,0x42c73e,FC_ENTRY(fc_guest_effectcontrol),g_edi,g_esi);
    g_edi&=255;
    g_ecx=0;
    g_esi=effectsvc_word(PC_FX_DEFINITIONS+fc_effect_bank_offset(g_esi,g_edi));
    int selected=0;
    if (g_esi && g_eax) {
        g_edx=fc_frame_low8(g_edx,MEM8(f+40));
        fc_frame_test8(g_edx,g_edx);
        selected=(uint8_t)g_edx!=0;
        if (!selected) {
            uint32_t head=effectsvc_byte(g_esi+50);
            fc_frame_test8(head,64);
            selected=(head&64)!=0;
        }
        if (!selected) {
            uint32_t mode=effectsvc_byte(g_eax);
            fc_frame_test8(mode,4);
            selected=(mode&4)!=0;
        }
    }
    if (!selected) player_test(0);
    effectsvc_store8(g_ebp+57,selected?4:0);
    effectsvc_store16(g_ebp+58,0);
    effectsvc_store16(g_ebp+62,0);
    g_eax=effectsvc_word(0x4a13e4);
    effectsvc_store(g_ebp,g_eax);
    g_ebx=MEM32(f);
    g_edi=MEM32(f+4);
    effectsvc_store(0x4a13e4,g_ebp);
    g_eax=g_ebp;
}
void fc_guest_effectattach(void) {
    uint32_t sp=g_esp,f=sp-16;
    MEM32(sp-4)=g_ebp;
    MEM32(sp-8)=g_esi;
    EFFECTSVC_INVOKE(sp-8,0x42c626,FC_ENTRY(fc_guest_poolalloc),76,1);
    g_ebp=g_eax;
    g_esi=0;
    if (g_ebp) {
        g_eax=MEM32(sp+20);
        MEM32(f+4)=g_edi;
        effectsvc_store(g_ebp+72,g_eax);
        g_eax=MEM32(sp+4);
        MEM32(f)=g_ebx;
        g_ebx=MEM32(sp+16);
        effectsvc_store(g_ebp+52,0);
        effectsvc_store(g_ebp+PC_FX_LINK_REQUEST,0);
        if (g_eax) effect_live_attachment(f);
        else effect_detached_transform();
        effect_attachment_overrides();
        effect_publish_attachment(f);
    } else player_test(0);
    g_esi=MEM32(sp-8);
    g_ebp=MEM32(sp-4);
    g_esp=sp+4;
}

enum {
    EFFECT_INNER=0x4a13e8, EFFECT_CONE=0x4a13ec, EFFECT_PLANES=0x4a13f0,
    EFFECT_TARGETS=0x50e428
};

static int effect_between_planes(uint32_t origin) {
    g_ecx=fc_frame_low8(g_ecx,effectsvc_byte(EFFECT_PLANES));
    g_eax=fc_frame_low8(g_eax,g_ecx&1);
    if (!(g_ecx&1)) return 1;
    g_edx=effectsvc_word(g_esi+104);
    g_edi=effectsvc_word(g_esi+96);
    g_edx+=g_edi+4096;
    g_edi=origin;
    uint32_t center=effectsvc_word(origin+4);
    player_sub(g_edx,center);
    if ((int32_t)g_edx<(int32_t)center) return 0;
    if (g_ecx&2) return 1;
    g_eax=effectsvc_word(g_esi+96);
    g_ecx=effectsvc_word(g_esi+104);
    g_eax-=g_ecx+4096;
    g_ecx=origin;
    center=effectsvc_word(origin+4);
    player_sub(g_eax,center);
    return (int32_t)g_eax<=(int32_t)center;
}

static int effect_in_cone(uint32_t origin) {
    g_eax=fc_frame_low8(g_eax,effectsvc_byte(EFFECT_CONE));
    if (!(uint8_t)g_eax) return 1;
    g_edi=origin;
    uint32_t z=effectsvc_word(g_esi+88);
    z-=effectsvc_word(origin+8);
    uint32_t zpart=fc_effect_projection(z,g_ebx,effectsvc_i16(0x4a13c4));
    MEM32(g_ebp-8)=zpart;
    uint32_t x=effectsvc_word(g_esi+80);
    x-=effectsvc_word(origin);
    g_ecx=effectsvc_i16(0x4a13c0);
    g_edx=zpart+fc_effect_projection(x,g_ebx,g_ecx);
    g_eax=effectsvc_i16(0x4a13cc);
    player_sub(g_edx,g_eax);
    return (int32_t)g_edx>=(int32_t)g_eax;
}

static void effect_visit_target(uint32_t f) {
    g_eax=effectsvc_word(g_esi+8);
    player_test(g_eax);
    if ((int32_t)g_eax<=0) return;
    uint32_t skip=effectsvc_word(g_esi+36);
    player_flags(FK_TEST,skip,0x200080,0);
    if (skip&0x200080) return;
    g_edi=0;
    player_test(0);
    g_eax=MEM32(g_ebp+8);
    EFFECTSVC_INVOKE(f,0x42f2a3,FC_ENTRY(fc_guest_ground_separation),g_eax,g_esi+80);
    g_ebx=g_eax;
    g_eax=MEM32(g_ebp+16);
    if ((int32_t)g_ebx<(int32_t)g_eax &&
        (int32_t)g_ebx>=(int32_t)effectsvc_word(EFFECT_INNER)) {
        if (!effect_between_planes(MEM32(g_ebp+8)) || !effect_in_cone(MEM32(g_ebp+8))) return;
        g_ecx=MEM32(g_ebp+16)-g_ebx;
        MEM32(g_ebp-8)=g_ecx;
        g_eax=fc_fixed_product(MEM32(g_ebp+12),g_ecx);
        g_edx=g_eax&0xffff0000u;
        g_edi=fc_shift_signed(g_eax,16);
    }
    player_test(g_edi);
    if (g_edi) {
        g_edx=g_ebp-24;
        MEM16(g_ebp-10)=(uint16_t)g_edi;
        effect_method(f,0x42f390,g_esi+4,9,g_esi,g_edx,0);
    }
}

void fc_guest_effectarea(void) {
    uint32_t p=g_esp-4,f=p-36;
    MEM32(p)=g_ebp;
    g_ebp=p;
    MEM32(f+8)=g_ebx;
    MEM32(f+4)=g_esi;
    g_esi=0;
    MEM32(f)=g_edi;
    FcEffectFalloff falloff=fc_effect_falloff(MEM32(p+12),MEM32(p+16));
    g_edi=falloff.half_radius;
    MEM32(p-4)=falloff.magnitude;
    MEM32(p+12)=falloff.multiplier;
    /* Latch the source, origin pointer and count once. The registry,
       coordinates and filters remain live after every callback. */
    g_edx=effectsvc_word(EFFECT_INNER);
    MEM32(p-20)=MEM32(p+8);
    MEM16(p-12)=(int32_t)g_edx>0;
    uint32_t source=MEM32(p+20);
    MEM32(p-16)=source;
    if (source) g_edx=effectsvc_half(source+20);
    MEM32(p-24)=source?g_edx:0;
    g_eax=effectsvc_word(EFFECT_TARGETS-8);
    g_ecx=EFFECT_TARGETS;
    player_sub(g_eax,0);
    if ((int32_t)g_eax>0) {
        MEM32(p+20)=g_eax;
        do {
            g_esi=effectsvc_word(g_ecx);
            g_ecx+=4;
            MEM32(p-4)=g_ecx;
            effect_visit_target(f);
            g_eax=MEM32(p+20);
            player_flags(FK_DEC,g_eax,1,g_flag_cf);
            MEM32(p+20)=--g_eax;
            if (g_eax) g_ecx=MEM32(p-4);
        } while (g_eax);
    }
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_ebx=MEM32(f+8);
    g_ebp=MEM32(p);
    g_esp=p+8;
}

void fc_guest_effectannulus(void) {
    uint32_t sp=g_esp;
    g_ecx=fc_frame_low8(g_ecx,MEM8(sp+24)|1);
    fc_frame_test8(g_ecx,g_ecx);
    g_eax=MEM32(sp+16);
    g_edx=MEM32(sp+20);
    effectsvc_store(0x4a13e8,g_eax);
    g_eax=MEM32(sp+12);
    effectsvc_store8(0x4a13f0,g_ecx);
    g_ecx=MEM32(sp+8);
    uint32_t source=g_edx;
    g_edx=MEM32(sp+4);
    EFFECTSVC_INVOKE(sp,0x42f3da,FC_ENTRY(fc_guest_effectarea),g_edx,g_ecx,g_eax,source);
    g_eax=0;
    effectsvc_store8(0x4a13f0,0);
    effectsvc_store(0x4a13e8,0);
    g_esp=sp+4;
}

static int effect_timer(uint32_t offset,uint32_t elapsed) {
    uint32_t timer=g_esi+offset;
    g_eax=fc_frame_low16(g_eax,effectsvc_half(timer));
    FcEffectCountdown next=fc_effect_countdown(g_eax,elapsed,offset==PC_FX_DELAY);
    if (!next.tick) return 0;
    g_eax=next.difference;
    player_flags(FK_NARROW(FK_TEST,16),g_eax<<16,g_eax<<16,0);
    effectsvc_store16(timer,g_eax);
    return next.expired;
}
static void effect_delay(void) {
    if ((effectsvc_byte(g_esi+PC_FX_POLICY_HIGH)&FC_FX_AT_LAST_REPEAT) || (effectsvc_byte(g_esi+PC_FX_FLAGS)&FC_FX_DELAY_DONE)) return;
    if (!effect_timer(PC_FX_DELAY,g_edi)) return;
    g_ecx=fc_frame_low8(g_ecx,effectsvc_byte(g_esi+PC_FX_SUCCESSOR));
    if ((uint8_t)g_ecx) {
        g_eax=fc_frame_low16(g_eax,effectsvc_half(g_esi+PC_FX_LIMIT));
        FcEffectLimit limit=fc_effect_limit((int16_t)g_eax);
        if (limit.decrement) {
            g_eax=fc_frame_low16(g_eax,(uint16_t)limit.remaining);
            effectsvc_store16(g_esi+PC_FX_LIMIT,g_eax);
        }
        if (limit.publish) {
            effectsvc_store8(g_ebp,g_ecx);
            effectsvc_store8(g_esi+PC_FX_SUCCESSOR,0);
        }
    }
    effectsvc_store8(g_esi+PC_FX_FLAGS,effectsvc_byte(g_esi+PC_FX_FLAGS)|FC_FX_DELAY_DONE);
}

/* Method 1 may select a successor. Save its renewal separately because
   the repeat expiry below can overwrite the ID during this same tick. */
static void effect_renew(uint32_t f) {
    if (!(effectsvc_byte(g_esi+PC_FX_FLAGS)&FC_FX_RENEW) || effectsvc_byte(g_ebp)) return;
    fc_frame_cmp8(0,0);
    effect_method(f,0x42dc3d,g_esi+PC_FX_METHOD,1,g_esi,0,0);
    if (g_eax!=1) {
        g_eax=effectsvc_word(g_esi+PC_FX_DEFINITION);
        MEM8(f+15)=1;
        g_ecx=fc_frame_low8(g_ecx,effectsvc_byte(g_eax+PC_FX_DEF_ID));
        effectsvc_store8(g_ebp,g_ecx);
    }
    effectsvc_store8(g_esi+PC_FX_FLAGS,effectsvc_byte(g_esi+PC_FX_FLAGS)&~FC_FX_RENEW);
}

static void effect_repeat(void) {
    g_edx=effectsvc_word(g_esi+PC_FX_DEFINITION);
    g_eax=fc_effect_period((int16_t)effectsvc_half(g_edx+PC_FX_DEF_PERIOD));
    effectsvc_store16(g_esi+PC_FX_REPEAT_TIMER,g_eax);
    g_eax=fc_frame_low8(g_eax,effectsvc_byte(g_esi+PC_FX_REPEATS));
    FcEffectRepeat repeat=fc_effect_repeat((int8_t)g_eax);
    if (repeat.decrement) {
        g_eax=fc_frame_low8(g_eax,repeat.remaining);
        effectsvc_store8(g_esi+PC_FX_REPEATS,g_eax);
        if (repeat.last) {
            g_eax=UINT32_MAX;
            int terminal=effectsvc_byte(g_esi+PC_FX_POLICY_HIGH)&FC_FX_AT_LAST_REPEAT;
            effectsvc_store8(g_esi+PC_FX_REPEATS,FC_FX_NO_REPEAT);
            if (terminal) {
                g_ecx=fc_frame_low8(g_ecx,effectsvc_byte(g_esi+PC_FX_SUCCESSOR));
                effectsvc_store8(g_ebp,g_ecx);
                g_ecx=fc_frame_low8(g_ecx,effectsvc_byte(g_esi+PC_FX_FLAGS)|FC_FX_DELAY_DONE);
                effectsvc_store8(g_esi+PC_FX_SUCCESSOR,0);
                effectsvc_store8(g_esi+PC_FX_FLAGS,g_ecx);
                effectsvc_store16(g_esi+PC_FX_DELAY,FC_FX_NO_DELAY);
            }
        }
    }
    g_eax=fc_frame_low8(g_eax,effectsvc_byte(g_esi+PC_FX_REPEATS));
    if ((int8_t)g_eax>=0) effectsvc_store8(g_esi+PC_FX_FLAGS,effectsvc_byte(g_esi+PC_FX_FLAGS)|FC_FX_RENEW);
}

static void effect_check_owner(uint32_t f) {
    g_eax=effectsvc_word(g_esi+PC_FX_ATTACHMENT);
    if (g_eax) {
        g_ecx=effectsvc_word(g_eax+PC_FX_LINK_SOURCE);
        g_eax=!g_ecx && (effectsvc_byte(g_eax+PC_FX_LINK_FLAGS)&1);
    }
    player_test(g_eax);
    if (!g_eax) return;
    uint32_t policy=effectsvc_byte(g_esi+PC_FX_POLICY_HIGH);
    fc_frame_test8(policy,FC_FX_STOP_WITH_OWNER);
    uint8_t mode=0;
    if (!(policy&FC_FX_STOP_WITH_OWNER)) {
        mode=effectsvc_byte(g_esi+PC_FX_MODE);
        fc_frame_test8(mode,FC_FX_MODE_STOP);
    }
    enum FcEffectStop stop=fc_effect_stop_policy(policy,mode);
    if (stop==FC_FX_KEEP) return;
    int force=stop==FC_FX_FORCE_STOP;
    MEM32(f-4)=g_esi;
    effectsvc_store8(g_ebp,0);
    effectsvc_call(force?0x42dd11:0x42dd35,FC_ENTRY(fc_guest_effectstop),f-8,1);
    if (force) {
        g_eax=fc_frame_low8(g_eax,effectsvc_byte(g_esi+PC_FX_FLAGS)|FC_FX_REMOVE);
        fc_frame_test8(g_eax,g_eax);
        effectsvc_store8(g_esi+PC_FX_FLAGS,g_eax);
    }
}

void fc_guest_effectage(void) {
    uint32_t sp=g_esp,f=sp-16;
    MEM32(f+12)=g_ecx;
    MEM32(f+8)=g_ebp;
    g_ebp=MEM32(sp+12);
    MEM32(f+4)=g_esi;
    g_esi=MEM32(sp+4);
    MEM32(f)=g_edi;
    g_edi=MEM32(sp+8);
    MEM8(f+15)=0;
    effect_delay();
    effect_renew(f);
    if (effect_timer(PC_FX_REPEAT_TIMER,g_edi)) effect_repeat();
    if (effect_timer(PC_FX_FINAL_TIMER,g_edi))
        effect_method(f,0x42dcdf,g_esi+PC_FX_METHOD,FC_FX_METHOD_FINAL,g_esi,0,0);
    effect_check_owner(f);
    g_eax=fc_frame_low8(g_eax,MEM8(f+15));
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_ebp=MEM32(f+8);
    g_ecx=MEM32(f+12);
    g_esp=sp+4;
}

static void effect_followup(uint32_t f) {
    uint32_t bank=fc_frame_low8(g_edx,effectsvc_byte(g_esi+PC_FX_MODE))>>1;
    g_edx=bank&1;
    g_eax=MEM32(f+8);
    g_ecx=effectsvc_word(g_esi+PC_FX_ATTACHMENT);
    player_flags(FK_TEST,bank,1,0);
    EFFECTSVC_INVOKE(f,0x42db4b,FC_ENTRY(fc_guest_effectbirth),g_ecx,g_esi,g_eax,0,g_edx);
    if (!g_eax) return;
    g_edx=fc_frame_low16(g_edx,effectsvc_half(g_esi+PC_FX_LIMIT));
    effectsvc_store16(g_eax+PC_FX_LIMIT,g_edx);
    if (!(uint8_t)g_ebx) return;
    g_edx=fc_frame_low8(g_edx,effectsvc_byte(g_eax+PC_FX_FLAGS)|FC_FX_DELAY_DONE);
    effectsvc_store8(g_eax+PC_FX_REPEATS,FC_FX_NO_REPEAT);
    effectsvc_store16(g_eax+PC_FX_POLICY,effectsvc_half(g_eax+PC_FX_POLICY)&0xf7ff);
    effectsvc_store16(g_eax+PC_FX_REPEAT_TIMER,0);
    effectsvc_store16(g_eax+PC_FX_DELAY,FC_FX_NO_DELAY);
    effectsvc_store8(g_eax+PC_FX_FLAGS,g_edx);
}

static void effect_defer_removal(uint32_t f) {
    g_eax=fc_frame_low8(g_eax,effectsvc_byte(g_esi+PC_FX_FLAGS));
    if (!(g_eax&FC_FX_REMOVE)) return;
    g_ecx=fc_frame_low8(g_ecx,effectsvc_byte(g_esi+PC_FX_REPEATS));
    int16_t delay=(int8_t)g_ecx<0?(int16_t)effectsvc_half(g_esi+PC_FX_DELAY):0;
    if (!fc_effect_may_defer((int8_t)g_ecx,delay)) return;
    g_eax=fc_frame_low8(g_eax,(g_eax&~FC_FX_REMOVE)|FC_FX_DEFER);
    effectsvc_store8(g_esi+PC_FX_FLAGS,g_eax);
    g_eax=effectsvc_word(g_esi+PC_FX_DEFINITION);
    if (effectsvc_byte(g_eax+PC_FX_DEF_KIND)!=FC_EFFECT_SPRITE) return;
    g_eax=effectsvc_word(g_esi+PC_FX_AUXILIARY);
    if (g_eax) {
        player_test(g_eax);
        EFFECTSVC_INVOKE(f,0x42dbaf,FC_ENTRY(fc_guest_spriteunlink),g_eax);
        effectsvc_store(g_esi+PC_FX_AUXILIARY,0);
    }
}

void fc_guest_effectperiod(void) {
    uint32_t sp=g_esp,f=sp-12;
    MEM32(f+8)=g_ecx;
    MEM32(f+4)=g_ebx;
    MEM32(f)=g_esi;
    g_esi=MEM32(sp+4);
    MEM8(f+8)=0;
    g_eax=fc_frame_low8(g_eax,effectsvc_byte(g_esi+PC_FX_FLAGS));
    if (!(g_eax&FC_FX_REMOVE)) {
        fc_frame_test8(g_eax,FC_FX_DEFER);
        if (g_eax&FC_FX_DEFER) {
            uint32_t repeats=effectsvc_byte(g_esi+PC_FX_REPEATS);
            uint32_t left=repeats==FC_FX_NO_REPEAT?0:effectsvc_half(g_esi+PC_FX_DELAY);
            fc_frame_cmp16(left,0);
            if (fc_effect_deferred_done(repeats,(int16_t)left)) {
                g_eax|=FC_FX_REMOVE;
                fc_frame_test8(g_eax,g_eax);
                effectsvc_store8(g_esi+PC_FX_FLAGS,g_eax);
            }
        }
        g_ecx=MEM32(sp+8);
        g_eax=f+8;
        EFFECTSVC_INVOKE(f,0x42db24,FC_ENTRY(fc_guest_effectage),g_esi,g_ecx,g_eax);
        g_ebx=fc_frame_low8(g_ebx,g_eax);
        g_eax=fc_frame_low8(g_eax,MEM8(f+8));
        if ((uint8_t)g_eax) effect_followup(f);
    }
    effect_defer_removal(f);
    g_eax=fc_frame_low8(g_eax,effectsvc_byte(g_esi+PC_FX_FLAGS));
    player_flags(FK_TEST,g_eax,FC_FX_REMOVE,0);
    g_eax&=FC_FX_REMOVE;
    g_esi=MEM32(f);
    g_ebx=MEM32(f+4);
    g_ecx=MEM32(f+8);
    g_esp=sp+4;
}

static void effect_request_now(uint32_t f) {
    g_edx=fc_frame_low8(g_edx,effectsvc_byte(PC_FX_INJURY_PUBLISH));
    g_eax=MEM32(f+32);
    g_ebx=MEM32(f+24);
    g_ecx=MEM32(f+16);
    EFFECTSVC_INVOKE(f,0x42e8cf,FC_ENTRY(fc_guest_effectattach),g_ecx,g_edi,g_esi,g_ebx,g_eax,g_edx);
    /* Direct requests pass even a null attachment to the constructor. */
    EFFECTSVC_INVOKE(f,0x42e8dd,FC_ENTRY(fc_guest_effectbirth),g_eax,0,g_edi,g_ebx,g_esi);
}
static void effect_enqueue(uint32_t f) {
    g_eax=MEM32(f+16);
    if (g_eax) {
        g_ecx=effectsvc_word(g_eax+PC_ACTOR_ID);
        if (g_ecx) {
            player_test(g_ecx);
            EFFECTSVC_INVOKE(f,0x42e8a9,FC_ENTRY(fc_guest_proximityqueue),g_edi,g_esi,g_eax,0);
        }
    }
    g_eax=0;
    player_test(0);
}
void fc_guest_effectrequest(void) {
    uint32_t sp=g_esp,f=sp-12;
    MEM32(f+8)=g_ebx;
    MEM32(f+4)=g_esi;
    g_esi=MEM32(sp+16);
    MEM32(f)=g_edi;
    g_edi=MEM32(sp+8);
    g_eax=fc_effect_bank_offset(g_esi,g_edi)/4;
    g_ecx=effectsvc_word(PC_FX_DEFINITIONS+4*g_eax);
    player_test(g_ecx);
    if (g_ecx) {
        EFFECTSVC_INVOKE(f,0x42e87d,FC_ENTRY(fc_guest_effectcontrol),g_edi,g_esi);
        uint32_t control=effectsvc_byte(g_eax);
        fc_frame_test8(control,(control&4)?1:4);
        if (fc_effect_queues(control)) effect_enqueue(f);
        else effect_request_now(f);
    } else g_eax=0;
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_ebx=MEM32(f+8);
    g_esp=sp+4;
}

void fc_guest_effectenter(void) {
    uint32_t sp=g_esp,f=sp-4;
    MEM32(f)=g_esi;
    g_esi=MEM32(sp+4);
    MEM32(f-4)=1;
    MEM32(f-8)=0;
    g_eax=effectsvc_word(g_esi+PC_FX_REQUEST_OVERRIDES);
    g_ecx=effectsvc_word(g_esi+PC_FX_REQUEST_BANK);
    g_edx=fc_frame_low8(g_edx,effectsvc_byte(g_esi+PC_FX_REQUEST_ID));
    MEM32(f-12)=g_eax;
    g_eax=effectsvc_word(g_esi+PC_FX_REQUEST_OWNER);
    MEM32(f-16)=g_ecx;
    MEM32(f-20)=g_edx;
    MEM32(f-24)=g_eax;
    effectsvc_call(0x42e7b9,FC_ENTRY(fc_guest_effectattach),f-28,6);
    player_test(g_eax);
    if (g_eax) {
        effectsvc_store(g_eax+PC_FX_LINK_REQUEST,g_esi);
        g_ecx=effectsvc_word(g_esi+PC_FX_REQUEST_BANK);
        g_edx=effectsvc_word(g_esi+PC_FX_REQUEST_OVERRIDES);
        uint32_t bank=g_ecx;
        g_ecx=fc_frame_low8(g_ecx,effectsvc_byte(g_esi+PC_FX_REQUEST_ID));
        EFFECTSVC_INVOKE(f,0x42e7d7,FC_ENTRY(fc_guest_effectbirth),g_eax,0,g_ecx,g_edx,bank);
        player_test(g_eax);
        if (g_eax) {
            uint32_t state=effectsvc_byte(g_esi+PC_FX_REQUEST_FLAGS)|1;
            fc_frame_test8(state,state);
            effectsvc_store8(g_esi+PC_FX_REQUEST_FLAGS,state);
        }
    }
    g_esi=MEM32(f);
    g_esp=sp+4;
}

void fc_guest_effectnotify(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+4)-100;
    if (!g_eax) {
        player_sub(100,100);
        g_edx=MEM32(sp+12);
        g_eax=MEM32(sp+8);
        EFFECTSVC_INVOKE(sp,0x42e444,FC_ENTRY(fc_guest_effectrequest),g_eax,g_edx,0,0,0);
    } else {
        player_flags(FK_DEC,g_eax,1,MEM32(sp+4)<100);
        if (!--g_eax) {
            /* Notification 101 masks the ID here. A direct cancellation
               compares its full argument with the stored byte. */
            g_eax=MEM32(sp+12);
            g_ecx=MEM32(sp+8);
            player_flags(FK_TEST,g_eax,255,0);
            g_eax&=255;
            EFFECTSVC_INVOKE(sp,0x42e42b,FC_ENTRY(fc_guest_effectremove),g_ecx,g_eax);
        }
    }
    g_esp=sp+4;
}

#include "rewrite_effect_cancel.h"

void fc_guest_effectremove(void) {
    static const PcEffectCancel by_id={
        FC_FX_CANCEL_BY_ID,effectsvc_word,effectsvc_byte,
        effectsvc_store,effectsvc_store8,effectsvc_call,
        .stop=0x42e4a0,.free_head=0x42e505,.free_after=0x42e4ee
    };
    uint32_t sp=g_esp,f=sp-20;
    MEM32(f+PC_CANCEL_PREVIOUS)=g_ecx;
    fc_frame_save(sp-4);
    g_ebp=MEM32(sp+4);
    pc_cancel_effects(&by_id,f);
    g_ecx=MEM32(f+PC_CANCEL_PREVIOUS);
    fc_frame_return(sp-4);
    g_esp=sp+4;
}

/* Only published instances are unlinked. Pending births are separate.
   Keep the predecessor when two consecutive entries are removed. */
void fc_guest_effectleave(void) {
    uint32_t sp=g_esp,f=sp-16;
    fc_frame_save(sp);
    g_ebp=MEM32(sp+4);
    for (g_ebx=PC_FX_ACTIVE;g_ebx<PC_FX_ACTIVE_END;g_ebx+=4) {
        g_eax=effectsvc_word(g_ebx);
        g_edi=0;
        while (g_eax) {
            g_ecx=effectsvc_word(g_eax+PC_FX_ATTACHMENT);
            g_esi=effectsvc_word(g_eax+PC_FX_NEXT);
            if (effectsvc_word(g_ecx+PC_FX_LINK_REQUEST)==g_ebp) {
                player_test(g_edi);
                effectsvc_store(g_edi?g_edi:g_ebx,g_esi);
                MEM32(f-4)=0;
                MEM32(f-8)=0;
                MEM32(f-12)=g_eax;
                MEM32(f-16)=FC_FX_METHOD_RELEASE;
                effectsvc_store(g_eax+PC_FX_NEXT,0);
                effectsvc_callback(0x42e826,g_eax+PC_FX_METHOD,f-20,4);
            } else g_edi=g_eax;
            g_eax=g_esi;
        }
    }
    g_eax=effectsvc_byte(g_ebp+PC_FX_REQUEST_FLAGS);
    fc_frame_test8(g_eax,254);
    g_eax&=254;
    effectsvc_store8(g_ebp+PC_FX_REQUEST_FLAGS,g_eax);
    fc_frame_return(sp);
}

/* Queue admission uses the cached centre of each active view, with
   Y fixed at zero. The first and second projections share a 3-word
   difference vector but have distinct live registers on re-entry. */
static void effect_first_delta(uint32_t f) {
    if (g_eax) {
        g_edx=effectsvc_word(g_eax+PC_ACTOR_X);
        g_ebx=MEM32(f+28);
        g_edx-=g_ebx;
        MEM32(f+16)=g_edx;
        g_eax=effectsvc_word(g_esi+PC_FX_REQUEST_OWNER);
        g_edx=MEM32(f+32);
        g_ecx=effectsvc_word(g_eax+PC_ACTOR_Y)-g_edx;
        MEM32(f+20)=g_ecx;
        g_edx=effectsvc_word(g_esi+PC_FX_REQUEST_OWNER);
        g_ecx=MEM32(f+36);
        g_eax=effectsvc_word(g_edx+PC_ACTOR_Z)-g_ecx;
        MEM32(f+24)=g_eax;
    } else {
        g_eax=effectsvc_word(g_esi+PC_FX_REQUEST_OVERRIDES);
        if (g_eax && (effectsvc_byte(g_eax+73)&4)) {
            g_ecx=effectsvc_word(g_eax+16);
            g_edx=MEM32(f+28);
            g_ecx-=g_edx;
            MEM32(f+16)=g_ecx;
            g_edx=effectsvc_word(g_esi+PC_FX_REQUEST_OVERRIDES);
            g_ecx=MEM32(f+32);
            g_eax=effectsvc_word(g_edx+20)-g_ecx;
            MEM32(f+20)=g_eax;
            g_ecx=effectsvc_word(g_esi+PC_FX_REQUEST_OVERRIDES);
            g_edx=effectsvc_word(g_ecx+24);
        } else {
            g_eax=effectsvc_word(g_edi+8);
            g_ebx=MEM32(f+28);
            g_edx=MEM32(f+32);
            g_eax-=g_ebx;
            MEM32(f+16)=g_eax;
            g_ecx=effectsvc_word(g_edi+12)-g_edx;
            MEM32(f+20)=g_ecx;
            g_edx=effectsvc_word(g_edi+16);
        }
        g_edx-=MEM32(f+36);
        MEM32(f+24)=g_edx;
    }
}
static void effect_second_delta(uint32_t f) {
    g_eax=effectsvc_word(g_esi+PC_FX_REQUEST_OWNER);
    if (g_eax) {
        g_ecx=effectsvc_word(g_eax+PC_ACTOR_X);
        g_edx=MEM32(f+40);
        g_ecx-=g_edx;
        MEM32(f+16)=g_ecx;
        g_edx=effectsvc_word(g_esi+PC_FX_REQUEST_OWNER);
        g_ecx=MEM32(f+44);
        g_eax=effectsvc_word(g_edx+PC_ACTOR_Y)-g_ecx;
        MEM32(f+20)=g_eax;
        g_ecx=effectsvc_word(g_esi+PC_FX_REQUEST_OWNER);
        g_eax=MEM32(f+48);
        g_edx=effectsvc_word(g_ecx+PC_ACTOR_Z);
        player_sub(g_edx,g_eax);
        g_edx-=g_eax;
        MEM32(f+24)=g_edx;
    } else {
        g_eax=effectsvc_word(g_esi+PC_FX_REQUEST_OVERRIDES);
        if (g_eax && (effectsvc_byte(g_eax+73)&4)) {
            g_eax=effectsvc_word(g_eax+16);
            g_edx=MEM32(f+40);
            g_eax-=g_edx;
            MEM32(f+16)=g_eax;
            g_ecx=effectsvc_word(g_esi+PC_FX_REQUEST_OVERRIDES);
            g_edx=effectsvc_word(g_ecx+20);
            g_ecx=MEM32(f+44);
            g_edx-=g_ecx;
            MEM32(f+20)=g_edx;
            g_eax=effectsvc_word(g_esi+PC_FX_REQUEST_OVERRIDES);
            g_ecx=effectsvc_word(g_eax+24);
        } else {
            g_edx=effectsvc_word(g_edi+8);
            g_eax=MEM32(f+40);
            g_ecx=MEM32(f+44);
            g_edx-=g_eax;
            MEM32(f+16)=g_edx;
            g_eax=effectsvc_word(g_edi+12)-g_ecx;
            MEM32(f+20)=g_eax;
            g_ecx=effectsvc_word(g_edi+16);
        }
        player_sub(g_ecx,MEM32(f+48));
        g_ecx-=MEM32(f+48);
        MEM32(f+24)=g_ecx;
    }
}

/* A missing definition advances the cursor without changing the saved
   predecessor. Keep that distinction on removal of the following node. */
static int effect_load_request(uint32_t f) {
    g_eax=effectsvc_word(g_esi+PC_FX_REQUEST_BANK)<<8;
    g_edx=effectsvc_byte(g_esi+PC_FX_REQUEST_ID);
    g_ebp=effectsvc_word(g_esi+PC_FX_REQUEST_NEXT);
    g_edx+=g_eax;
    g_edi=effectsvc_word(PC_FX_DEFINITIONS+4*g_edx);
    if (!g_edi) return 0;
    g_eax=effectsvc_word(g_esi+PC_FX_REQUEST_OWNER);
    if (g_eax) {
        g_ecx=effectsvc_word(g_eax+PC_ACTOR_ID);
        g_edx=effectsvc_word(g_esi+PC_FX_REQUEST_OWNER_ID);
        if (g_ecx!=g_edx) {
            player_test(g_ebx);
            effectsvc_store(g_ebx?g_ebx:PC_FX_PROXIMITY,g_ebp);
            MEM32(f-4)=g_esi;
            effectsvc_store(g_esi+PC_FX_REQUEST_NEXT,0);
            effectsvc_call(g_ebx?0x42e5ea:0x42e604,FC_ENTRY(fc_guest_poolfree),f-8,1);
            return 0;
        }
    }
    effect_first_delta(f);
    return 1;
}

static void effect_first_range(uint32_t f) {
    g_eax=f+16;
    g_ebx=fc_frame_low8(g_ebx,0);
    fc_frame_test8(0,0);
    EFFECTSVC_INVOKE(f,0x42e6a2,FC_ENTRY(fc_guest_length),g_eax);
    if (fc_effect_within_range(g_eax)) g_ebx|=1;
}
static void effect_switch_request(uint32_t f) {
    int active=effectsvc_byte(g_esi+PC_FX_REQUEST_FLAGS)&1;
    int near=(uint8_t)g_ebx!=0;
    if (active!=near) {
        fc_frame_test8(g_ebx,g_ebx);
        if (active) {
            EFFECTSVC_INVOKE(f,0x42e76e,FC_ENTRY(fc_guest_effectleave),g_esi);
        } else {
            EFFECTSVC_INVOKE(f,0x42e77a,FC_ENTRY(fc_guest_effectenter),g_esi);
        }
    }
    g_ebx=g_esi;
}

static void effect_proximity_loop(uint32_t f,unsigned entry) {
    /* The shared return at 42e77f arrives with the argument still on the
       stack. Deactivation jumps here and activation returns here. */
    switch (entry) {
    case 1:
        g_edx-=MEM32(f+36);
        MEM32(f+24)=g_edx;
        goto first;
    case 2:goto first;
    case 3:
        player_sub(g_ecx,MEM32(f+48));
        g_ecx-=MEM32(f+48);
        MEM32(f+24)=g_ecx;
        goto second;
    case 4:goto second;
    case 5:
        player_add(f-4,4);
        g_ebx=g_esi;
        goto advance;
    case 6:goto advance;
    }
    for (;;) {
        if (!effect_load_request(f)) goto advance;
first:
        effect_first_range(f);
        if ((int32_t)effectsvc_word(PC_PLAYER_COUNT)>1) {
            effect_second_delta(f);
second:
            g_edx=f+16;
            EFFECTSVC_INVOKE(f,0x42e752,FC_ENTRY(fc_guest_length),g_edx);
            if (fc_effect_within_range(g_eax)) g_ebx=fc_frame_low8(g_ebx,1);
        }
        effect_switch_request(f);
advance:
        g_esi=g_ebp;
        if (!g_esi) break;
    }
}
static void effect_end_proximity(uint32_t f) {
    player_add(f+16,36);
    fc_frame_return(f+16);
    g_esp=f+56;
}
static void effect_resume_proximity(unsigned entry) {
    uint32_t f=g_esp+(entry==5?4:0);
    effect_proximity_loop(f,entry);
    effect_end_proximity(f);
}
void fc_guest_effectnear(void) {
    uint32_t f=g_esp-52;
    g_eax=f+28;
    fc_frame_save(f+16);
    g_ebx=0;
    player_test(0);
    EFFECTSVC_INVOKE(f,0x42e57f,FC_ENTRY(fc_guest_effectcenter),0,g_eax);
    g_eax=effectsvc_word(PC_PLAYER_COUNT);
    if ((int32_t)g_eax>1) {
        player_sub(g_eax,1);
        g_ecx=f+40;
        EFFECTSVC_INVOKE(f,0x42e598,FC_ENTRY(fc_guest_effectcenter),1,g_ecx);
    }
    g_esi=effectsvc_word(PC_FX_PROXIMITY);
    if (g_esi) effect_proximity_loop(f,0);
    effect_end_proximity(f);
}
void fc_guest_resume_effectnear_0(void) { effect_resume_proximity(0); }
void fc_guest_resume_effectnear_1(void) { effect_resume_proximity(1); }
void fc_guest_resume_effectnear_2(void) { effect_resume_proximity(2); }
void fc_guest_resume_effectnear_3(void) { effect_resume_proximity(3); }
void fc_guest_resume_effectnear_4(void) { effect_resume_proximity(4); }
void fc_guest_resume_effectnear_5(void) { effect_resume_proximity(5); }
void fc_guest_resume_effectnear_6(void) { effect_resume_proximity(6); }

/* The shared entry points use a single live stack frame. External
   arguments come after four saved registers and 88 bytes of work. */
enum {
    BIRTH_WIDTH=18, BIRTH_LINK=20, BIRTH_SELECTOR=24, BIRTH_DEFINITION=28,
    BIRTH_DELTA=32, BIRTH_VIEW=44, BIRTH_POSE=56,
    BIRTH_ATTACHMENT=108, BIRTH_PARENT=112, BIRTH_CODE=116, BIRTH_CONTEXT=120,
    BIRTH_BANK=124
};

static void effect_birth_pose(uint32_t f) {
    g_edi=MEM32(f+BIRTH_ATTACHMENT);
    player_test(g_edi);
    if (g_edi) {
        g_edx=effectsvc_word(g_edi+52);
        MEM32(f+BIRTH_LINK)=g_edx;
    } else MEM32(f+BIRTH_LINK)=0;
    g_eax=MEM32(f+BIRTH_CONTEXT);
    g_ecx=MEM32(f+BIRTH_PARENT);
    g_edx=f+BIRTH_POSE;
    EFFECTSVC_INVOKE(f,0x42d083,FC_ENTRY(fc_guest_socketrefresh),g_esi,g_ecx,g_edi,g_eax,g_edx,f+BIRTH_WIDTH,f+BIRTH_SELECTOR);
    g_eax=fc_frame_low8(g_eax,effectsvc_byte(g_esi+30));
    g_ecx=fc_frame_low16(g_ecx,effectsvc_half(g_esi+50));
    g_edx=MEM32(f+BIRTH_LINK);
    EFFECTSVC_INVOKE(f,0x42d0a1,FC_ENTRY(fc_guest_effectanchor),g_edx,g_ecx,g_eax,0,g_edi,f+BIRTH_POSE);
    g_ebx=g_eax;
}

static int effect_birth_eligible(uint32_t f) {
    g_eax=MEM32(f+BIRTH_CODE);
    EFFECTSVC_INVOKE(f,0x42d0b1,FC_ENTRY(fc_guest_effectcontrol),g_eax,g_ebp);
    g_ecx=fc_frame_low8(g_ecx,effectsvc_byte(g_eax));
    if (g_ecx&5) return 1;
    g_eax=effectsvc_word(PC_PLAYER_COUNT);
    g_ebp=0;
    MEM8(f+17)=0;
    player_test(g_eax);
    while ((int32_t)g_ebp<(int32_t)g_eax) {
        g_ecx=f+BIRTH_VIEW;
        EFFECTSVC_INVOKE(f,0x42d0d6,FC_ENTRY(fc_guest_effectcenter),g_ebp,g_ecx);
        g_edx=effectsvc_word(g_ebx+36)-MEM32(f+BIRTH_VIEW);
        g_eax=effectsvc_word(g_ebx+40)-MEM32(f+BIRTH_VIEW+4);
        MEM32(f+BIRTH_DELTA)=g_edx;
        g_ecx=effectsvc_word(g_ebx+44);
        player_sub(g_ecx,MEM32(f+BIRTH_VIEW+8));
        g_ecx-=MEM32(f+BIRTH_VIEW+8);
        g_edx=f+BIRTH_DELTA;
        MEM32(f+BIRTH_DELTA+4)=g_eax;
        MEM32(f+BIRTH_DELTA+8)=g_ecx;
        EFFECTSVC_INVOKE(f,0x42d10a,FC_ENTRY(fc_guest_length),g_edx);
        if (fc_effect_within_range(g_eax)) MEM8(f+17)=1;
        g_eax=effectsvc_word(PC_PLAYER_COUNT);
        ++g_ebp;
        player_sub(g_ebp,g_eax);
    }
    g_eax=fc_frame_low8(g_eax,MEM8(f+17));
    return (uint8_t)g_eax!=0;
}

static void effect_construct(uint32_t f,enum FcEffectBucket bucket) {
    switch (bucket) {
    case FC_BUCKET_RIBBON:EFFECTSVC_INVOKE(f,0x42d18a,FC_ENTRY(fc_guest_ribbonanchor),g_esi);break;
    case FC_BUCKET_STRAND:EFFECTSVC_INVOKE(f,0x42d197,FC_ENTRY(fc_guest_strandcreate),g_esi);break;
    case FC_BUCKET_GLOW:EFFECTSVC_INVOKE(f,0x42d156,FC_ENTRY(fc_guest_glowcreate),g_esi);break;
    case FC_BUCKET_PIECES:EFFECTSVC_INVOKE(f,0x42d17d,FC_ENTRY(fc_guest_pieceinit),g_esi);break;
    case FC_BUCKET_RING:EFFECTSVC_INVOKE(f,0x42d163,FC_ENTRY(fc_guest_ringinit),g_esi);break;
    case FC_BUCKET_SPRITE:EFFECTSVC_INVOKE(f,0x42d149,FC_ENTRY(fc_guest_spriteowner),g_esi);break;
    case FC_BUCKET_CLOUD:EFFECTSVC_INVOKE(f,0x42d170,FC_ENTRY(fc_guest_cloudcreate),g_esi);break;
    default:g_ebp=0;return;
    }
    g_ebp=g_eax;
}

static int effect_bind_instance(uint32_t f) {
    if (!g_ebp) return 0;
    player_test(g_ebp);
    g_eax=MEM32(f+BIRTH_CODE);
    effectsvc_store(g_ebp+PC_FX_DEFINITION,g_esi);
    g_esi=MEM32(f+BIRTH_BANK);
    EFFECTSVC_INVOKE(f,0x42d1bb,FC_ENTRY(fc_guest_effectmode),g_ebp,g_eax,g_esi);
    if (g_esi==1) effectsvc_store8(g_ebp+PC_FX_MODE,effectsvc_byte(g_ebp+PC_FX_MODE)|FC_FX_MODE_BANK);
    effectsvc_store(g_ebp+PC_FX_ATTACHMENT,g_edi);
    if (g_edi) {
        effectsvc_store16(g_edi+PC_FX_LINK_COUNT,effectsvc_half(g_edi+PC_FX_LINK_COUNT)+1);
        if (!(effectsvc_byte(g_ebp+PC_FX_MODE)&FC_FX_MODE_STOP))
            effectsvc_store16(g_edi+PC_FX_LINK_RETAINED,effectsvc_half(g_edi+PC_FX_LINK_RETAINED)+1);
    }
    g_eax=MEM32(f+BIRTH_LINK);
    player_test(g_eax);
    if (g_eax) {
        g_ecx=MEM32(f+BIRTH_SELECTOR);
        EFFECTSVC_INVOKE(f,0x42d1f0,FC_ENTRY(fc_guest_effectselector),g_eax,g_ecx);
        fc_frame_test8(g_eax,g_eax);
        if (!(uint8_t)g_eax) MEM8(f+BIRTH_SELECTOR)=255;
    }
    g_edx=fc_frame_low8(g_edx,MEM8(f+BIRTH_SELECTOR));
    g_edi=g_ebp+PC_FX_POSE;
    g_esi=f+BIRTH_POSE;
    effectsvc_store8(g_ebp+PC_FX_SELECTOR,g_edx);
    MEM32(f-4)=0;
    effect_copy_words(g_edi,g_esi,12);
    g_edi+=48;
    g_esi+=48;
    g_ecx=MEM32(f+BIRTH_CONTEXT);
    g_eax=fc_frame_low16(g_eax,MEM16(f+BIRTH_WIDTH));
    MEM32(f-8)=g_ecx;
    MEM32(f-12)=g_ebp;
    MEM32(f-16)=FC_FX_METHOD_START;
    effectsvc_store16(g_ebp+PC_FX_WIDTH,g_eax);
    effectsvc_callback(0x42d229,g_ebp+PC_FX_METHOD,f-20,4);
    if (g_eax) return 1;
    player_test(0);
    effect_method(f,0x42d238,g_ebp+PC_FX_METHOD,FC_FX_METHOD_RELEASE,g_ebp,0,0);
    return 0;
}

/* Retain the three measured distance calls and their original order.
   The player-specific call sites and live registers differ. */
static void effect_shake_first(uint32_t f) {
    g_edi=effectsvc_word(g_ebx+36);
    g_eax=effectsvc_word(PC_PLAYER_ACTORS);
    g_edx=effectsvc_word(g_eax+80)-g_edi;
    MEM32(f+BIRTH_DELTA)=g_edx;
    g_ecx=effectsvc_word(g_eax+84);
    g_ecx-=effectsvc_word(g_ebx+40);
    MEM32(f+BIRTH_DELTA+4)=g_ecx;
    g_edx=effectsvc_word(g_eax+88);
    g_eax=effectsvc_word(g_ebx+44);
    player_sub(g_edx,g_eax);
    g_edx-=g_eax;
    g_eax=f+BIRTH_DELTA;
    MEM32(f+BIRTH_DELTA+8)=g_edx;
    EFFECTSVC_INVOKE(f,0x42d298,FC_ENTRY(fc_guest_distance3),g_eax);
    g_ecx=f+BIRTH_DELTA;
    g_edi=fc_shift_signed(g_eax,31);
    player_shift(g_edi,(g_eax>>30)&1);
    EFFECTSVC_INVOKE(f,0x42d2aa,FC_ENTRY(fc_guest_distance3),g_ecx);
    g_edx=f+BIRTH_DELTA;
    player_add(g_edi,g_eax);
    g_edi+=g_eax;
    EFFECTSVC_INVOKE(f,0x42d2b9,FC_ENTRY(fc_guest_distance3),g_edx);
    g_eax=fc_shift_signed(g_eax,31);
    g_edi^=g_eax;
    if (fc_effect_within_range(g_edi)) {
        player_sub(g_edi,0x20000);
        g_eax=effectsvc_word(PC_PLAYER_ACTORS);
        EFFECTSVC_INVOKE(f,0x42d2d5,FC_ENTRY(fc_guest_viewshake),g_eax,g_esi);
    }
}
static void effect_shake_second(uint32_t f) {
    g_eax=effectsvc_word(PC_PLAYER_ACTORS+4);
    g_edx=effectsvc_word(g_ebx+36);
    g_edi=effectsvc_word(g_ebx+40);
    g_ecx=effectsvc_word(g_eax+80)-g_edx;
    MEM32(f+BIRTH_DELTA)=g_ecx;
    g_edx=effectsvc_word(g_eax+84)-g_edi;
    g_ecx=effectsvc_word(g_ebx+44);
    MEM32(f+BIRTH_DELTA+4)=g_edx;
    g_eax=effectsvc_word(g_eax+88);
    player_sub(g_eax,g_ecx);
    g_eax-=g_ecx;
    g_ecx=f+BIRTH_DELTA;
    MEM32(f+BIRTH_DELTA+8)=g_eax;
    EFFECTSVC_INVOKE(f,0x42d314,FC_ENTRY(fc_guest_distance3),g_ecx);
    g_edx=f+BIRTH_DELTA;
    g_edi=fc_shift_signed(g_eax,31);
    player_shift(g_edi,(g_eax>>30)&1);
    EFFECTSVC_INVOKE(f,0x42d326,FC_ENTRY(fc_guest_distance3),g_edx);
    player_add(g_edi,g_eax);
    g_edi+=g_eax;
    g_eax=f+BIRTH_DELTA;
    EFFECTSVC_INVOKE(f,0x42d335,FC_ENTRY(fc_guest_distance3),g_eax);
    g_eax=fc_shift_signed(g_eax,31);
    g_edi^=g_eax;
    if (fc_effect_within_range(g_edi)) {
        player_sub(g_edi,0x20000);
        g_ecx=effectsvc_word(PC_PLAYER_ACTORS+4);
        EFFECTSVC_INVOKE(f,0x42d352,FC_ENTRY(fc_guest_viewshake),g_ecx,g_esi);
    }
}
static void effect_dispatch_birth(uint32_t f) {
    g_eax=fc_frame_low16(g_eax,effectsvc_half(g_ebp+26));
    if (g_eax&0x2010) {
        g_esi=(g_eax&0x2000)?1000:300;
        effect_shake_first(f);
        if ((int32_t)effectsvc_word(PC_PLAYER_COUNT)>1) effect_shake_second(f);
    }
    uint32_t policy=effectsvc_byte(g_ebp+26);
    if (policy&32) {
        g_edx=g_ebx+36;
        fc_frame_test8(policy,32);
        EFFECTSVC_INVOKE(f,0x42d364,FC_ENTRY(fc_guest_flashrange),g_edx);
    }
    g_ecx=effectsvc_word(g_ebp+32);
    g_eax=fc_frame_low16(g_eax,effectsvc_half(g_ecx+46));
    if ((uint16_t)g_eax) {
        g_ecx=fc_frame_low16(g_ecx,effectsvc_half(g_ecx+48));
        if ((int16_t)g_ecx>0) {
            g_edx=effectsvc_word(0x4a2cb4);
            g_eax&=65535;
            g_ecx=(uint32_t)(int16_t)g_ecx;
            player_add(g_ebx,36);
            g_ebx+=36;
            EFFECTSVC_INVOKE(f,0x42d396,FC_ENTRY(fc_guest_effectarea),g_ebx,g_eax,g_ecx,g_edx);
        } else {
            player_flags(FK_NARROW(FK_TEST,16),g_ecx<<16,g_ecx<<16,0);
            effect_method(f,0x42d3a4,g_ebp+PC_FX_METHOD,9,g_ebp,0,0);
        }
    }
}

static void effect_both_listeners(uint32_t f) {
    g_esi=effectsvc_word(PC_PLAYER_ACTORS);
    if (g_eax) {
        g_ecx=effectsvc_word(g_eax+40);
        g_edx=g_ecx-effectsvc_word(g_esi+80);
        MEM32(f+BIRTH_DELTA)=g_edx;
        g_edx=effectsvc_word(g_eax+44);
        g_eax=effectsvc_word(g_eax+48);
        MEM32(f+BIRTH_DELTA+4)=g_edx-effectsvc_word(g_esi+84);
        g_edi=g_eax-effectsvc_word(g_esi+88);
        g_esi=effectsvc_word(PC_PLAYER_ACTORS+4);
        MEM32(f+BIRTH_DELTA+8)=g_edi;
        g_ecx-=effectsvc_word(g_esi+80);
        MEM32(f+BIRTH_VIEW)=g_ecx;
        g_edi=effectsvc_word(g_esi+84);
        g_edx-=g_edi;
        MEM32(f+BIRTH_VIEW+4)=g_edx;
        g_ecx=effectsvc_word(g_esi+88);
        player_sub(g_eax,g_ecx);
        g_eax-=g_ecx;
        MEM32(f+BIRTH_VIEW+8)=g_eax;
    } else {
        g_eax=effectsvc_word(g_ebp+88);
        g_ecx=g_eax-effectsvc_word(g_esi+80);
        MEM32(f+BIRTH_DELTA)=g_ecx;
        g_ecx=effectsvc_word(g_ebp+92);
        g_edi=effectsvc_word(g_esi+84);
        g_edx=g_ecx-g_edi;
        MEM32(f+BIRTH_DELTA+4)=g_edx;
        g_edx=effectsvc_word(g_ebp+96);
        g_edi=g_edx-effectsvc_word(g_esi+88);
        g_esi=effectsvc_word(PC_PLAYER_ACTORS+4);
        MEM32(f+BIRTH_DELTA+8)=g_edi;
        g_eax-=effectsvc_word(g_esi+80);
        MEM32(f+BIRTH_VIEW)=g_eax;
        g_edi=effectsvc_word(g_esi+84);
        g_ecx-=g_edi;
        MEM32(f+BIRTH_VIEW+4)=g_ecx;
        g_eax=effectsvc_word(g_esi+88);
        player_sub(g_edx,g_eax);
        g_edx-=g_eax;
        MEM32(f+BIRTH_VIEW+8)=g_edx;
    }
}

static void effect_split_cue(uint32_t f) {
    g_eax=f+BIRTH_DELTA;
    EFFECTSVC_INVOKE(f,0x42d4a2,FC_ENTRY(fc_guest_distance3),g_eax);
    g_ecx=f+BIRTH_VIEW;
    g_esi=g_eax;
    EFFECTSVC_INVOKE(f,0x42d4b1,FC_ENTRY(fc_guest_distance3),g_ecx);
    /* The later PC player-two call would require
       0x20000 <= first < second < 0x20000. */
    if (fc_effect_first_listener(g_esi,g_eax)) {
        g_edx=effectsvc_word(PC_PLAYER_ACTORS);
        player_test(0);
        g_eax=effectsvc_byte(g_ebp+17);
        EFFECTSVC_INVOKE(f,0x42d4d6,FC_ENTRY(fc_guest_soundevent),g_eax,g_edx);
    }
}

static void effect_one_listener(uint32_t f) {
    if (g_eax) {
        g_ecx=effectsvc_word(PC_PLAYER_ACTORS);
        g_edx=effectsvc_word(g_eax+40);
        g_edx-=effectsvc_word(g_ecx+80);
        MEM32(f+BIRTH_DELTA)=g_edx;
        g_edx=effectsvc_word(g_eax+44);
        g_esi=effectsvc_word(g_ecx+84);
        g_eax=effectsvc_word(g_eax+48);
        g_edx-=g_esi;
        MEM32(f+BIRTH_DELTA+4)=g_edx;
        g_edx=effectsvc_word(g_ecx+88);
        player_sub(g_eax,g_edx);
        g_eax-=g_edx;
        MEM32(f+BIRTH_DELTA+8)=g_eax;
    } else {
        g_eax=effectsvc_word(PC_PLAYER_ACTORS);
        g_ecx=effectsvc_word(g_ebp+88);
        g_edx=effectsvc_word(g_ebp+92);
        g_ecx-=effectsvc_word(g_eax+80);
        MEM32(f+BIRTH_DELTA)=g_ecx;
        g_esi=effectsvc_word(g_eax+84);
        g_ecx=effectsvc_word(g_ebp+96);
        g_edx-=g_esi;
        MEM32(f+BIRTH_DELTA+4)=g_edx;
        g_edx=effectsvc_word(g_eax+88);
        player_sub(g_ecx,g_edx);
        g_ecx-=g_edx;
        MEM32(f+BIRTH_DELTA+8)=g_ecx;
    }
}

static void effect_single_cue(uint32_t f) {
    g_edx=f+BIRTH_DELTA;
    EFFECTSVC_INVOKE(f,0x42d562,FC_ENTRY(fc_guest_distance3),g_edx);
    if (fc_effect_within_range(g_eax)) {
        g_eax=effectsvc_word(PC_PLAYER_ACTORS);
        player_test(0);
        g_ecx=effectsvc_byte(g_ebp+17);
        EFFECTSVC_INVOKE(f,0x42d57d,FC_ENTRY(fc_guest_soundevent),g_ecx,g_eax);
    }
}
static void effect_spatial_cue(uint32_t f) {
    player_flags(FK_TEST,g_ecx,255,0);
    g_ecx&=255;
    MEM32(f-12)=g_eax;
    MEM32(f-16)=g_ecx;
    effectsvc_call(0x42d5a5,FC_ENTRY(fc_guest_soundpoint),f-20,4);
}

static void effect_birth_cue(uint32_t f) {
    g_ebx=fc_frame_low8(g_ebx,MEM8(f+BIRTH_CODE));
    if (fc_effect_local_cue(g_ebx)) {
        if ((int32_t)effectsvc_word(PC_PLAYER_COUNT)>1) {
            effect_both_listeners(f);
            effect_split_cue(f);
        } else {
            effect_one_listener(f);
            effect_single_cue(f);
        }
    } else {
        uint32_t source=g_eax?g_eax+40:g_ebp+88;
        MEM32(f-4)=UINT32_MAX;
        g_edx=effectsvc_word(source+8);
        g_eax=effectsvc_word(source);
        MEM32(f-8)=g_edx;
        effect_spatial_cue(f);
    }
}

static void effect_birth_successor(uint32_t f) {
    g_edx=MEM32(f+BIRTH_ATTACHMENT);
    if (g_edx && (effectsvc_byte(g_ebp+PC_FX_POLICY)&64)) {
        effectsvc_store8(g_edx+PC_FX_LINK_FLAGS,effectsvc_byte(g_edx+PC_FX_LINK_FLAGS)|8);
    }
    g_eax=MEM32(f+BIRTH_PARENT);
    if (g_eax) {
        g_ecx=effectsvc_word(g_eax+PC_FX_DEFINITION);
        if (effectsvc_byte(g_ecx+PC_FX_DEF_ID)==(uint8_t)g_ebx) {
            g_ecx=fc_frame_low8(g_ecx,effectsvc_byte(g_eax+PC_FX_SUCCESSOR));
            if (!(uint8_t)g_ecx) return;
        }
    }
    g_ecx=MEM32(f+BIRTH_DEFINITION);
    g_eax=effectsvc_word(g_ecx+PC_FX_DEF_DELAY);
    if (g_eax) return;
    g_eax=effectsvc_byte(g_ecx+PC_FX_DEF_SUCCESSOR);
    if (!g_eax) return;
    uint32_t policy=effectsvc_byte(g_ecx+PC_FX_DEF_POLICY_HIGH);
    if (policy&FC_FX_AT_LAST_REPEAT) return;
    fc_frame_test8(policy,FC_FX_AT_LAST_REPEAT);
    g_ecx=MEM32(f+BIRTH_BANK);
    EFFECTSVC_INVOKE(f,0x42d5fe,FC_ENTRY(fc_guest_effectbirth),g_edx,g_ebp,g_eax,0,g_ecx);
    /* Consume the successor after the nested call, even on failure. */
    g_eax=fc_frame_low8(g_eax,effectsvc_byte(g_ebp+PC_FX_FLAGS)|FC_FX_DELAY_DONE);
    effectsvc_store8(g_ebp+PC_FX_SUCCESSOR,0);
    effectsvc_store8(g_ebp+PC_FX_FLAGS,g_eax);
}

static void effect_birth_publish(uint32_t f) {
    g_edx=effectsvc_word(PC_FX_NEWEST);
    effectsvc_store(g_ebp,g_edx);
    effectsvc_store(PC_FX_NEWEST,g_ebp);
    g_ecx=fc_frame_low8(g_ecx,effectsvc_byte(g_ebp+PC_FX_CUE));
    if ((uint8_t)g_ecx) {
        g_eax=effectsvc_word(g_ebp+PC_FX_ATTACHMENT);
        if (g_eax) g_eax=effectsvc_word(g_eax+PC_FX_LINK_SOURCE);
        effect_birth_cue(f);
    } else g_ebx=fc_frame_low8(g_ebx,MEM8(f+BIRTH_CODE));
}
static void effect_birth_return(uint32_t f,uint32_t result) {
    g_eax=result;
    fc_frame_return(f+16);
    player_add(f+16,88);
    g_esp=f+108;
}
static void effect_birth_bound(uint32_t f) {
    if (!effect_bind_instance(f)) {
        effect_birth_return(f,0);
        return;
    }
    effect_dispatch_birth(f);
    effect_birth_publish(f);
    effect_birth_successor(f);
    effect_birth_return(f,g_ebp);
}

void fc_guest_effectbirth(void) {
    uint32_t f=g_esp-104;
    fc_frame_save(f+16);
    g_ebp=MEM32(f+BIRTH_BANK);
    g_ecx=MEM8(f+BIRTH_CODE);
    g_eax=(g_ebp<<8)+g_ecx;
    g_esi=effectsvc_word(PC_FX_DEFINITIONS+4*g_eax);
    MEM32(f+BIRTH_DEFINITION)=g_esi;
    if (g_esi) {
        effect_birth_pose(f);
        if (effect_birth_eligible(f)) {
            unsigned kind=effectsvc_byte(g_esi+PC_FX_DEF_KIND);
            g_eax=kind-FC_EFFECT_RIBBON;
            player_sub(g_eax,FC_EFFECT_LAST_SLOT);
            if (g_eax<=FC_EFFECT_LAST_SLOT) FC_SWITCH(0x42d628+g_eax*4);
            effect_construct(f,fc_effect_route(kind).bucket);
            effect_birth_bound(f);
            return;
        }
    }
    effect_birth_return(f,0);
}

static void effect_resume_constructor(enum FcEffectBucket bucket) {
    uint32_t f=g_esp;
    effect_construct(f,bucket);
    effect_birth_bound(f);
}
static void effect_resume_cue(unsigned entry) {
    uint32_t f=g_esp;
    switch (entry) {
    case 9:
        f+=16;
        player_add(g_esp,16);
        effect_birth_publish(f);
        break;
    case 10:effect_birth_cue(f);break;
    case 11:effect_split_cue(f);break;
    case 12:effect_single_cue(f);break;
    case 13:
        f+=8;
        effect_spatial_cue(f);
        break;
    }
    effect_birth_successor(f);
    effect_birth_return(f,g_ebp);
}
void fc_guest_resume_effectbirth_0(void) { effect_resume_constructor(FC_BUCKET_SPRITE); }
void fc_guest_resume_effectbirth_1(void) { effect_resume_constructor(FC_BUCKET_GLOW); }
void fc_guest_resume_effectbirth_2(void) { effect_resume_constructor(FC_BUCKET_RING); }
void fc_guest_resume_effectbirth_3(void) { effect_resume_constructor(FC_BUCKET_CLOUD); }
void fc_guest_resume_effectbirth_4(void) { effect_resume_constructor(FC_BUCKET_PIECES); }
void fc_guest_resume_effectbirth_5(void) { effect_resume_constructor(FC_BUCKET_RIBBON); }
void fc_guest_resume_effectbirth_6(void) { effect_resume_constructor(FC_BUCKET_STRAND); }
void fc_guest_resume_effectbirth_7(void) { effect_resume_constructor(FC_BUCKET_UNKNOWN); }
void fc_guest_resume_effectbirth_8(void) { effect_birth_bound(g_esp); }
void fc_guest_resume_effectbirth_9(void) { effect_resume_cue(9); }
void fc_guest_resume_effectbirth_10(void) { effect_resume_cue(10); }
void fc_guest_resume_effectbirth_11(void) { effect_resume_cue(11); }
void fc_guest_resume_effectbirth_12(void) { effect_resume_cue(12); }
void fc_guest_resume_effectbirth_13(void) { effect_resume_cue(13); }
void fc_guest_resume_effectbirth_14(void) { effect_resume_cue(14); }
