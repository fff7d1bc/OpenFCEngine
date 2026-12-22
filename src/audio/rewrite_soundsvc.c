/* PC sound service boundary. The game clock owns admission and
   retirement. Actual starts, control changes, releases and streaming remain
   separate calls, including when a voice is reused or a start fails. */
#include "native_soundsvc.h"
#include "native_voices.h"
#include "rewrite_voice_layout.h"
#include "math/native_vector.h"
#include "rewrite_soundsvc_frame.h"

enum {
    SVC_AUDIO=0x4a1d3c, SVC_GATE=0x4a1484, SVC_DUCK=0x4a1d24,
    SVC_IGNORED=0x48b7d0, SVC_NOW=0x511e54, SVC_PREVIOUS=0x4a1d40,
    SVC_PLAYER_COUNT=0x511f50, SVC_VIEW=0x511f54, SVC_SELECTED=0x511fa0,
    SVC_PLAYERS=0x511fd0, SVC_TRANSIENT=0x4a1d1c, SVC_SPATIAL=0x4a1558
};

static inline uint32_t svc_stack_i8(uint32_t p) {
    return (uint32_t)(int8_t)MEM8(p);
}

/* A free row carries the owner sentinel. For an owned row the query
   tests its priority, even when the voice budget left it waiting. */
void fc_guest_sound_row_has_priority(void) {
    g_ecx=MEM32(g_esp+8);
    g_eax=fc_frame_low8(g_eax,0);
    player_test(g_ecx);
    if ((int32_t)g_ecx>=0) {
        g_edx=3*g_ecx;
        g_ecx*=PC_ASSOC_BYTES;
        uint32_t owner=soundsvc_word(PC_ASSOC_TABLE+g_ecx+PC_ASSOC_OWNER);
        player_sub(owner,UINT32_MAX);
        if (owner!=UINT32_MAX) {
            g_edx=soundsvc_word(PC_ASSOC_TABLE+g_ecx+PC_ASSOC_PRIORITY);
            player_test(g_edx);
            g_eax|=g_edx!=0;
        }
    }
    g_esp+=4;
}

void fc_guest_soundreserve(void) {
    SOUNDSVC_INVOKE(g_esp,0x433b1b,FC_ENTRY(fc_guest_voice_alloc),127,10,2,FC_SOUND_UNASSIGNED);
    g_esp+=4;
}

void fc_guest_soundfind(void) {
    uint32_t sp=g_esp,group=MEM32(sp+4);
    MEM32(sp-4)=g_esi;
    g_ecx=PC_SOUND_DESCRIPTORS+PC_SAMPLE_GROUP;
    /* A zero voice limit ends the searchable prefix. */
    for (g_eax=0;g_eax<FC_SOUND_GROUPS;g_eax++,g_ecx+=PC_SAMPLE_BYTES) {
        uint32_t descriptor=g_ecx-PC_SAMPLE_GROUP;
        g_edx=fc_frame_low8(g_edx,soundsvc_byte(descriptor+PC_SAMPLE_LIMIT));
        if (!(uint8_t)g_edx) {
            g_eax=UINT32_MAX;
            break;
        }
        g_edx=soundsvc_byte(g_ecx);
        if (g_edx==group) break;
    }
    player_sub(g_eax,FC_SOUND_GROUPS);
    if (g_eax==FC_SOUND_GROUPS) player_test(g_eax=UINT32_MAX);
    g_esp=sp+4;
}

static void svc_register_group(uint32_t sp) {
    uint32_t count=soundsvc_byte(PC_SOUND_GROUP_COUNT);
    g_ecx=fc_frame_low8(g_ecx,count);
    fc_frame_cmp8(count,FC_SOUND_GROUPS);
    if (count>=FC_SOUND_GROUPS) return;
    g_eax=soundsvc_word(PC_SOUND_GROUP_COUNT)&255;
    g_edx=MEM32(sp+4);
    soundsvc_store8(PC_SOUND_GROUP_COUNT,count+1);
    MEM32(sp-8)=g_esi;
    soundsvc_store16(g_edx,g_eax);
    uint32_t entry=pc_sound_descriptor(g_eax);
    uint32_t raw=soundsvc_byte(g_edx+4);
    uint32_t priority=fc_sound_header_priority(raw);
    if (priority!=raw) soundsvc_store8(g_edx+4,priority);
    soundsvc_store8(entry+PC_SAMPLE_PRIORITY,soundsvc_byte(g_edx+4));
    if (soundsvc_byte(g_edx+5)>4) soundsvc_store8(g_edx+5,4);
    soundsvc_store8(entry+PC_SAMPLE_LIMIT,soundsvc_byte(g_edx+5));
    soundsvc_store8(entry+PC_SAMPLE_LOOP,soundsvc_byte(g_edx+6));
    soundsvc_store8(entry+PC_SAMPLE_GROUP,g_ebx);
    soundsvc_store8(entry+PC_SAMPLE_PREFIX,FC_SOUND_UNASSIGNED);

    /* Each local alias reads the namespace separately. High aliases share
       one table regardless of the header's namespace. */
    for (unsigned i=0;i<4;i++) {
        g_ecx=soundsvc_byte(g_edx+8+i);
        switch (fc_sound_alias(g_ecx)) {
        case FC_SOUND_LOCAL: {
            uint32_t table=soundsvc_byte(g_edx+7)==1
                           ?PC_SOUND_REQUEST_ALIASES:PC_SOUND_EVENT_ALIASES;
            soundsvc_store8(table+g_ecx,g_eax);
            break;
        }
        case FC_SOUND_SHARED:
            soundsvc_store8(PC_SOUND_SHARED_ALIASES+g_ecx-FC_SOUND_COMMON,g_eax);
            break;
        case FC_SOUND_SKIP: break;
        }
    }
    player_sub(4,4);
    g_esi=MEM32(sp-8);
}

void fc_guest_soundregister(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebx;
    g_ebx=MEM32(sp+8);
    player_flags(FK_TEST,g_ebx,255,0);
    g_eax=g_ebx&255;
    SOUNDSVC_INVOKE(sp-4,0x43431d,FC_ENTRY(fc_guest_soundfind),g_eax);
    player_sub(g_eax,UINT32_MAX);
    if (g_eax==UINT32_MAX) svc_register_group(sp);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_soundlevel(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+4);
    g_ecx=MEM32(sp+12);
    soundsvc_store8(g_eax+5,g_ecx);
    uint32_t duck=soundsvc_byte(SVC_DUCK);
    if (duck) {
        uint32_t carry=g_ecx&1;
        g_ecx=fc_shift_signed(g_ecx,1);
        player_shift(g_ecx,carry);
    } else fc_frame_test8(0,0);
    g_edx=fc_frame_low8(g_edx,MEM8(sp+16));
    soundsvc_store8(g_eax+4,g_ecx);
    g_ecx=fc_frame_low8(g_ecx,MEM8(sp+8));
    soundsvc_store8(g_eax+7,g_edx);
    soundsvc_store8(g_eax+6,g_ecx);
    g_esp=sp+4;
}

void fc_guest_soundvariant(void) {
    uint32_t sp=g_esp,f=sp-8;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    uint32_t count=soundsvc_byte(g_esi+PC_SAMPLE_VARIANTS);
    if (count) {
        /* Advance before trying the device. Even a failed start consumes
           this selection. Wrap is a second store to the cursor. */
        uint8_t slot=(uint8_t)(soundsvc_byte(g_esi+PC_SAMPLE_CURSOR)+1);
        MEM32(f)=g_edi;
        soundsvc_store8(g_esi+PC_SAMPLE_CURSOR,slot);
        if (slot>=count) soundsvc_store8(g_esi+PC_SAMPLE_CURSOR,0);
        g_edi=MEM32(sp+8);
        player_test(0);
        uint32_t selected=g_esi+12*soundsvc_byte(g_esi+PC_SAMPLE_CURSOR);
        g_edx=MEM32(sp+20);
        MEM32(f-4)=g_edx;
        g_eax=MEM32(sp+16);
        soundsvc_store(g_edi+PC_VOICE_VARIANT,selected);
        g_ecx=MEM32(sp+12);
        MEM32(f-8)=g_eax;
        MEM32(f-12)=g_ecx;
        MEM32(f-16)=g_edi;
        soundsvc_call(0x4345a1,FC_ENTRY(fc_guest_soundlevel),f-20,4);
        g_edx=soundsvc_i8(g_edi+7);
        g_eax=soundsvc_i8(g_edi+4);
        g_ecx=soundsvc_i8(g_edi+6);
        SOUNDSVC_INVOKE(f,0x4345ba,FC_ENTRY(fc_guest_sampleplay),g_esi,g_edi,g_ecx,g_eax,g_edx);
        g_edi=MEM32(f);
    } else {
        g_eax=fc_frame_low8(g_eax,0);
        fc_frame_test8(0,0);
    }
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_soundrefresh(void) {
    uint32_t sp=g_esp,f=sp-4;
    g_eax=MEM32(sp+16);
    g_ecx=MEM32(sp+12);
    g_edx=MEM32(sp+8);
    MEM32(f)=g_esi;
    g_esi=MEM32(sp+4);
    SOUNDSVC_INVOKE(f,0x434615,FC_ENTRY(fc_guest_soundlevel),g_esi,g_edx,g_ecx,g_eax);
    g_eax=soundsvc_i8(g_esi+7);
    g_ecx=soundsvc_i8(g_esi+4);
    g_edx=soundsvc_i8(g_esi+6);
    SOUNDSVC_INVOKE(f,0x43462d,FC_ENTRY(fc_guest_samplelevels),g_esi,g_edx,g_ecx,g_eax);
    g_esi=MEM32(f);
    g_esp=sp+4;
}

static uint32_t svc_launch_voice(uint32_t sp) {
    uint32_t f=sp-32,packet=sp-20;
    g_esi=MEM32(sp+12);
    if (g_esi>=FC_SOUND_GROUPS) return 0;
    g_edi=pc_sound_descriptor(g_esi);
    uint32_t count=soundsvc_byte(g_edi+PC_SAMPLE_VARIANTS);
    if (!count) return 0;
    fc_frame_test8(count,count);
    g_eax=MEM32(sp+8);
    g_ecx=MEM32(sp+4);
    g_edx=packet;
    SOUNDSVC_INVOKE(f,0x43404c,FC_ENTRY(fc_guest_audio_prepare),g_ecx,g_eax,packet,MEM32(sp+16));
    if (!g_eax) return 0;

    g_edx=svc_stack_i8(sp+20);
    g_ecx=svc_stack_i8(packet);
    player_test(0);
    MEM32(f-4)=g_esi;
    g_eax=soundsvc_byte(g_edi+PC_SAMPLE_PRIORITY);
    MEM32(f-8)=g_edx;
    MEM32(f-12)=g_eax;
    MEM32(f-16)=g_ecx;
    soundsvc_call(0x43406b,FC_ENTRY(fc_guest_voice_alloc),f-20,4);
    g_ebx=g_eax;
    if (!g_ebx) return 0;
    player_test(g_ebx);
    g_edx=packet;
    SOUNDSVC_INVOKE(f,0x43407e,FC_ENTRY(fc_guest_audio_pan),packet);
    g_eax=svc_stack_i8(packet);
    g_ecx=svc_stack_i8(packet+1);
    SOUNDSVC_INVOKE(f,0x434096,FC_ENTRY(fc_guest_soundvariant),g_edi,g_ebx,g_ecx,g_eax,UINT32_MAX);
    if ((uint8_t)g_eax) return g_ebx;
    fc_frame_test8(g_eax,g_eax);
    SOUNDSVC_INVOKE(f,0x4340a3,FC_ENTRY(fc_guest_voice_stop),g_ebx);
    return 0;
}

void fc_guest_soundlaunch(void) {
    uint32_t sp=g_esp;
    uint32_t enabled=soundsvc_byte(SVC_AUDIO);
    MEM32(sp-24)=g_ebx;
    g_ebx=0;
    if (enabled) {
        MEM32(sp-28)=g_edi;
        MEM32(sp-32)=g_esi;
        g_eax=svc_launch_voice(sp);
        g_esi=MEM32(sp-32);
        g_edi=MEM32(sp-28);
    } else g_eax=0;
    g_ebx=MEM32(sp-24);
    player_add(sp-20,20);
    g_esp=sp+4;
}

void fc_guest_soundprefix(void) {
    uint32_t sp=g_esp,sample=MEM32(sp+4);
    uint32_t prefix=soundsvc_byte(pc_sound_descriptor(sample)+PC_SAMPLE_PREFIX);
    g_eax=fc_frame_low8(15*sample,prefix);
    fc_frame_cmp8(prefix,FC_SOUND_UNASSIGNED);
    if (prefix!=FC_SOUND_UNASSIGNED) {
        g_ecx=MEM32(sp+8);
        g_edx=MEM32(sp+16);
        player_flags(FK_TEST,g_eax,255,0);
        g_eax=MEM32(sp+12);
        SOUNDSVC_INVOKE(sp,0x43466c,FC_ENTRY(fc_guest_soundlaunch),g_eax,g_edx,prefix,g_ecx,1);
    }
    g_esp=sp+4;
}

static uint32_t svc_request_voice(uint32_t sp) {
    uint32_t f=sp-36,packet=sp-20;
    g_eax=MEM32(sp+4);
    player_test(g_edi=0);
    SOUNDSVC_INVOKE(f,0x433f15,FC_ENTRY(fc_guest_resolve_sound_alias),g_eax,PC_SOUND_REQUEST_ALIASES,FC_SOUND_REQUEST_LIMIT);
    g_esi=g_eax;
    if (g_esi==FC_SOUND_UNASSIGNED) return 0;
    player_sub(g_esi,FC_SOUND_UNASSIGNED);
    g_edx=MEM32(sp+8);
    g_ecx=MEM32(sp+12);
    g_eax=packet;
    g_ebp=pc_sound_descriptor(g_esi);
    SOUNDSVC_INVOKE(f,0x433f4c,FC_ENTRY(fc_guest_audio_prepare),g_edx,g_ecx,packet,MEM32(sp+24));
    if (!g_eax) return 0;
    g_ebx=MEM32(sp+20);
    if (!g_ebx) {
        g_ecx=svc_stack_i8(packet);
        player_test(0);
        MEM32(f-4)=g_esi;
        g_eax=soundsvc_byte(g_ebp+PC_SAMPLE_PRIORITY);
        MEM32(f-8)=0;
        MEM32(f-12)=g_eax;
        MEM32(f-16)=g_ecx;
        soundsvc_call(0x433f72,FC_ENTRY(fc_guest_voice_alloc),f-20,4);
        g_edi=g_ebx=g_eax;
        if (!g_ebx) return 0;
    }
    player_test(g_ebx);
    g_edx=packet;
    SOUNDSVC_INVOKE(f,0x433f87,FC_ENTRY(fc_guest_audio_pan),packet);
    g_ecx=svc_stack_i8(packet);
    g_eax=MEM32(sp+16);
    g_edx=svc_stack_i8(packet+1);
    SOUNDSVC_INVOKE(f,0x433fa2,FC_ENTRY(fc_guest_soundvariant),g_ebp,g_ebx,g_edx,g_ecx,g_eax);
    if (!(uint8_t)g_eax) {
        /* Only the newly allocated voice belongs to this request. A
           borrowed player loop retains its reservation on failure. */
        if (g_edi) {
            player_test(g_edi);
            SOUNDSVC_INVOKE(f,0x433fb3,FC_ENTRY(fc_guest_voice_stop),g_edi);
        }
        return 0;
    }
    fc_frame_test8(g_eax,g_eax);
    g_eax=MEM32(sp+12);
    g_ecx=MEM32(sp+8);
    g_edx=MEM32(sp+24);
    g_edi=g_ebx;
    SOUNDSVC_INVOKE(f,0x433fd9,FC_ENTRY(fc_guest_soundprefix),g_esi,g_edx,g_ecx,g_eax);
    return g_edi;
}

void fc_guest_soundrequest(void) {
    uint32_t sp=g_esp;
    fc_frame_save(sp-20);
    g_eax=svc_request_voice(sp);
    fc_frame_return(sp-20);
    player_add(sp-20,20);
    g_esp=sp+4;
}

void fc_guest_soundsuppress(void) {
    g_edx=MEM32(g_esp+4);
    g_eax=fc_frame_low8(g_eax,0);
    for (g_ecx=SVC_IGNORED;g_ecx<SVC_IGNORED+16;g_ecx+=4) {
        uint32_t signal=soundsvc_word(g_ecx);
        if (signal==g_edx) {
            g_eax|=1;
            player_sub(signal,g_edx);
            g_esp+=4;
            return;
        }
    }
    player_sub(g_ecx,SVC_IGNORED+16);
    g_esp+=4;
}

static int svc_event_suppressed(uint32_t f) {
    player_test(g_esi);
    if (!g_esi) return 0;
    uint32_t view=soundsvc_byte(SVC_VIEW);
    fc_frame_test8(view,view);
    if (view) return 0;
    uint32_t players=soundsvc_word(SVC_PLAYER_COUNT);
    player_sub(players,2);
    if (players!=2) return 0;

    g_eax=soundsvc_word(g_esi+0xac);
    g_ecx=soundsvc_word(SVC_SELECTED)&1;
    uint32_t player=soundsvc_byte(g_eax+0xc1);
    fc_frame_cmp8(player,g_ecx);
    if (player==g_ecx) return 0;
    g_edx=MEM32(f+20);
    SOUNDSVC_INVOKE(f,0x433d40,FC_ENTRY(fc_guest_soundsuppress),g_edx);
    fc_frame_test8(g_eax,g_eax);
    if ((uint8_t)g_eax) return 1;
    g_edi=soundsvc_word(g_esi+0x50);
    g_ebx=soundsvc_word(g_esi+0x58);
    return 0;
}

void fc_guest_soundevent(void) {
    uint32_t sp=g_esp,f=sp-16;
    fc_frame_save(sp);
    g_esi=MEM32(sp+8);
    g_ebp=g_edi=g_ebx=0;
    if (svc_event_suppressed(f)) player_test(0);
    else {
        g_eax=MEM32(sp+4);
        SOUNDSVC_INVOKE(f,0x433d65,FC_ENTRY(fc_guest_resolve_sound_alias),g_eax,PC_SOUND_EVENT_ALIASES,FC_SOUND_EVENT_LIMIT);
        player_sub(g_eax,FC_SOUND_UNASSIGNED);
        if (g_eax!=FC_SOUND_UNASSIGNED) {
            SOUNDSVC_INVOKE(f,0x433d7a,FC_ENTRY(fc_guest_soundlaunch),g_edi,g_ebx,g_eax,g_esi,1);
            g_ebp=g_eax;
        }
    }
    g_eax=g_ebp;
    fc_frame_return(sp);
}

void fc_guest_soundpoint(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+4);
    SOUNDSVC_INVOKE(sp,0x43429c,FC_ENTRY(fc_guest_resolve_sound_alias),g_eax,PC_SOUND_EVENT_ALIASES,FC_SOUND_EVENT_LIMIT);
    player_sub(g_eax,FC_SOUND_UNASSIGNED);
    if (g_eax!=FC_SOUND_UNASSIGNED) {
        g_ecx=MEM32(sp+12);
        g_edx=MEM32(sp+8);
        SOUNDSVC_INVOKE(sp,0x4342ba,FC_ENTRY(fc_guest_soundlaunch),g_edx,g_ecx,g_eax,0,1);
    }
    g_esp=sp+4;
}

/* Remember the first vacancy, but keep looking for the same sample
   with a matching voice serial before opening a new channel. */
static int svc_needs_channel(void) {
    g_eax=PC_CHANNEL_TABLE+FC_SOUND_PER_PLAYER*PC_CHANNEL_BYTES*g_esi;
    g_edx=UINT32_MAX;
    for (g_ecx=0;g_ecx<FC_SOUND_PER_PLAYER;g_ecx++,g_eax+=PC_CHANNEL_BYTES) {
        if (soundsvc_word(g_eax+PC_CHANNEL_REMAINING)) {
            if (soundsvc_word(g_eax+PC_CHANNEL_SAMPLE)==g_ebp) {
                g_edi=soundsvc_word(g_eax+PC_CHANNEL_VOICE);
                g_ebx=soundsvc_word(g_eax+PC_CHANNEL_SERIAL);
                if (g_ebx==soundsvc_word(g_edi+PC_VOICE_SERIAL)) {
                    soundsvc_store(g_eax+PC_CHANNEL_REMAINING,FC_SOUND_LIFETIME);
                    soundsvc_store(g_eax+PC_CHANNEL_DEFERRAL,1);
                    player_sub(g_ecx,FC_SOUND_PER_PLAYER);
                    return 0;
                }
                soundsvc_store(g_eax+PC_CHANNEL_REMAINING,0);
            }
            if (soundsvc_word(g_eax+PC_CHANNEL_REMAINING)) continue;
        }
        if (g_edx==UINT32_MAX) g_edx=g_ecx;
    }
    player_sub(g_edx,UINT32_MAX);
    return g_edx!=UINT32_MAX;
}

static void svc_begin_channel(uint32_t f) {
    g_eax=MEM32(f+20);
    g_edi=g_ebx=0;
    if (g_eax && !soundsvc_byte(SVC_VIEW) && soundsvc_word(SVC_PLAYER_COUNT)==2) {
        uint32_t selected=soundsvc_word(SVC_SELECTED)&1;
        uint32_t owner=soundsvc_word(g_eax+0xac);
        if (soundsvc_byte(owner+0xc1)!=selected) {
            g_edi=soundsvc_word(g_eax+0x50);
            g_ebx=soundsvc_word(g_eax+0x58);
        }
    }
    /* Form player * channels per player + vacancy in two steps. The
       second addition sets flags and EDX holds a word offset at launch. */
    g_ecx=g_edx+(FC_SOUND_PER_PLAYER-1)*g_esi;
    player_add(g_esi,g_ecx);
    g_edx=(PC_CHANNEL_BYTES/4)*(g_esi+g_ecx);
    g_esi=PC_CHANNEL_TABLE+4*g_edx;
    SOUNDSVC_INVOKE(f,0x433eae,FC_ENTRY(fc_guest_soundlaunch),g_edi,g_ebx,g_ebp,g_eax,0);
    player_test(g_eax);
    /* A nonzero opposite-view X can leave an empty voice for the
       service tick to retry. Its prefix is still an independent sound. */
    if (!g_eax && !g_edi) {
        soundsvc_store(g_esi+PC_CHANNEL_REMAINING,0);
        return;
    }
    soundsvc_store(g_esi+PC_CHANNEL_REMAINING,FC_SOUND_LIFETIME);
    soundsvc_store(g_esi+PC_CHANNEL_DEFERRAL,1);
    soundsvc_store(g_esi+PC_CHANNEL_SAMPLE,g_ebp);
    if (g_eax) g_ecx=soundsvc_word(g_eax+PC_VOICE_SERIAL);
    soundsvc_store(g_esi+PC_CHANNEL_SERIAL,g_eax?g_ecx:0);
    g_edx=MEM32(f+20);
    MEM32(f-4)=g_ebx;
    MEM32(f-8)=g_edi;
    MEM32(f-12)=g_edx;
    MEM32(f-16)=g_ebp;
    soundsvc_store(g_esi+PC_CHANNEL_VOICE,g_eax);
    soundsvc_call(0x433eef,FC_ENTRY(fc_guest_soundprefix),f-20,4);
}

void fc_guest_soundrepeat(void) {
    uint32_t sp=g_esp,f=sp-16;
    g_eax=MEM32(sp+4);
    fc_frame_save(sp);
    g_ecx=soundsvc_word(g_eax+0xac);
    g_esi=soundsvc_i8(g_ecx+0xc1);
    player_sub(g_esi,2);
    if ((int32_t)g_esi<2) {
        g_edx=MEM32(sp+8);
        SOUNDSVC_INVOKE(f,0x433dda,FC_ENTRY(fc_guest_resolve_sound_alias),g_edx,PC_SOUND_REQUEST_ALIASES,FC_SOUND_REQUEST_LIMIT);
        g_ebp=g_eax;
        player_sub(g_ebp,FC_SOUND_UNASSIGNED);
        if (g_ebp!=FC_SOUND_UNASSIGNED && svc_needs_channel())
            svc_begin_channel(f);
    }
    fc_frame_return(sp);
}

/* Walking commands and direct loop events share the same reservation.
   The row retains both the requested event and the last start result. */
static void svc_player_loop(void) {
    uint32_t owner=soundsvc_word(g_edi+0xac);
    g_ecx=(PC_LOOP_BYTES/4)*soundsvc_i8(owner+0xc1);
    g_esi=PC_LOOP_TABLE+4*g_ecx;
}

static uint32_t svc_loop_position(void) {
    g_eax=0;
    player_test(g_edi);
    if (!g_edi) return 0;
    uint32_t view=soundsvc_byte(SVC_VIEW);
    fc_frame_test8(view,view);
    if (view) return 0;
    uint32_t players=soundsvc_word(SVC_PLAYER_COUNT);
    player_sub(players,2);
    if (players!=2) return 0;
    uint32_t selected=soundsvc_word(SVC_SELECTED)&1;
    g_edx=soundsvc_word(g_edi+0xac);
    uint32_t player=soundsvc_byte(g_edx+0xc1);
    fc_frame_cmp8(player,selected);
    if (player==selected) return 0;
    g_eax=soundsvc_word(g_edi+0x50);
    return soundsvc_word(g_edi+0x58);
}

static void svc_publish_loop(uint32_t *playing) {
    player_test(g_eax);
    *playing=g_eax!=0;
    soundsvc_store(g_esi+PC_LOOP_REQUESTED,1);
    soundsvc_store(g_esi+PC_LOOP_EVENT,g_ebx);
    soundsvc_store8(g_esi+PC_LOOP_PLAYING,*playing);
}

static void svc_loop_transient(uint32_t f,uint32_t site,uint32_t event) {
    SOUNDSVC_INVOKE(f,site,FC_ENTRY(fc_guest_soundevent),event,g_edi);
    player_test(g_eax);
    if (g_eax) {
        uint32_t score=soundsvc_word(g_eax+PC_VOICE_PRIORITY);
        player_add(score,g_ebx);
        soundsvc_store(g_eax+PC_VOICE_PRIORITY,score+g_ebx);
    }
}

static void svc_change_loop(uint32_t f) {
    g_edi=MEM32(f+24);
    g_ebp=g_eax&7;
    g_ebx=0u-100u;
    svc_player_loop();
    g_eax=soundsvc_word(g_esi+PC_LOOP_REQUESTED);
    if (g_eax) {
        g_eax=soundsvc_word(g_esi+PC_LOOP_SELECTOR);
        if (g_ebp==g_eax) {
            player_add(g_eax,56);
            g_eax+=56;
            svc_loop_transient(f,0x43410c,g_eax);
        } else {
            player_add(g_eax,50);
            g_eax+=50;
            SOUNDSVC_INVOKE(f,0x434121,FC_ENTRY(fc_guest_soundevent),g_eax,g_edi);
            g_edx=soundsvc_word(g_esi+PC_LOOP_VOICE);
            SOUNDSVC_INVOKE(f,0x43412d,FC_ENTRY(fc_guest_samplestop),g_edx);
            soundsvc_store(g_esi+PC_LOOP_REQUESTED,0);
        }
    }
    player_sub(g_ebp,7);
    if (g_ebp==7) return;
    uint32_t requested=soundsvc_word(g_esi+PC_LOOP_REQUESTED);
    player_sub(requested,0);
    if (requested) return;
    player_sub(g_ebp,6);
    soundsvc_store(g_esi+PC_LOOP_SELECTOR,g_ebp);
    if (g_ebp==6) {
        svc_loop_transient(f,0x4341b9,61);
        return;
    }
    g_ecx=svc_loop_position();
    g_edx=soundsvc_word(g_esi+PC_LOOP_VOICE);
    g_ebx=g_ebp+34;
    SOUNDSVC_INVOKE(f,0x434196,FC_ENTRY(fc_guest_soundrequest),g_ebx,g_eax,g_ecx,UINT32_MAX,g_edx,g_edi);
    svc_publish_loop(&g_ecx);
}

void fc_guest_soundloop(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+4);
    fc_frame_save(sp);
    fc_frame_test8(g_eax,0x20);
    if (g_eax&0x20) svc_change_loop(sp-16);
    fc_frame_return(sp);
}

void fc_guest_soundfollow(void) {
    uint32_t sp=g_esp,f=sp-16;
    fc_frame_save(sp);
    g_edi=MEM32(sp+8);
    g_ebx=MEM32(sp+4);
    svc_player_loop();
    g_eax=soundsvc_word(g_esi+PC_LOOP_SELECTOR);
    player_sub(g_ebx,g_eax);
    /* Even a failed start latches the event. An identical request does
       not retry it here. The other view has its own retry opportunity. */
    if (g_ebx!=g_eax) {
        uint32_t requested=soundsvc_word(g_esi+PC_LOOP_REQUESTED);
        if (requested) {
            player_sub(requested,0);
            g_edx=soundsvc_word(g_esi+PC_LOOP_VOICE);
            SOUNDSVC_INVOKE(f,0x434207,FC_ENTRY(fc_guest_samplestop),g_edx);
            soundsvc_store(g_esi+PC_LOOP_REQUESTED,0);
        }
        player_sub(g_ebx,FC_SOUND_UNASSIGNED);
        soundsvc_store(g_esi+PC_LOOP_SELECTOR,g_ebx);
        if (g_ebx!=FC_SOUND_UNASSIGNED) {
            g_ebp=svc_loop_position();
            g_ecx=soundsvc_word(g_esi+PC_LOOP_VOICE);
            SOUNDSVC_INVOKE(f,0x434262,FC_ENTRY(fc_guest_soundrequest),g_ebx,g_eax,g_ebp,UINT32_MAX,g_ecx,g_edi);
            svc_publish_loop(&g_edx);
        }
    }
    fc_frame_return(sp);
}

void fc_guest_soundenable(void) {
    uint32_t sp=g_esp;
    g_eax=fc_frame_low8(g_eax,MEM8(sp+4));
    fc_frame_test8(g_eax,g_eax);
    if ((uint8_t)g_eax) {
        MEM32(sp-4)=1;
        soundsvc_store8(SVC_GATE,1);
        soundsvc_call(0x434461,FC_ENTRY(fc_guest_resumestream),sp-8,1);
    } else SOUNDSVC_INVOKE(sp,0x43446c,FC_ENTRY(fc_guest_soundflush),0);
    g_esp=sp+4;
}

static void svc_drain_handles(uint32_t f,uint32_t site) {
    /* Release from the end. Each call may have affected the next count. */
    while ((g_eax=soundsvc_word(PC_VOICE_PENDING_COUNT))!=0) {
        player_flags(FK_DEC,g_eax,1,0);
        soundsvc_store(PC_VOICE_PENDING_COUNT,--g_eax);
        g_eax=PC_VOICE_PENDING_HANDLES+PC_VOICE_HANDLE_BYTES*g_eax;
        SOUNDSVC_INVOKE(f,site,FC_ENTRY(fc_guest_voice_release),g_eax);
    }
}

void fc_guest_soundflush(void) {
    uint32_t sp=g_esp,f=sp-8;
    MEM32(sp-4)=g_esi;
    MEM32(f)=g_edi;
    g_edi=MEM32(sp+4);
    soundsvc_store8(SVC_GATE,0);
    player_test(g_edi);
    if (!g_edi) soundsvc_call(0x434491,FC_ENTRY(fc_guest_speechstop),f-4,0);
    SOUNDSVC_INVOKE(f,0x434498,FC_ENTRY(fc_guest_musicstop),0);

    for (g_esi=SVC_PLAYERS;g_esi<SVC_PLAYERS+8;g_esi+=4) {
        g_eax=soundsvc_word(g_esi);
        if (g_eax) {
            player_test(g_eax);
            SOUNDSVC_INVOKE(f,0x4344ae,FC_ENTRY(fc_guest_soundloop),0x27,g_eax);
        }
    }
    svc_drain_handles(f,0x4344d8);
    while ((g_eax=soundsvc_word(SVC_TRANSIENT))!=0) {
        player_test(g_eax);
        SOUNDSVC_INVOKE(f,0x4344f3,FC_ENTRY(fc_guest_voice_stop),g_eax);
    }
    /* A protected spatial voice may remain at the head. Always follow
       the category link as it stood before calling the release owner. */
    g_eax=soundsvc_word(SVC_SPATIAL);
    while (g_eax) {
        g_esi=soundsvc_word(g_eax+32);
        if (g_eax!=g_edi) {
            player_sub(g_eax,g_edi);
            SOUNDSVC_INVOKE(f,0x434515,FC_ENTRY(fc_guest_voice_stop),g_eax);
        }
        g_eax=g_esi;
    }
    player_test(0);
    g_edi=MEM32(f);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_soundclear(void) {
    uint32_t sp=g_esp,f=sp-4;
    MEM32(f)=g_esi;
    player_test(g_esi=0);
    soundsvc_call(0x434533,FC_ENTRY(fc_guest_speechactive),f-4,0);
    fc_frame_test8(g_eax,g_eax);
    if ((uint8_t)g_eax) {
        soundsvc_call(0x43453c,FC_ENTRY(fc_guest_speechmatchescurrent),f-4,0);
        fc_frame_test8(g_eax,g_eax);
        if (!(uint8_t)g_eax) {
            soundsvc_call(0x434545,FC_ENTRY(fc_guest_speechrecord),f-4,0);
            g_esi=g_eax;
        }
    }
    SOUNDSVC_INVOKE(f,0x43454d,FC_ENTRY(fc_guest_soundflush),g_esi);
    g_esi=MEM32(f);
    g_esp=sp+4;
}

/* The service frame first holds elapsed ticks, the current channel index
   and a temporary spatial packet. The elapsed slot becomes the successful
   association count only after transient ageing has finished. */
static void svc_sample_clock(uint32_t f) {
    g_eax=soundsvc_word(SVC_NOW);
    g_edx=soundsvc_word(SVC_PREVIOUS);
    soundsvc_store(SVC_PREVIOUS,g_eax);
    g_ecx=g_eax-g_edx;
    MEM32(f+16)=fc_sound_elapsed(g_eax,g_edx);
    if ((int32_t)g_ecx<0) player_sub(g_eax,g_edx);
    else player_sub(g_ecx,FC_SOUND_MAX_ELAPSED);
    soundsvc_call(0x43355e,FC_ENTRY(fc_guest_speechtick),f-4,0);
    soundsvc_call(0x433563,FC_ENTRY(fc_guest_streamwatch),f-4,0);
}

/* The tick cursor points at the voice field. Keep ESI there across calls
   and use its current value for each field access. */
static inline uint32_t svc_channel_field(uint32_t offset) {
    return g_esi-PC_CHANNEL_VOICE+offset;
}

static void svc_age_channel(uint32_t f) {
    g_edx=soundsvc_word(svc_channel_field(PC_CHANNEL_DEFERRAL));
    FcSoundChannelStep step=fc_sound_channel_step(g_ecx,g_edx,MEM32(f+16));
    if (g_edx) {
        g_edx=step.deferral;
        soundsvc_store(svc_channel_field(PC_CHANNEL_DEFERRAL),g_edx);
        return;
    }
    g_ecx=step.remaining;
    soundsvc_store(svc_channel_field(PC_CHANNEL_REMAINING),g_ecx);
    if (!step.expired) return;
    g_ecx=soundsvc_word(svc_channel_field(PC_CHANNEL_VOICE));
    soundsvc_store(svc_channel_field(PC_CHANNEL_REMAINING),0);
    if (!g_ecx) return;
    g_edx=soundsvc_word(svc_channel_field(PC_CHANNEL_SERIAL));
    g_ebx=soundsvc_word(g_ecx+PC_VOICE_SERIAL);
    if (g_edx==g_ebx) {
        player_sub(g_edx,g_ebx);
        SOUNDSVC_INVOKE(f,0x4335af,FC_ENTRY(fc_guest_voice_stop),g_ecx);
        g_eax=soundsvc_word(SVC_SELECTED);
    }
}

static void svc_move_channel(uint32_t f) {
    uint32_t packet=f+24;
    g_eax=packet;
    MEM32(f-8)=packet;
    MEM32(f-12)=g_ebx;
    MEM32(f-16)=g_edx;
    soundsvc_call(0x433634,FC_ENTRY(fc_guest_audio_prepare),f-20,4);
    player_test(g_eax);
    if (g_eax) {
        g_ecx=packet;
        SOUNDSVC_INVOKE(f,0x433645,FC_ENTRY(fc_guest_audio_pan),packet);
        g_edx=svc_stack_i8(packet);
        g_eax=svc_stack_i8(packet+1);
        g_ecx=soundsvc_word(svc_channel_field(PC_CHANNEL_VOICE));
        SOUNDSVC_INVOKE(f,0x43365e,FC_ENTRY(fc_guest_soundrefresh),g_ecx,g_eax,g_edx,UINT32_MAX);
    } else {
        g_edx=soundsvc_word(svc_channel_field(PC_CHANNEL_VOICE));
        SOUNDSVC_INVOKE(f,0x43366b,FC_ENTRY(fc_guest_voice_stop),g_edx);
        soundsvc_store(svc_channel_field(PC_CHANNEL_VOICE),0);
        soundsvc_store(svc_channel_field(PC_CHANNEL_REMAINING),0);
    }
}

static void svc_retry_channel(uint32_t f) {
    MEM32(f-8)=g_eax;
    g_eax=soundsvc_word(svc_channel_field(PC_CHANNEL_SAMPLE));
    MEM32(f-12)=g_eax;
    MEM32(f-16)=g_ebx;
    MEM32(f-20)=g_edx;
    soundsvc_call(0x433681,FC_ENTRY(fc_guest_soundlaunch),f-24,5);
    soundsvc_store(svc_channel_field(PC_CHANNEL_VOICE),g_eax);
    if (g_eax) {
        g_ecx=soundsvc_word(svc_channel_field(PC_CHANNEL_VOICE));
        g_edx=soundsvc_word(g_ecx+PC_VOICE_SERIAL);
        soundsvc_store(svc_channel_field(PC_CHANNEL_SERIAL),g_edx);
    } else {
        soundsvc_store(svc_channel_field(PC_CHANNEL_SERIAL),0);
        soundsvc_store(svc_channel_field(PC_CHANNEL_REMAINING),0);
    }
}

static void svc_tick_channel(uint32_t f) {
    g_ecx=soundsvc_word(svc_channel_field(PC_CHANNEL_REMAINING));
    if (!g_ecx) return;
    svc_age_channel(f);
    if (!soundsvc_word(svc_channel_field(PC_CHANNEL_REMAINING))) return;
    g_ecx=fc_frame_low8(g_ecx,soundsvc_byte(SVC_VIEW));
    if ((uint8_t)g_ecx || soundsvc_word(SVC_PLAYER_COUNT)!=2) return;
    if (g_ebp<FC_SOUND_PER_PLAYER) {
        if (!(g_eax&1)) return;
    } else {
        g_ecx=g_eax&1;
        if (g_ecx) return;
    }

    /* Service the opposite view only. Unbind a stale association before
       choosing between an in-place update and a fresh launch. */
    g_ecx=soundsvc_word(svc_channel_field(PC_CHANNEL_VOICE));
    g_eax=soundsvc_word(SVC_PLAYERS+4*((~g_eax)&1));
    g_edx=soundsvc_word(g_eax+0x50);
    g_ebx=soundsvc_word(g_eax+0x58);
    if (g_ecx) {
        uint32_t serial=soundsvc_word(svc_channel_field(PC_CHANNEL_SERIAL));
        if (serial!=soundsvc_word(g_ecx+PC_VOICE_SERIAL))
            soundsvc_store(svc_channel_field(PC_CHANNEL_VOICE),0);
        g_ebp=MEM32(f+20);
    }
    g_ecx=soundsvc_word(svc_channel_field(PC_CHANNEL_VOICE));
    MEM32(f-4)=0;
    player_sub(g_ecx,0);
    if (g_ecx) svc_move_channel(f);
    else svc_retry_channel(f);
    g_eax=soundsvc_word(SVC_SELECTED);
}

static void svc_tick_loop(uint32_t f) {
    uint32_t packet=f+24;
    g_ecx=fc_frame_low8(g_ecx,soundsvc_byte(SVC_VIEW));
    fc_frame_test8(g_ecx,g_ecx);
    if ((uint8_t)g_ecx) return;
    uint32_t players=soundsvc_word(SVC_PLAYER_COUNT);
    player_sub(players,2);
    if (players!=2) return;
    g_eax=(~g_eax)&1;
    g_esi=PC_LOOP_TABLE+PC_LOOP_BYTES*g_eax;
    g_ecx=soundsvc_word(g_esi+PC_LOOP_REQUESTED);
    player_sub(g_ecx,0);
    if (!g_ecx) return;

    g_ebx=soundsvc_word(SVC_PLAYERS+4*g_eax);
    g_edx=packet;
    MEM32(f-4)=0;
    MEM32(f-8)=packet;
    g_eax=soundsvc_word(g_ebx+0x58);
    g_ecx=soundsvc_word(g_ebx+0x50);
    MEM32(f-12)=g_eax;
    MEM32(f-16)=g_ecx;
    soundsvc_call(0x433703,FC_ENTRY(fc_guest_audio_prepare),f-20,4);
    int in_range=g_eax!=0;
    g_eax=fc_frame_low8(g_eax,soundsvc_byte(g_esi+PC_LOOP_PLAYING));
    fc_frame_test8(g_eax,g_eax);
    if (!in_range) {
        if ((uint8_t)g_eax) {
            g_edx=soundsvc_word(g_esi+PC_LOOP_VOICE);
            SOUNDSVC_INVOKE(f,0x43376e,FC_ENTRY(fc_guest_samplestop),g_edx);
            soundsvc_store8(g_esi+PC_LOOP_PLAYING,0);
        }
    } else if ((uint8_t)g_eax) {
        g_edx=packet;
        SOUNDSVC_INVOKE(f,0x43371b,FC_ENTRY(fc_guest_audio_pan),packet);
        g_eax=svc_stack_i8(packet);
        g_ecx=svc_stack_i8(packet+1);
        g_edx=soundsvc_word(g_esi+PC_LOOP_VOICE);
        SOUNDSVC_INVOKE(f,0x433735,FC_ENTRY(fc_guest_soundrefresh),g_edx,g_ecx,g_eax,UINT32_MAX);
    } else {
        uint32_t reserved=soundsvc_word(g_esi+PC_LOOP_VOICE);
        g_ecx=soundsvc_word(g_ebx+0x58);
        g_edx=soundsvc_word(g_ebx+0x50);
        MEM32(f-4)=g_ebx;
        MEM32(f-8)=reserved;
        g_eax=soundsvc_word(g_esi+PC_LOOP_EVENT);
        MEM32(f-12)=UINT32_MAX;
        MEM32(f-16)=g_ecx;
        MEM32(f-20)=g_edx;
        MEM32(f-24)=g_eax;
        soundsvc_call(0x433752,FC_ENTRY(fc_guest_soundrequest),f-28,6);
        player_sub(g_eax,0);
        g_ecx=g_eax!=0;
        soundsvc_store8(g_esi+PC_LOOP_PLAYING,g_ecx);
    }
}

static void svc_age_transients(uint32_t f) {
    /* Age in place. A voice whose score passes zero stays linked. */
    g_ecx=soundsvc_word(SVC_TRANSIENT);
    if (g_ecx) g_edx=MEM32(f+16);
    while (g_ecx) {
        g_eax=soundsvc_word(g_ecx+8);
        if ((int32_t)g_eax>0) {
            g_eax-=g_edx;
            soundsvc_store(g_ecx+8,g_eax);
        }
        g_ecx=soundsvc_word(g_ecx+32);
    }
}

static void svc_rank_associations(uint32_t f) {
    /* Take the cache from the tail. Stable insertion of the cached rows
       reverses ties relative to the preceding head-to-tail order. */
    g_esi=soundsvc_word(PC_ASSOC_LAST);
    g_ebp=PC_ASSOC_RANK_CACHE;
    while (g_esi) {
        player_sub(g_esi,0);
        soundsvc_store(g_ebp,g_esi);
        g_eax=soundsvc_word(g_esi+PC_ASSOC_Z);
        g_ecx=soundsvc_word(g_esi+PC_ASSOC_X);
        g_ebx=g_esi+PC_ASSOC_PACKET;
        SOUNDSVC_INVOKE(f,0x4337d8,FC_ENTRY(fc_guest_audio_prepare),g_ecx,g_eax,g_ebx,0);
        if (g_eax) {
            uint32_t sample=soundsvc_i16(g_esi+PC_ASSOC_SAMPLE);
            g_ecx=soundsvc_i8(g_ebx);
            g_edx=15*sample;
            uint32_t priority=soundsvc_byte(pc_sound_descriptor(sample)+PC_SAMPLE_PRIORITY);
            g_eax=fc_voice_priority(g_ecx,priority);
        }
        soundsvc_store(g_esi+PC_ASSOC_PRIORITY,g_eax);
        g_esi=soundsvc_word(g_esi+PC_ASSOC_PREV);
        g_ebp+=4;
    }

    g_eax=soundsvc_word(PC_ASSOC_COUNT);
    player_sub(g_eax,0);
    soundsvc_store(PC_ASSOC_FIRST,0);
    soundsvc_store(PC_ASSOC_LAST,0);
    soundsvc_store(PC_ASSOC_COUNT,0);
    g_ebx=PC_ASSOC_RANK_CACHE;
    if ((int32_t)g_eax<=0) return;
    g_esi=g_eax;
    do {
        g_edx=soundsvc_word(g_ebx);
        SOUNDSVC_INVOKE(f,0x433838,FC_ENTRY(fc_guest_association_rank),g_edx);
        g_ebx+=4;
        player_flags(FK_DEC,g_esi,1,g_ebx<4);
        g_esi--;
    } while (g_esi);
    g_esi=soundsvc_word(PC_ASSOC_FIRST);
}

static void svc_update_association(uint32_t f) {
    uint32_t used=MEM32(f+16);
    g_ebx=g_esi+PC_ASSOC_PACKET;
    player_flags(FK_INC,used,1,0);
    g_ecx=used+1;
    MEM32(f-4)=g_ebx;
    MEM32(f+16)=g_ecx;
    soundsvc_call(0x43387e,FC_ENTRY(fc_guest_audio_pan),f-8,1);
    g_eax=soundsvc_i8(g_ebx);
    g_ecx=soundsvc_i8(g_esi+PC_ASSOC_PAN);
    g_edx=soundsvc_word(g_esi+PC_ASSOC_VOICE);
    SOUNDSVC_INVOKE(f,0x433895,FC_ENTRY(fc_guest_soundrefresh),g_edx,g_ecx,g_eax,UINT32_MAX);

    /* A refresh can leave the descriptor list untouched. Only a score
       change should move the voice relative to its peers. */
    g_eax=soundsvc_word(g_esi+PC_ASSOC_VOICE);
    g_ecx=soundsvc_word(g_esi+PC_ASSOC_PRIORITY);
    uint32_t old=soundsvc_word(g_eax+PC_VOICE_PRIORITY);
    if (old==g_ecx) return;
    player_sub(old,g_ecx);
    soundsvc_store(g_eax+PC_VOICE_PRIORITY,g_ecx);
    g_eax=soundsvc_word(g_esi+PC_ASSOC_VOICE);
    SOUNDSVC_INVOKE(f,0x4338b3,FC_ENTRY(fc_guest_voice_unlink),g_eax);
    g_ecx=soundsvc_word(g_esi+PC_ASSOC_VOICE);
    SOUNDSVC_INVOKE(f,0x4338bf,FC_ENTRY(fc_guest_voice_link),g_ecx);
}

static void svc_start_association(uint32_t f) {
    uint32_t sample=soundsvc_i16(g_esi+PC_ASSOC_SAMPLE);
    g_ebp=g_esi+PC_ASSOC_PACKET;
    MEM32(f-4)=sample;
    player_test(0);
    MEM32(f-8)=0;
    g_edx=15*sample;
    g_ecx=soundsvc_i8(g_ebp);
    g_eax=soundsvc_byte(pc_sound_descriptor(sample)+PC_SAMPLE_PRIORITY);
    g_ebx=pc_sound_descriptor(sample);
    MEM32(f-12)=g_eax;
    MEM32(f-16)=g_ecx;
    soundsvc_call(0x4338ee,FC_ENTRY(fc_guest_voice_alloc),f-20,4);
    g_edi=g_eax;
    if (!g_edi) return;

    player_test(g_edi);
    soundsvc_store(g_edi+PC_VOICE_OWNER,g_esi);
    MEM32(f-4)=g_ebp;
    soundsvc_store(g_esi+PC_ASSOC_VOICE,g_edi);
    soundsvc_call(0x433903,FC_ENTRY(fc_guest_audio_pan),f-8,1);
    g_edx=soundsvc_i8(g_ebp);
    g_eax=soundsvc_i8(g_esi+PC_ASSOC_PAN);
    SOUNDSVC_INVOKE(f,0x433919,FC_ENTRY(fc_guest_soundvariant),g_ebx,g_edi,g_eax,g_edx,UINT32_MAX);
    fc_frame_test8(g_eax,g_eax);
    if ((uint8_t)g_eax) {
        g_ecx=soundsvc_word(g_esi+PC_ASSOC_Z);
        g_edx=soundsvc_word(g_esi+PC_ASSOC_X);
        g_eax=soundsvc_i16(g_esi+PC_ASSOC_SAMPLE);
        g_ebp=MEM32(f+16);
        MEM32(f-4)=g_ecx;
        MEM32(f-8)=g_edx;
        player_flags(FK_INC,g_ebp,1,0);
        g_ebp++;
        MEM32(f-12)=0;
        MEM32(f-16)=g_eax;
        MEM32(f+16)=g_ebp;
        soundsvc_call(0x43393d,FC_ENTRY(fc_guest_soundprefix),f-20,4);
    } else SOUNDSVC_INVOKE(f,0x43395b,FC_ENTRY(fc_guest_voice_stop),g_edi);
    g_edi=0;
}

/* Rank the rows before spending any of the eight voice slots. Refreshing
   a voice counts against the same budget as starting a new one. */
static void svc_serve_associations(uint32_t f) {
    if (!soundsvc_word(PC_ASSOC_COUNT)) return;
    g_eax=fc_frame_low8(g_eax,soundsvc_byte(SVC_GATE));
    if (!(uint8_t)g_eax) return;
    svc_rank_associations(f);
    MEM32(f+16)=0;
    while (g_esi) {
        /* Failed admissions leave the slot available for the next row.
           Continue to visit rows beyond the budget to retire old voices. */
        if ((int32_t)MEM32(f+16)>=FC_SOUND_BUDGET || !soundsvc_word(g_esi+PC_ASSOC_PRIORITY)) {
            g_eax=soundsvc_word(g_esi+PC_ASSOC_VOICE);
            if (g_eax) {
                player_sub(g_eax,0);
                SOUNDSVC_INVOKE(f,0x43396d,FC_ENTRY(fc_guest_voice_stop),g_eax);
            }
        } else if (soundsvc_word(g_esi+PC_ASSOC_VOICE)) svc_update_association(f);
        else svc_start_association(f);
        g_esi=soundsvc_word(g_esi+PC_ASSOC_NEXT);
    }
}

void fc_guest_soundtick(void) {
    uint32_t sp=g_esp,f=sp-44;
    g_eax=fc_frame_low8(g_eax,soundsvc_byte(SVC_AUDIO));
    fc_frame_save(sp-28);
    if ((uint8_t)g_eax) {
        g_edi=0;
        svc_drain_handles(f,0x43351d);
        svc_sample_clock(f);
        g_eax=soundsvc_word(SVC_SELECTED);
        g_ebp=MEM32(f+20)=0;
        g_esi=PC_CHANNEL_TABLE+PC_CHANNEL_VOICE;
        do {
            svc_tick_channel(f);
            g_ebp++;
            g_esi+=PC_CHANNEL_BYTES;
            MEM32(f+20)=g_ebp;
        } while (g_ebp<2*FC_SOUND_PER_PLAYER);
        svc_tick_loop(f);
        soundsvc_call(0x43377a,FC_ENTRY(fc_guest_musictick),f-4,0);
        svc_age_transients(f);
        svc_serve_associations(f);
    }
    fc_frame_return(sp-28);
    player_add(sp-28,28);
    g_esp=sp+4;
}
