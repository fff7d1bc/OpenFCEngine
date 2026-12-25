/* PC audio layer. The guest owns the sample catalogue, handles,
   policy and FIFO. The existing DirectSound bridge still owns the device,
   queue, volume, pan, cursor and playback services. */
#include "core/play_session.h"
#include "rewrite_audiodev_frame.h"
#include "resources/rewrite_stream_layout.h"
#include "native_soundsvc.h"
#include "rewrite_voice_layout.h"

enum {
    AD_DEVICE=0x4a1464, AD_ENABLED=0x4a1468, AD_WINDOW=0x4a0054,
    AD_PRIMARY=0x4a1438, AD_DICTIONARY=0x4a1450,
    AD_CURRENT_KEY=0x4a1410, AD_CURRENT_HEADER=0x4a1460,
    AD_PREFIX_KEY=0x48b7b4, AD_MARKER=0x4a146c,
    AD_TRANSIENT=0x4a1d1c,
    AD_SPATIAL_LIST=0x4a1558, AD_OTHER_LIST=0x4a1d20,
    AD_DUCK=0x4a1d24, AD_EFFECTS=0x4a1d30, AD_MUSIC=0x4a1d34, AD_SPEECH=0x4a1d38,
    AD_STEREO=0x4a1554, AD_RUNNING=0x4a1d3c, AD_BOUND_KEY=0x4a1560,
    AD_BOUND_OBJECT=0x4a1564, AD_BOUND_ID=0x4a1568,
    AD_HANDLE=0x4a1418, AD_ACTIVE=0x4a1420, AD_SPEAKER=0x4a1424,
    AD_END=0x4a1428, AD_DURATION=0x4a142c, AD_POSITIONAL=0x4a1430
};

/* Voice levels are integer DirectSound units. Multiplication wraps at 32
   bits before signed division. The two clamps have distinct call sites. */
static void ad_volume(int pan) {
    uint32_t sp=g_esp;
    int32_t scaled=(int32_t)(MEM32(sp+8)*(pan?20000u:10000u))/127;
    int32_t db=(scaled-10000)/6;
    uint32_t site;
    if (pan) {
        if (db < -10000) {
            player_sub((uint32_t)db,(uint32_t)-10000);
            g_edx=(uint32_t)-10000;
            site=0x4319b0;
        } else {
            player_sub((uint32_t)db,10000);
            g_edx=db>10000?10000u:(uint32_t)db;
            site=0x4319ce;
        }
        g_eax=MEM32(sp+4);
        g_ecx=ad_word(g_eax);
        AD_METHOD(sp,site,g_ecx+0x40,g_eax,g_edx);
    } else {
        if (db < -10000) {
            player_sub((uint32_t)db,(uint32_t)-10000);
            g_eax=(uint32_t)-10000;
            site=0x431930;
        } else {
            uint32_t mask=db>0?0:UINT32_MAX;
            player_flags(FK_TEST,mask,(uint32_t)db,0);
            g_eax=mask&(uint32_t)db;
            site=0x43194b;
        }
        g_ecx=MEM32(sp+4);
        g_edx=ad_word(g_ecx);
        AD_METHOD(sp,site,g_edx+0x3c,g_ecx,g_eax);
    }
    player_test(g_eax);
    g_eax=fc_frame_low8(g_eax,!g_eax);
    g_esp=sp+4;
}
void fc_guest_samplegain(void) { ad_volume(0); }
void fc_guest_samplepan(void) { ad_volume(1); }

void fc_guest_samplelevels(void) {
    uint32_t sp=g_esp,top=sp-4;
    MEM32(top)=g_esi;
    g_esi=MEM32(sp+4);
    g_eax=ad_word(g_esi+24);
    player_test(g_eax);
    if (g_eax) {
        g_ecx=MEM32(sp+12);
        AD_CALL(top,0x4319f2,FC_ENTRY(fc_guest_samplegain),g_eax,g_ecx);
        g_edx=MEM32(sp+8);
        g_eax=ad_word(g_esi+24);
        AD_CALL(top,0x431a03,FC_ENTRY(fc_guest_samplepan),g_eax,g_edx);
    }
    g_esi=MEM32(top);
    g_esp=sp+4;
}

void fc_guest_sampleplay(void) {
    uint32_t sp=g_esp,top=sp-16;
    fc_frame_save(sp);
    g_ecx=MEM32(sp+4);
    g_ebx=fc_frame_low8(g_ebx,0);
    g_edx=fc_frame_low8(g_edx,ad_byte(g_ecx+53));
    g_edi=MEM32(sp+8);
    g_ebp=(uint8_t)g_edx!=0;
    g_eax=ad_word(g_edi+20);
    g_esi=g_edi+24;
    g_ecx=fc_frame_low8(g_ecx,ad_byte(g_eax+1));
    ad_test8(g_ecx);
    if ((uint8_t)g_ecx) {
        g_ecx=ad_word(AD_DEVICE);
        g_eax=ad_word(g_eax+8);
        g_edx=ad_word(g_ecx);
        AD_METHOD(top,0x431875,g_edx+0x14,g_ecx,g_eax,g_esi);
        if (g_eax) ad_store(g_esi,0);
    } else {
        g_ecx=ad_word(g_eax+8);
        ad_store(g_esi,g_ecx);
    }
    g_eax=ad_word(g_esi);
    player_test(g_eax);
    if (g_eax) {
        g_edx=ad_word(g_eax);
        AD_METHOD(top,0x431894,g_edx+0x34,g_eax,0);
        g_eax=ad_word(g_esi);
        g_ecx=ad_word(g_eax);
        AD_METHOD(top,0x4318a1,g_ecx+0x30,g_eax,0,0,g_ebp);
        player_test(g_eax);
        if (!g_eax) {
            /* The fifth caller word remains on the guest stack. The PC
               reads gain from word four and pan from word three. */
            g_edx=MEM32(sp+16);
            g_eax=ad_word(g_esi);
            AD_CALL(top,0x4318b0,FC_ENTRY(fc_guest_samplegain),g_eax,g_edx);
            g_ecx=MEM32(sp+12);
            g_edx=ad_word(g_esi);
            AD_CALL(top,0x4318c0,FC_ENTRY(fc_guest_samplepan),g_edx,g_ecx);
            g_edi=ad_word(g_edi+20);
            g_eax=ad_word(g_esi);
            g_ebx=fc_frame_low8(g_ebx,1);
            uint32_t shared=ad_word(g_edi+8);
            player_sub(g_eax,shared);
            if (g_eax==shared) ad_store8(g_edi+1,1);
        }
    }
    g_eax=fc_frame_low8(g_eax,g_ebx);
    fc_frame_restore(sp);
    g_esp=sp+4;
}

void fc_guest_samplestop(void) {
    uint32_t sp=g_esp,top=sp-4;
    MEM32(top)=g_esi;
    g_esi=MEM32(sp+4);
    g_eax=ad_word(g_esi+24);
    player_test(g_eax);
    if (g_eax) {
        g_ecx=ad_word(g_eax);
        AD_METHOD(top,0x431a1f,g_ecx+0x48,g_eax);
        g_eax=ad_word(g_esi+20);
        player_test(g_eax);
        if (g_eax) {
            g_edx=ad_word(g_eax+8);
            g_ecx=ad_word(g_esi+24);
            player_sub(g_edx,g_ecx);
        }
        if (g_eax && g_edx==g_ecx) {
            ad_store8(g_eax+1,0);
        } else {
            g_eax=ad_word(g_esi+24);
            g_ecx=ad_word(g_eax);
            AD_METHOD(top,0x431a46,g_ecx+8,g_eax);
        }
        ad_store(g_esi+24,0);
    }
    g_esi=MEM32(top);
    g_esp=sp+4;
}

/* PCM creation. A nonzero third argument selects the PC's fixed wave
   format regardless of the RIFF format. Other callers supply all three
   fields, truncated to byte, word and byte respectively. */
void fc_guest_pcmcreate(void) {
    uint32_t sp=g_esp,top=sp-52;
    uint32_t wave=sp-40,desc=sp-20;
    MEM32(sp-44)=g_ebp;
    MEM32(sp-48)=g_esi;
    MEM32(sp-52)=g_edi;
    int fixed=MEM32(sp+12)!=0;
    uint32_t channels=fixed?1:MEM8(sp+24);
    uint32_t bits=fixed?16:MEM8(sp+16);
    uint32_t rate=fixed?22050:(MEM32(sp+20)&65535);
    uint32_t align=channels*bits/8;
    MEM16(wave)=1;
    MEM16(wave+16)=0;
    MEM16(wave+2)=(uint16_t)channels;
    MEM16(wave+14)=(uint16_t)bits;
    MEM32(wave+4)=rate;
    MEM16(wave+12)=(uint16_t)align;
    MEM32(wave+8)=align*rate;
    g_ebp=MEM32(sp+4);
    g_edi=MEM32(sp+8);
    g_esi=g_ebp+4;
    player_test(0);
    MEM32(desc)=0;
    g_eax=ad_word(AD_DEVICE);
    MEM32(desc+4)=0;
    MEM32(desc+8)=0;
    MEM32(desc)=20;
    MEM32(desc+12)=0;
    MEM32(desc+4)=0x100e8;
    MEM32(desc+16)=0;
    MEM32(desc+16)=wave;
    g_edx=desc;
    MEM32(desc+8)=g_edi;
    g_ecx=ad_word(g_eax);
    AD_METHOD(top,0x431ff6,g_ecx+12,g_eax,g_edx,g_esi,0);
    if (g_eax) ad_store(g_esi,0);
    else ad_store(g_ebp,g_edi);
    g_eax=fc_frame_low8(g_eax,!g_eax);
    g_edi=MEM32(sp-52);
    g_esi=MEM32(sp-48);
    g_ebp=MEM32(sp-44);
    player_add(sp-40,40);
    g_esp=sp+4;
}

void fc_guest_pcmfill(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+4);
    g_edx=MEM32(sp+8);
    g_ecx=ad_word(g_eax);
    g_eax=ad_word(g_eax+4);
    AD_CALL(sp,0x432032,FC_ENTRY(fc_guest_pcmupload),g_eax,g_edx,0,g_ecx);
    g_esp=sp+4;
}

/* Copy each returned span independently. A split can fall between any
   two bytes. MOVSD and the final MOVSB consume the live guest addresses. */
static void ad_pcm_span(uint32_t src,uint32_t dst,uint32_t bytes) {
    uint32_t words=bytes/4;
    for (uint32_t i=0;i<words;i++) {
        uint32_t v=ad_word(src);
        ad_store(dst,v);
        src+=4;
        dst+=4;
    }
    player_flags(FK_TEST,bytes,3,0);
    for (unsigned i=0;i<(bytes&3);i++) {
        uint32_t v=ad_byte(src++);
        ad_store8(dst++,v);
    }
    g_esi=src;
    g_edi=dst;
}

void fc_guest_pcmupload(void) {
    uint32_t sp=g_esp,top=sp-16;
    MEM32(sp-4)=g_ecx;
    MEM32(sp-8)=g_ebx;
    g_ebx=MEM32(sp+4);
    MEM32(sp-12)=g_esi;
    MEM32(sp-16)=g_edi;
    /* Lock reuses caller words as three of its four out parameters.
       Only the source pointer at +8 is still an input on return. */
    g_eax=ad_word(g_ebx);
    g_ecx=MEM32(sp+16);
    g_edx=MEM32(sp+12);
    AD_METHOD(top,0x43206b,g_eax+0x2c,g_ebx,g_edx,g_ecx,sp-4,sp+4,sp+16,sp+12,0);
    if (g_eax) {
        g_eax=fc_frame_low8(g_eax,0);
        ad_test8(0);
    } else {
        g_edi=MEM32(sp-4);
        player_test(g_edi);
        if (!g_edi) {
            g_edx=MEM32(sp+16);
            g_eax=ad_word(g_ebx);
            g_ecx=MEM32(sp+4);
            AD_METHOD(top,0x432094,g_eax+0x4c,g_ebx,0,g_ecx,g_edx,MEM32(sp+12));
            g_eax=fc_frame_low8(g_eax,0);
            ad_test8(0);
        } else {
            uint32_t source=MEM32(sp+8);
            ad_pcm_span(source,g_edi,MEM32(sp+4));
            g_edi=MEM32(sp+16);
            player_test(g_edi);
            if (g_edi) {
                ad_pcm_span(source+MEM32(sp+4),g_edi,MEM32(sp+12));
                g_edi=MEM32(sp+16);
            }
            uint32_t second=MEM32(sp+12);
            g_eax=MEM32(sp+4);
            g_ecx=ad_word(g_ebx);
            g_edx=MEM32(sp-4);
            AD_METHOD(top,0x4320ee,g_ecx+0x4c,g_ebx,g_edx,g_eax,g_edi,second);
            player_test(g_eax);
            g_eax=fc_frame_low8(g_eax,!g_eax);
        }
    }
    g_edi=MEM32(sp-16);
    g_esi=MEM32(sp-12);
    g_ebx=MEM32(sp-8);
    g_ecx=MEM32(sp-4);
    g_esp=sp+4;
}

/* Bound speech is identified by both the caller's key and a generation
   stored on the owner object. Clearing a binding leaves the old pointers. */
void fc_guest_speechbind(void) {
    g_eax=MEM32(g_esp+4);
    player_sub(g_eax,UINT32_MAX);
    ad_store(AD_BOUND_KEY,g_eax);
    if (g_eax!=UINT32_MAX) {
        g_eax=MEM32(g_esp+8);
        ad_store(AD_BOUND_OBJECT,g_eax);
        g_eax=ad_word(g_eax+8);
        ad_store(AD_BOUND_ID,g_eax);
    }
    g_esp+=4;
}
void fc_guest_speechmatches(void) {
    g_eax=ad_word(AD_BOUND_KEY);
    if (g_eax!=UINT32_MAX && MEM32(g_esp+4)==g_eax) {
        player_sub(g_eax,g_eax);
        g_eax=fc_frame_low8(g_eax,1);
    } else {
        g_eax=fc_frame_low8(g_eax,0);
        ad_test8(0);
    }
    g_esp+=4;
}
void fc_guest_speechowner(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+4);
    AD_CALL(sp,0x432995,FC_ENTRY(fc_guest_speechmatches),g_eax);
    if ((uint8_t)g_eax) {
        g_eax=ad_word(AD_BOUND_OBJECT);
        g_edx=ad_word(AD_BOUND_ID);
        g_ecx=ad_word(g_eax+8);
        player_sub(g_ecx,g_edx);
        if (g_ecx==g_edx) {
            g_esp=sp+4;
            return;
        }
    }
    g_eax=0;
    player_test(0);
    g_esp=sp+4;
}
void fc_guest_speechboost(void) {
    uint32_t sp=g_esp,top=sp-4;
    MEM32(top)=g_ebx;
    AD_CALL(top,0x4328c1,FC_ENTRY(fc_guest_speechget));
    g_ebx=g_eax;
    player_test(g_ebx);
    if (g_ebx) {
        g_eax=(uint32_t)((int32_t)g_eax>>1);
        g_ebx+=g_eax;
        player_sub(g_ebx,127);
        if ((int32_t)g_ebx>127) g_ebx=127;
        AD_CALL(top,0x4328da,FC_ENTRY(fc_guest_audioduck));
    }
    g_eax=fc_frame_low8(g_eax,g_ebx);
    g_ebx=MEM32(top);
    g_esp=sp+4;
}
void fc_guest_speechspatial(void) {
    uint32_t sp=g_esp,top=sp-8;
    g_eax=MEM32(sp+4);
    MEM32(sp-4)=g_esi; MEM32(top)=g_edi;
    AD_CALL(top,0x4328f7,FC_ENTRY(fc_guest_speechowner),g_eax);
    g_edi=g_eax;
    player_test(g_edi);
    if (g_edi) {
        g_esi=MEM32(sp+8);
        g_ecx=ad_word(g_edi+88);
        g_edx=ad_word(g_edi+80);
        AD_CALL(top,0x432914,FC_ENTRY(fc_guest_audio_prepare),g_edx,g_ecx,g_esi,0);
        player_test(g_eax);
        if (g_eax) {
            AD_CALL(top,0x432921,FC_ENTRY(fc_guest_audio_pan),g_esi);
            int32_t value=(int32_t)ad_sbyte(g_esi);
            g_edx=(uint32_t)(value+(value>>2));
            g_ecx=(uint32_t)(value>>1);
            int32_t scaled=(int32_t)(g_edx+g_ecx);
            g_ecx=fc_frame_low8(g_ecx,ad_byte(AD_DUCK));
            int32_t limit=(uint8_t)g_ecx?63:127;
            ad_store8(g_esi,(uint32_t)(scaled>limit?limit:scaled));
        } else {
            ad_store8(g_esi,0);
            ad_store8(g_esi+1,64);
        }
    }
    g_eax=g_edi!=0;
    player_test(g_edi);
    g_edi=MEM32(top); g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_audiostereo(void) {
    g_ecx=MEM32(g_esp+4);
    player_test(g_ecx);
    g_eax=g_ecx!=0;
    ad_store(AD_STEREO,g_eax);
    g_esp+=4;
}
static void ad_master(uint32_t field) {
    g_eax=MEM32(g_esp+4);
    if ((int32_t)g_eax<0) {
        player_test(g_eax);
        ad_store(field,0);
    } else {
        /* The intermediate maximum store is visible in the original. */
        player_sub(g_eax,127);
        ad_store(field,127);
        if (g_eax<=127) ad_store(field,g_eax);
    }
    g_esp+=4;
}
void fc_guest_effectslevel(void) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_effects((int)MEM32(g_esp+4));
#endif
    ad_master(AD_EFFECTS);
}
void fc_guest_speechlevel(void) { ad_master(AD_SPEECH); }
void fc_guest_speechget(void) { g_eax=ad_word(AD_SPEECH); g_esp+=4; }
void fc_guest_musicget(void) { g_eax=ad_word(AD_MUSIC); g_esp+=4; }
void fc_guest_musicmaster(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+4);
    int negative=(int32_t)g_eax<0;
    if (negative) {
        g_eax=0;
        player_test(0);
    } else {
        player_sub(g_eax,127);
        if (g_eax>127) g_eax=127;
    }
    ad_store(AD_MUSIC,g_eax);
    AD_CALL(sp,negative?0x432a30:0x432a49,FC_ENTRY(fc_guest_musiclevel),g_eax);
    g_esp=sp+4;
}
void fc_guest_musiclevel(void) {
    uint32_t sp=g_esp;
    g_eax=ad_word(PC_MUSIC_PLAYING);
    player_test(g_eax);
    if (g_eax) {
        g_eax=MEM32(sp+4);
        g_ecx=ad_word(PC_MUSIC_PLAYER);
        AD_CALL(sp,0x4325f9,FC_ENTRY(fc_guest_soundrefresh),g_ecx,64,g_eax,UINT32_MAX);
    }
    g_esp=sp+4;
}

/* Temporary speech ducking changes only the two active lists. Restore
   first revisits transient voices, then the same two lists. */
void fc_guest_audiorelevel(void) {
    uint32_t sp=g_esp,top=sp-4;
    MEM32(top)=g_esi;
    g_esi=MEM32(sp+4);
    while (g_esi) {
        g_eax=fc_frame_low8(g_eax,ad_byte(g_esi+5));
        if ((uint8_t)g_eax!=255) {
            fc_frame_cmp8(g_eax,255);
            g_ecx=ad_sbyte(g_esi+7);
            g_edx=(uint32_t)(int8_t)g_eax;
            g_eax=ad_sbyte(g_esi+6);
            AD_CALL(top,0x432aff,FC_ENTRY(fc_guest_soundrefresh),g_esi,g_eax,g_edx,g_ecx);
        }
        g_esi=ad_word(g_esi+32);
    }
    player_test(g_esi);
    g_esi=MEM32(top);
    g_esp=sp+4;
}
void fc_guest_audioduck(void) {
    uint32_t sp=g_esp;
    g_eax=ad_word(AD_SPATIAL_LIST);
    ad_store8(AD_DUCK,1);
    AD_CALL(sp,0x432abd,FC_ENTRY(fc_guest_audiorelevel),g_eax);
    g_ecx=ad_word(AD_OTHER_LIST);
    AD_CALL(sp,0x432acc,FC_ENTRY(fc_guest_audiorelevel),g_ecx);
    g_esp=sp+4;
}
void fc_guest_audiorestore(void) {
    uint32_t sp=g_esp;
    g_eax=fc_frame_low8(g_eax,ad_byte(AD_DUCK));
    ad_test8(g_eax);
    if ((uint8_t)g_eax) {
        g_eax=ad_word(AD_TRANSIENT);
        ad_store8(AD_DUCK,0);
        AD_CALL(sp,0x432b26,FC_ENTRY(fc_guest_audiorelevel),g_eax);
        g_ecx=ad_word(AD_SPATIAL_LIST);
        AD_CALL(sp,0x432b35,FC_ENTRY(fc_guest_audiorelevel),g_ecx);
        g_edx=ad_word(AD_OTHER_LIST);
        AD_CALL(sp,0x432b44,FC_ENTRY(fc_guest_audiorelevel),g_edx);
    }
    g_esp=sp+4;
}

/* Each of the 130 sample descriptors contains up to four 12-byte
   variants. Clearing a descriptor leaves the retired payload alone. */
void fc_guest_descriptorreset(void) {
    g_eax=pc_sound_descriptor(MEM32(g_esp+4));
    g_ecx=0;
    player_test(0);
    ad_store8(g_eax+PC_SAMPLE_PRIORITY,1);
    ad_store8(g_eax+PC_SAMPLE_VARIANTS,0);
    ad_store8(g_eax+PC_SAMPLE_LOOP,0);
    ad_store8(g_eax+PC_SAMPLE_CURSOR,0);
    ad_store8(g_eax+PC_SAMPLE_ACTIVE,0);
    ad_store8(g_eax+PC_SAMPLE_LIMIT,0);
    ad_store8(g_eax+PC_SAMPLE_GROUP,FC_SOUND_UNASSIGNED);
    ad_store(g_eax+PC_SAMPLE_HEAD,0);
    g_esp+=4;
}
static uint32_t ad_fill_map(uint32_t p,unsigned size) {
    for (unsigned i=0;i<size/4;i++) ad_store(p+i*4,UINT32_MAX);
    if (size&2) ad_store16(p+size-2,65535);
    return p+size;
}
void fc_guest_samplepoolreset(void) {
    uint32_t sp=g_esp,top=sp-8;
    MEM32(sp-4)=g_esi; MEM32(top)=g_edi;
    ad_store8(PC_SOUND_GROUP_COUNT,0);
    ad_fill_map(PC_SOUND_EVENT_ALIASES,FC_SOUND_COMMON);
    ad_fill_map(PC_SOUND_REQUEST_ALIASES,FC_SOUND_COMMON);
    g_edi=ad_fill_map(PC_SOUND_SHARED_ALIASES,FC_SOUND_ALIAS_LIMIT-FC_SOUND_COMMON);
    g_eax=UINT32_MAX; g_ecx=0; g_esi=0;
    player_test(0);
    do {
        AD_CALL(top,0x4327fd,FC_ENTRY(fc_guest_descriptorreset),g_esi);
        ++g_esi;
        player_sub(g_esi,FC_SOUND_GROUPS);
    } while ((int32_t)g_esi<FC_SOUND_GROUPS);
    g_edi=MEM32(top); g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_voicepoolinit(void) {
    uint32_t sp=g_esp,top=sp-8;
    MEM32(sp-4)=g_ebx; MEM32(top)=g_esi;
    g_ebx=0;
    ad_store(PC_VOICE_FREE_HEAD,PC_VOICE_POOL);
    ad_store(PC_VOICE_FREE_COUNT,PC_VOICE_CAPACITY);
    ad_store(AD_TRANSIENT,0);
    ad_store(0x4a1d18,0);
    ad_store(AD_SPATIAL_LIST,0);
    ad_store(0x4a1bf8,0);
    ad_store(AD_OTHER_LIST,0);
    ad_store(0x4a1570,0);
    g_eax=PC_VOICE_POOL;
    for (g_ecx=0;g_ecx<PC_VOICE_CAPACITY;g_ecx++) {
        ad_store8(g_eax+PC_VOICE_SLOT,g_ecx);
        g_edx=g_eax+PC_VOICE_BYTES;
        ad_store(g_eax+PC_VOICE_FREE_NEXT,g_edx);
        ad_store(g_eax+PC_VOICE_SERIAL,0);
        g_eax=g_edx;
    }
    player_sub(g_ecx,PC_VOICE_CAPACITY);
    ad_store(g_edx-PC_VOICE_BYTES+PC_VOICE_FREE_NEXT,0);
    AD_CALL(top,0x432ba5,FC_ENTRY(fc_guest_samplepoolreset));
    AD_CALL(top,0x432baa,FC_ENTRY(fc_guest_channelreset));
    g_eax=PC_CHANNEL_TABLE;
    for (g_ecx=2*FC_SOUND_PER_PLAYER;g_ecx;g_ecx--) {
        ad_store(g_eax+PC_CHANNEL_REMAINING,g_ebx);
        g_eax+=PC_CHANNEL_BYTES;
    }
    player_flags(FK_DEC,1,1,0);
    ad_store(PC_VOICE_PENDING_COUNT,g_ebx);
    g_esi=PC_LOOP_TABLE;
    do {
        AD_CALL(top,0x432bcc,FC_ENTRY(fc_guest_soundreserve));
        ad_store(g_esi+PC_LOOP_VOICE,g_eax);
        ad_store(g_esi+PC_LOOP_REQUESTED,g_ebx);
        g_esi+=PC_LOOP_BYTES;
        player_sub(g_esi,PC_LOOP_END);
    } while (g_esi<PC_LOOP_END);
    ad_store8(AD_DUCK,g_ebx);
    g_esi=MEM32(top); g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_audiopoolinit(void) {
    uint32_t sp=g_esp;
    AD_CALL(sp,0x432822,FC_ENTRY(fc_guest_audiostereo),1);
    AD_CALL(sp,0x43282c,FC_ENTRY(fc_guest_listener_count),0);
    AD_CALL(sp,0x432836,FC_ENTRY(fc_guest_effectslevel),127);
    AD_CALL(sp,0x432840,FC_ENTRY(fc_guest_musicmaster),127);
    AD_CALL(sp,0x43284a,FC_ENTRY(fc_guest_speechlevel),127);
    AD_CALL(sp,0x432852,FC_ENTRY(fc_guest_voicepoolinit));
    ad_store(AD_BOUND_KEY,UINT32_MAX);
    ad_store8(0x4a1484,0);
    ad_store8(AD_RUNNING,1);
    g_esp=sp+4;
}
void fc_guest_audiopoolend(void) { ad_store8(AD_RUNNING,0); g_esp+=4; }

void fc_guest_sampledrop(void) {
    uint32_t sp=g_esp,top=sp-16;
    g_ecx=fc_frame_low8(g_ecx,ad_byte(AD_ENABLED));
    g_eax=fc_frame_low8(g_eax,0);
    ad_test8(g_ecx);
    if (!(uint8_t)g_ecx) {
        g_esp=sp+4;
        return;
    }
    MEM32(sp-4)=g_edi; MEM32(sp-8)=g_esi;
    MEM32(sp-12)=g_ebp; MEM32(top)=g_ebx;
    g_ecx=(PC_SAMPLE_BYTES/4u)*MEM32(sp+4);
    g_esi=0;
    g_edx=ad_byte(PC_SOUND_DESCRIPTORS+4*g_ecx+PC_SAMPLE_VARIANTS);
    g_edi=PC_SOUND_DESCRIPTORS+4*g_ecx;
    player_test(g_edx);
    if (g_edx) {
        g_ebx=fc_frame_low16(g_ebx,MEM16(sp+8));
        g_ecx=g_edi;
        while (g_esi<g_edx) {
            g_ebp=fc_frame_low16(g_ebp,ad_byte(g_ecx));
            fc_frame_cmp16(g_ebp,g_ebx);
            if ((uint16_t)g_ebp==(uint16_t)g_ebx) break;
            ++g_esi;
            g_ecx+=PC_SAMPLE_VARIANT_BYTES;
            player_sub(g_esi,g_edx);
        }
        if (g_esi<g_edx) {
            g_edx=g_esi*3;
            g_ebx=g_edi+4*g_edx;
            g_eax=ad_word(g_ebx+8);
            g_ecx=ad_word(g_eax);
            AD_METHOD(top,0x43180b,g_ecx+8,g_eax);
            uint32_t count=ad_byte(g_edi+PC_SAMPLE_VARIANTS);
            ad_store8(g_edi+PC_SAMPLE_VARIANTS,count-1);
            g_eax=ad_word(g_edi+PC_SAMPLE_VARIANTS)&255;
            player_sub(g_esi,g_eax);
            if (g_esi!=g_eax) {
                /* Compact by moving the last variant into the gap. */
                g_eax=g_edi+g_eax*PC_SAMPLE_VARIANT_BYTES;
                g_ecx=ad_word(g_eax);
                ad_store(g_ebx,g_ecx);
                g_edx=ad_word(g_eax+4);
                ad_store(g_ebx+4,g_edx);
                g_eax=ad_word(g_eax+8);
                ad_store(g_ebx+8,g_eax);
            }
            g_eax=fc_frame_low8(g_eax,1);
        }
    }
    g_ebx=MEM32(top); g_ebp=MEM32(sp-12);
    g_esi=MEM32(sp-8); g_edi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_samplesclear(void) {
    uint32_t sp=g_esp,top=sp-12;
    MEM32(sp-4)=g_ebx; MEM32(sp-8)=g_esi; MEM32(top)=g_edi;
    g_edi=0;
    g_esi=PC_SOUND_DESCRIPTORS;
    do {
        g_ebx=ad_byte(g_esi+PC_SAMPLE_VARIANTS);
        player_test(g_ebx);
        while (g_ebx) {
            g_eax=fc_frame_low16(g_eax,ad_byte(g_esi));
            AD_CALL(top,0x431749,FC_ENTRY(fc_guest_sampledrop),g_edi,g_eax);
            player_flags(FK_DEC,g_ebx,1,g_flag_cf);
            --g_ebx;
        }
        g_esi+=PC_SAMPLE_BYTES;
        ++g_edi;
        player_sub(g_esi,PC_SOUND_DESCRIPTORS+FC_SOUND_GROUPS*PC_SAMPLE_BYTES);
    } while ((int32_t)g_esi<PC_SOUND_DESCRIPTORS+FC_SOUND_GROUPS*PC_SAMPLE_BYTES);
    g_edi=MEM32(top); g_esi=MEM32(sp-8); g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_audioreset(void) {
    uint32_t sp=g_esp,top=sp-4;
    MEM32(top)=g_esi;
    AD_CALL(top,0x431771,FC_ENTRY(fc_guest_samplesclear));
    g_esi=AD_DICTIONARY;
    do {
        g_eax=ad_word(g_esi);
        player_test(g_eax);
        if (g_eax) {
            AD_CALL(top,0x431782,FC_ENTRY(fc_guest_poolfree),g_eax);
            ad_store(g_esi,0);
        }
        g_esi+=4;
        player_sub(g_esi,AD_DICTIONARY+8);
    } while ((int32_t)g_esi<AD_DICTIONARY+8);
    AD_CALL(top,0x43179b,FC_ENTRY(fc_guest_samplepoolreset));
    ad_store8(AD_PREFIX_KEY,100);
    g_esi=MEM32(top);
    g_esp=sp+4;
}

/* RIFF output pointers are independent and optional. A zero-length data
   chunk can be superseded when its length was requested. Keep the last
   smpl header, including the chunk tag, for loop extraction. */
void fc_guest_riffchunks(void) {
    uint32_t sp=g_esp;
    fc_frame_save(sp);
    g_ebp=MEM32(sp+8);
    ad_store(AD_MARKER,0);
    if (g_ebp) ad_store(g_ebp,0);
    g_ebx=MEM32(sp+12);
    if (g_ebx) ad_store(g_ebx,0);
    g_edi=MEM32(sp+16);
    if (g_edi) ad_store(g_edi,0);
    g_ecx=MEM32(sp+4);
    g_edx=ad_word(g_ecx+4);
    g_eax=g_ecx+12;
    g_esi=ad_word(g_ecx+8);
    if (ad_word(g_ecx)!=0x46464952 || g_esi!=0x45564157) goto failed;
    g_esi=g_eax+g_edx-4;
    while (g_eax<g_esi) {
        g_ecx=ad_word(g_eax);
        g_edx=ad_word(g_eax+4);
        g_eax+=8;
        switch (g_ecx) {
        case 0x20746d66: /* fmt */
            if (g_ebp && !ad_word(g_ebp)) {
                if (g_edx<14) goto failed;
                ad_store(g_ebp,g_eax);
            }
            break;
        case 0x61746164: /* data */
            if ((g_ebx && !ad_word(g_ebx)) || (g_edi && !ad_word(g_edi))) {
                if (g_ebx) ad_store(g_ebx,g_eax);
                if (g_edi) ad_store(g_edi,g_edx);
            }
            break;
        case 0x6c706d73: /* smpl */
            g_ecx=g_eax-8;
            ad_store(AD_MARKER,g_ecx);
            break;
        }
        g_edx=(g_edx+1)&~1u;
        g_eax+=g_edx;
    }
    if (g_ebx && !ad_word(g_ebx)) goto failed;
    if (g_edi && !ad_word(g_edi)) goto failed;
    if (g_ebp) {
        uint32_t format=ad_word(g_ebp);
        if (!format) goto failed;
        player_sub(format,0);
    } else player_test(0);
    g_eax=1;
    fc_frame_restore(sp);
    g_esp=sp+4;
    return;
failed:
    g_eax=0;
    player_test(0);
    fc_frame_restore(sp);
    g_esp=sp+4;
}

/* Resource dispatch. A version-four Cshd owns one of two dictionary
   slots. A Cwav is submitted at most once and is then released, even
   when a matching sample fails to build. */
static int ad_keep_dictionary(void) {
    g_eax=ad_word(g_edx);
    uint32_t version=ad_half(g_eax);
    fc_frame_cmp16(version,4);
    if (version!=4) return 0;
    g_eax=AD_DICTIONARY;
    for (g_ecx=0;g_ecx<2;g_ecx++) {
        if (!ad_word(g_eax)) {
            ad_store(AD_DICTIONARY+g_ecx*4,g_edx);
            break;
        }
        g_eax+=4;
    }
    player_sub(g_ecx,2);
    return g_ecx!=2;
}

static int ad_find_wave(uint32_t sp,uint32_t top) {
    g_eax=ad_word(g_edx+28);
    g_ecx=AD_DICTIONARY;
    g_ebx=0;
    MEM32(sp-4)=g_eax;
    MEM32(sp-8)=g_ecx;
    do {
        g_eax=ad_word(g_ecx);
        if (g_eax) {
            g_edi=ad_word(g_eax);
            g_esi=0;
            if (ad_half(g_edi+2)) {
                do {
                    g_ebp=g_esi*3+3;
                    g_edx=0;
                    g_eax=ad_half(g_edi+g_esi*6+8);
                    g_ecx=ad_half(g_edi+g_ebp*2);
                    g_eax+=g_edi;
                    while (g_edx<g_ecx) {
                        g_ebp=ad_half(g_eax+2);
                        if (g_ebp==MEM32(sp-4)) {
                            /* The original replaces DX only. Keep the
                               resource pointer's high half in word two. */
                            g_edx=MEM32(sp+4);
                            uint32_t wave=ad_word(g_edx);
                            g_edx=fc_frame_low16(g_edx,ad_half(g_eax+2));
                            player_test(0);
                            g_ecx=ad_half(g_eax);
                            AD_CALL(top,0x431af8,FC_ENTRY(fc_guest_sampleadd),g_ecx,g_edx,wave,g_eax);
                            g_ebx=1;
                            break;
                        }
                        g_eax+=12;
                        ++g_edx;
                    }
                    if (g_ebx) break;
                    ++g_esi;
                    g_edx=ad_half(g_edi+2);
                } while (g_esi<g_edx);
                g_ecx=MEM32(sp-8);
                g_edx=MEM32(sp+4);
            }
        }
        player_test(g_ebx);
        if (g_ebx) return 1;
        g_ecx+=4;
        player_sub(g_ecx,AD_DICTIONARY+8);
        MEM32(sp-8)=g_ecx;
    } while ((int32_t)g_ecx<AD_DICTIONARY+8);
    return 0;
}

void fc_guest_audioresource(void) {
    uint32_t sp=g_esp,top=sp-24;
    g_eax=fc_frame_low8(g_eax,ad_byte(AD_ENABLED));
    fc_frame_save(sp-8);
    if ((uint8_t)g_eax) {
        g_edx=MEM32(sp+4);
        g_eax=ad_word(g_edx+24);
        uint32_t release=0x431b72;
        if (g_eax==0x43736864) {
            if (ad_keep_dictionary()) release=0;
        } else if (g_eax==0x43776176) {
            if (!ad_find_wave(sp,top)) release=0x431b34;
        } else player_sub(g_eax,0x43776176);
        if (release) AD_CALL(top,release,FC_ENTRY(fc_guest_poolfree),g_edx);
    }
    fc_frame_restore(sp-8);
    player_add(sp-8,8);
    g_esp=sp+4;
}

void fc_guest_sampleadd(void) {
    uint32_t sp=g_esp,top=sp-8;
    g_eax=fc_frame_low8(g_eax,ad_byte(AD_ENABLED));
    MEM32(sp-4)=g_ebx;
    g_ebx=fc_frame_low8(g_ebx,0);
    if (!(uint8_t)g_eax) {
        ad_test8(0);
    } else {
        fc_frame_cmp8(g_eax,g_ebx);
        g_eax=MEM32(sp+4);
        MEM32(top)=g_esi;
        g_esi=MEM32(sp+16);
        AD_CALL(top,0x431bab,FC_ENTRY(fc_guest_soundregister),g_esi,g_eax);
        player_sub(g_eax,UINT32_MAX);
        if (g_eax==UINT32_MAX) goto done;
        ad_store8(AD_CURRENT_KEY,g_eax);
        g_eax*=3;
        ad_store(AD_CURRENT_HEADER,g_esi);
        g_ecx=g_eax*5;
        g_esi=PC_SOUND_DESCRIPTORS+4*g_ecx;
        g_eax=fc_frame_low8(g_eax,ad_byte(g_esi+PC_SAMPLE_LIMIT));
        fc_frame_cmp8(g_eax,g_ebx);
        if (!(uint8_t)g_eax) goto done;
        g_eax=fc_frame_low8(g_eax,ad_byte(g_esi+PC_SAMPLE_VARIANTS));
        fc_frame_cmp8(g_eax,PC_SAMPLE_VARIANT_CAPACITY);
        if ((uint8_t)g_eax>=PC_SAMPLE_VARIANT_CAPACITY) goto done;
        g_edx=MEM32(sp+12);
        player_flags(FK_TEST,g_eax,255,0);
        g_eax=(g_eax&255)*3;
        g_ecx=g_esi+4*g_eax+4;
        AD_CALL(top,0x431bf4,FC_ENTRY(fc_guest_samplebuild),g_ecx,g_edx);
        ad_test8(g_eax);
        if ((uint8_t)g_eax) {
            /* The prefix path may have registered another variant here.
               Reload the live count at each store, just as on the PC. */
            g_edx=ad_byte(g_esi+PC_SAMPLE_VARIANTS)*3;
            ad_store8(g_esi+g_edx*4,MEM8(sp+8));
            g_ecx=ad_byte(g_esi+PC_SAMPLE_VARIANTS)*3;
            ad_store8(g_esi+g_ecx*4+1,g_ebx);
            g_eax=ad_byte(g_esi+PC_SAMPLE_VARIANTS);
            player_flags(FK_NARROW(FK_INC,24),g_eax<<24,1u<<24,0);
            g_eax=(g_eax+1)&255;
            g_ebx=fc_frame_low8(g_ebx,1);
            ad_store8(g_esi+PC_SAMPLE_VARIANTS,g_eax);
        }
done:
        g_esi=MEM32(top);
    }
    g_eax=fc_frame_low8(g_eax,g_ebx);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

/* A nonzero loop start splits off a prefix. Preserve the byte width
   from the input format even when the device uses the fixed format. */
static void ad_loop_bounds(uint32_t sp) {
    g_eax=ad_word(AD_MARKER);
    g_esi=MEM32(sp-20);
    player_sub(g_eax,0);
    if (!g_eax) return;
    g_edx=ad_word(g_eax+52);
    player_sub(g_edx,0);
    if (!g_edx) return;
    uint32_t last=ad_word(g_eax+56);
    uint32_t width=ad_half(g_esi+14)>>3;
    g_edi=width*g_edx;
    uint32_t size=(last-g_edx+1)*width;
    g_ecx=MEM32(sp+8);
    g_edx=size+g_edi;
    if (g_edx>g_ecx) {
        g_ecx-=g_edi;
        size=g_ecx;
    }
    MEM32(sp+8)=size;
    g_eax=MEM32(sp-24);
    MEM32(sp-16)=g_eax;
    player_add(g_eax,g_edi);
    MEM32(sp-24)=g_eax+g_edi;
}

/* Once the main upload succeeds, prefix registration is independent.
   Its key advances even when registration or either device service fails. */
static void ad_prefix(uint32_t sp,uint32_t top) {
    g_eax=ad_word(AD_CURRENT_HEADER);
    g_ecx=ad_word(g_eax);
    MEM32(sp-12)=g_ecx;
    g_ecx=fc_frame_low8(g_ecx,ad_byte(AD_PREFIX_KEY));
    g_edx=ad_word(g_eax+4);
    MEM32(top-4)=g_ecx;
    MEM32(sp-8)=g_edx;
    g_edx=sp-12;
    g_eax=ad_word(g_eax+8);
    MEM32(top-8)=g_edx;
    MEM32(sp-4)=g_eax;
    MEM8(sp-6)=0;
    MEM32(sp-4)=g_ebx;
    g_esp=top-8;
    ad_call(0x431d31,FC_ENTRY(fc_guest_soundregister),8);
    g_ecx=fc_frame_low8(g_ecx,ad_byte(AD_PREFIX_KEY)+1);
    g_ebx=fc_frame_low8(g_ebx,g_eax);
    ad_store8(AD_PREFIX_KEY,g_ecx);
    if ((uint8_t)g_ebx==255) return;
    g_eax=(uint32_t)(int8_t)g_ebx*15;
    g_esi=PC_SOUND_DESCRIPTORS+g_eax*4;
    g_eax=fc_frame_low8(g_eax,ad_byte(g_esi+PC_SAMPLE_LIMIT));
    if (!(uint8_t)g_eax) return;
    g_eax=fc_frame_low8(g_eax,ad_byte(g_esi+PC_SAMPLE_VARIANTS));
    if ((uint8_t)g_eax>=PC_SAMPLE_VARIANT_CAPACITY) return;
    g_edx=MEM32(sp-20);
    player_flags(FK_TEST,g_eax,255,0);
    g_eax&=255;
    g_ecx=g_eax*3;
    g_ebp=g_esi+g_ecx*4+4;
    AD_CALL(top,0x431d95,FC_ENTRY(fc_guest_pcmcreate),g_ebp,g_edi,g_edx,0,0,0);
    fc_frame_cmp8(g_eax,1);
    if ((uint8_t)g_eax!=1) return;
    g_eax=MEM32(sp-16);
    AD_CALL(top,0x431da7,FC_ENTRY(fc_guest_pcmfill),g_ebp,g_eax);
    ad_test8(g_eax);
    if (!(uint8_t)g_eax) {
        g_eax=ad_word(g_ebp+4);
        g_ecx=ad_word(g_eax);
        AD_METHOD(top,0x431df9,g_ecx+8,g_eax);
        ad_store(g_ebp+4,0);
        return;
    }
    g_ecx=ad_byte(g_esi+PC_SAMPLE_VARIANTS)*3;
    ad_store8(g_esi+g_ecx*4,g_ebx);
    g_edx=ad_byte(g_esi+PC_SAMPLE_VARIANTS)*3;
    ad_store8(g_esi+g_edx*4+1,0);
    uint32_t count=ad_byte(g_esi+PC_SAMPLE_VARIANTS);
    ad_store8(g_esi+PC_SAMPLE_VARIANTS,count+1);
    g_eax=ad_sbyte(AD_CURRENT_KEY)*15;
    ad_store8(PC_SOUND_DESCRIPTORS+g_eax*4+PC_SAMPLE_PREFIX,g_ebx);
}

void fc_guest_samplebuild(void) {
    uint32_t sp=g_esp,top=sp-44;
    fc_frame_save(sp-28);
    g_ecx=sp-24;
    g_eax=MEM32(sp+8);
    g_edx=sp-20;
    g_ebx=0; g_edi=0;
    player_test(0);
    MEM8(sp-25)=0;
    AD_CALL(top,0x431c54,FC_ENTRY(fc_guest_riffchunks),g_eax,g_edx,g_ecx,sp+8);
    if (g_eax) {
        ad_loop_bounds(sp);
        uint32_t fmt=g_esi;
        g_eax=MEM32(sp+8);
        g_esi=MEM32(sp+4);
        AD_CALL(top,0x431cbe,FC_ENTRY(fc_guest_pcmcreate),g_esi,g_eax,fmt,g_ebx,g_ebx,g_ebx);
        fc_frame_cmp8(g_eax,1);
        if ((uint8_t)g_eax==1) {
            g_ecx=MEM32(sp-24);
            AD_CALL(top,0x431cd0,FC_ENTRY(fc_guest_pcmfill),g_esi,g_ecx);
            ad_test8(g_eax);
            if ((uint8_t)g_eax) MEM8(sp-25)=1;
            else {
                g_eax=ad_word(g_esi+4);
                g_edx=ad_word(g_eax);
                AD_METHOD(top,0x431ce9,g_edx+8,g_eax);
                ad_store(g_esi+4,g_ebx);
            }
        }
        if (MEM8(sp-25) && g_edi) {
            player_sub(g_edi,g_ebx);
            ad_prefix(sp,top);
        }
    }
    g_eax=fc_frame_low8(g_eax,MEM8(sp-25));
    fc_frame_restore(sp-28);
    player_add(sp-28,28);
    g_esp=sp+4;
}

/* Speech lifecycle. The two stop paths finish in the stream code without
   pushing a new return word. Keep the active guest owner on those jumps. */
static void ad_release_speech(void) {
    FcSpeechRelease change=fc_speech_release(ad_byte(STREAM_STATE),FC_SPEECH_VOICE);
    g_eax=fc_frame_low8(g_eax,change.cleared);
    player_flags(FK_NARROW(FK_TEST,24),g_eax<<24,(uint32_t)FC_SPEECH_PLAYING<<24,0);
    ad_store8(STREAM_STATE,g_eax);
    if (change.finish) {
        g_eax|=FC_SPEECH_FINISHED;
        ad_test8(g_eax);
        ad_store8(STREAM_STATE,g_eax);
    }
    g_esp+=4;
}
void fc_guest_speechrelease(void) { ad_release_speech(); }
void fc_guest_speechstop(void) {
    uint32_t sp=g_esp;
    uint32_t playing=ad_word(AD_ACTIVE);
    player_sub(playing,1);
    if (playing==1) {
        g_eax=fc_frame_low8(g_eax,ad_byte(AD_POSITIONAL));
        ad_store(AD_ACTIVE,0);
        ad_test8(g_eax);
        if (!(uint8_t)g_eax) AD_CALL(sp,0x4321ec,FC_ENTRY(fc_guest_audiorestore));
    }
    AD_CALL(sp,0x4321f6,FC_ENTRY(fc_guest_voice_release),AD_HANDLE);
    ad_store(AD_END,0);
    ad_release_speech();
}
void fc_guest_speechactive(void) {
    uint32_t value=ad_word(AD_ACTIVE);
    player_sub(value,1);
    g_eax=fc_frame_low8(g_eax,value==1);
    g_esp+=4;
}
void fc_guest_speechrecord(void) {
    uint32_t sp=g_esp;
    AD_CALL(sp,0x432455,FC_ENTRY(fc_guest_voice_valid),AD_HANDLE);
    g_ecx=ad_word(AD_HANDLE);
    uint32_t mask=(uint8_t)g_eax==1?UINT32_MAX:0;
    player_flags(FK_TEST,mask,g_ecx,0);
    g_eax=mask&g_ecx;
    g_esp=sp+4;
}

static int ad_speech_expired(void) {
    g_eax=ad_word(AD_END);
    if (!g_eax) {
        g_eax=ad_word(AD_ACTIVE);
        player_test(g_eax);
        return g_eax!=0;
    }
    g_ecx=ad_word(STREAM_TIME);
    enum FcSpeechTime interval=fc_speech_time(g_eax,g_ecx);
    g_edx=g_ecx+FC_SPEECH_TIMEOUT;
    player_sub(g_eax,g_edx);
    if (interval==FC_SPEECH_FAR) return 1;
    player_sub(g_eax,g_ecx);
    return interval==FC_SPEECH_PAST;
}

void fc_guest_speechtick(void) {
    uint32_t sp=g_esp,top=sp-24;
    MEM32(top)=g_esi;
    if (ad_speech_expired()) {
        ad_store(AD_END,0);
        AD_CALL(top,0x432146,FC_ENTRY(fc_guest_speechstop));
    }
    g_eax=fc_frame_low8(g_eax,ad_byte(AD_ENABLED));
    if (!(uint8_t)g_eax) goto done;
    g_eax=ad_word(AD_ACTIVE);
    if (!g_eax) goto done;
    g_eax=fc_frame_low8(g_eax,ad_byte(AD_POSITIONAL));
    ad_test8(g_eax);
    if (!(uint8_t)g_eax) goto done;
    g_ecx=ad_word(AD_SPEAKER);
    g_eax=sp-20;
    AD_CALL(top,0x432172,FC_ENTRY(fc_guest_speechspatial),g_ecx,g_eax);
    ad_test8(g_eax);
    if ((uint8_t)g_eax) {
        AD_CALL(top,0x432183,FC_ENTRY(fc_guest_voice_valid),AD_HANDLE);
        fc_frame_cmp8(g_eax,1);
        if ((uint8_t)g_eax==1) {
            g_edx=ad_word(AD_HANDLE);
            g_eax=(uint32_t)(int8_t)MEM8(sp-20);
            g_ecx=ad_word(g_edx+24);
            g_esi=g_edx+24;
            AD_CALL(top,0x4321a2,FC_ENTRY(fc_guest_samplegain),g_ecx,g_eax);
            g_edx=(uint32_t)(int8_t)MEM8(sp-19);
            g_eax=ad_word(g_esi);
            AD_CALL(top,0x4321b3,FC_ENTRY(fc_guest_samplepan),g_eax,g_edx);
            goto done;
        }
    }
    AD_CALL(top,0x4321c0,FC_ENTRY(fc_guest_speechstop));
done:
    g_esi=MEM32(top);
    player_add(sp-20,20);
    g_esp=sp+4;
}

static void ad_speech_start_levels(uint32_t sp,uint32_t top) {
    uint32_t pan;
    g_eax=fc_frame_low8(g_eax,ad_byte(AD_POSITIONAL));
    ad_test8(g_eax);
    if ((uint8_t)g_eax) {
        g_eax=ad_word(AD_SPEAKER);
        g_edx=sp-20;
        AD_CALL(top,0x432252,FC_ENTRY(fc_guest_speechspatial),g_eax,g_edx);
        ad_test8(g_eax);
        if (!(uint8_t)g_eax) {
            AD_CALL(top,0x432277,FC_ENTRY(fc_guest_speechstop));
            g_edi=0;
            return;
        }
        g_ecx=(uint32_t)(int8_t)MEM8(sp-20);
        g_edx=ad_word(g_esi);
        AD_CALL(top,0x432267,FC_ENTRY(fc_guest_samplegain),g_edx,g_ecx);
        pan=g_eax=(uint32_t)(int8_t)MEM8(sp-19);
    } else {
        AD_CALL(top,0x432280,FC_ENTRY(fc_guest_speechboost));
        g_edx=(uint32_t)(int8_t)g_eax;
        g_eax=ad_word(g_esi);
        AD_CALL(top,0x43228c,FC_ENTRY(fc_guest_samplegain),g_eax,g_edx);
        pan=64;
    }
    g_ecx=ad_word(g_esi);
    AD_CALL(top,0x432299,FC_ENTRY(fc_guest_samplepan),g_ecx,pan);
}

void fc_guest_speechstart(void) {
    uint32_t sp=g_esp,top=sp-28;
    player_sub(sp,20);
    MEM32(sp-24)=g_esi; MEM32(top)=g_edi;
    AD_CALL(top,0x43221a,FC_ENTRY(fc_guest_voice_valid),AD_HANDLE);
    fc_frame_cmp8(g_eax,1);
    if ((uint8_t)g_eax==1) {
        g_edi=ad_word(AD_HANDLE);
        g_eax=ad_word(g_edi+24);
        g_esi=g_edi+24;
        g_ecx=ad_word(g_eax);
        AD_METHOD(top,0x43223b,g_ecx+0x34,g_eax,0);
        ad_speech_start_levels(sp,top);
        player_test(g_edi);
        if (g_edi) {
            g_edi=ad_word(g_edi+24);
            g_edx=ad_word(g_edi);
            AD_METHOD(top,0x4322b1,g_edx+0x30,g_edi,0,0,0);
            player_test(g_eax);
            if (g_eax) AD_CALL(top,0x4322e9,FC_ENTRY(fc_guest_speechstop));
            else {
                g_eax=ad_word(STREAM_TIME);
                g_ecx=ad_word(AD_DURATION);
                ad_store(AD_ACTIVE,1);
                ad_store(AD_END,g_ecx+g_eax);
            }
        }
    }
    g_ecx=ad_word(AD_ACTIVE);
    g_eax=g_ecx==1;
    g_edi=MEM32(top); g_esi=MEM32(sp-24);
    player_add(sp-20,20);
    g_esp=sp+4;
}

static int ad_prepare_speech(uint32_t sp,uint32_t top) {
    AD_CALL(top,0x43235f,FC_ENTRY(fc_guest_voice_bind),AD_HANDLE,g_esi);
    g_edi=MEM32(sp+4);
    AD_CALL(top,0x43236c,FC_ENTRY(fc_guest_speechmatches),g_edi);
    ad_test8(g_eax);
    int matched=(uint8_t)g_eax!=0;
    ad_store8(AD_POSITIONAL,(unsigned)matched);
    ad_store(AD_SPEAKER,matched?g_edi:UINT32_MAX);
    g_edi=MEM32(sp+8);
    g_eax=sp-8;
    AD_CALL(top,0x4323ad,FC_ENTRY(fc_guest_pcmcreate),g_eax,g_edi,0,8,22050,1);
    fc_frame_cmp8(g_eax,1);
    if ((uint8_t)g_eax!=1) return 0;
    g_edx=MEM32(sp+12);
    g_ecx=MEM32(sp-4);
    g_eax=sp-8;
    ad_store(g_esi+24,g_ecx);
#ifdef FC_DESKTOP_PLAYER
    /* Radio and positional lines both pass here before the first Play.
       The original speech master also controls movies. Leave it intact. */
    fc_session_speech_buffer(g_ecx);
#endif
    AD_CALL(top,0x4323ca,FC_ENTRY(fc_guest_pcmfill),g_eax,g_edx);
    fc_frame_cmp8(g_eax,1);
    return (uint8_t)g_eax==1;
}

void fc_guest_speechload(void) {
    uint32_t sp=g_esp,top=sp-16;
    g_eax=fc_frame_low8(g_eax,ad_byte(AD_ENABLED));
    MEM32(sp-12)=g_esi; MEM32(top)=g_edi;
    g_esi=0;
    ad_test8(g_eax);
    if (!(uint8_t)g_eax) goto done;
    AD_CALL(top,0x432324,FC_ENTRY(fc_guest_speechactive));
    ad_test8(g_eax);
    if ((uint8_t)g_eax) AD_CALL(top,0x43232d,FC_ENTRY(fc_guest_speechstop));
    ad_store(AD_END,0);
    AD_CALL(top,0x432347,FC_ENTRY(fc_guest_voice_alloc),127,10,0,255);
    g_esi=g_eax;
    player_test(g_esi);
    if (g_esi) {
        if (ad_prepare_speech(sp,top)) {
            /* The PC stores the computed duration first and replaces it
               with 2100 only above 3000. Keep the unbounded value in EDX. */
            int32_t scaled=(int32_t)(g_edi*300u);
            g_edx=(uint32_t)(scaled/22050);
            g_ecx=scaled<0;
            ad_store(AD_DURATION,g_edx);
            if ((int32_t)g_edx>3000) ad_store(AD_DURATION,2100);
        } else {
            AD_CALL(top,0x43241d,FC_ENTRY(fc_guest_voice_release),AD_HANDLE);
            g_esi=0;
        }
    }
done:
    g_eax=g_esi!=0;
    g_edi=MEM32(top); g_esi=MEM32(sp-12);
    player_add(sp-8,8);
    g_esp=sp+4;
}

/* Music. One voice reserves a nine-segment ring. The four-slot packet
   queue is a separate stream service. Leave all its calls in place. */
void fc_guest_musicfree(void) {
    uint32_t sp=g_esp;
    g_eax=ad_word(PC_MUSIC_PLAYER);
    player_test(g_eax);
    if (g_eax) {
        AD_CALL(sp,0x43247a,FC_ENTRY(fc_guest_voice_stop_if),g_eax);
        ad_store(PC_MUSIC_PLAYER,0);
    }
    ad_store(PC_MUSIC_PLAYING,0);
    g_esp=sp+4;
}
void fc_guest_musicreserve(void) {
    uint32_t sp=g_esp,top=sp-8;
    g_eax=fc_frame_low8(g_eax,ad_byte(AD_ENABLED));
    ad_test8(g_eax);
    if ((uint8_t)g_eax) {
        ad_store(PC_MUSIC_PLAYING,0);
        g_esp=top;
        AD_CALL(top,0x4324b6,FC_ENTRY(fc_guest_soundreserve));
        player_test(g_eax);
        ad_store(PC_MUSIC_PLAYER,g_eax);
        if (g_eax) {
            g_eax=top;
            AD_CALL(top,0x4324d9,FC_ENTRY(fc_guest_pcmcreate),g_eax,FC_MUSIC_RING_BYTES,0,8,14260,2);
            fc_frame_cmp8(g_eax,1);
            if ((uint8_t)g_eax==1) {
                g_edx=ad_word(PC_MUSIC_PLAYER);
                g_ecx=MEM32(sp-4);
                ad_store(g_edx+PC_MUSIC_BUFFER,g_ecx);
            } else {
                g_eax=ad_word(PC_MUSIC_PLAYER);
                AD_CALL(top,0x4324fc,FC_ENTRY(fc_guest_voice_stop_if),g_eax);
                ad_store(PC_MUSIC_PLAYER,0);
            }
        }
    }
    player_add(top,8);
    g_esp=sp+4;
}

void fc_guest_musicstart(void) {
    uint32_t sp=g_esp,top=sp-8;
    g_eax=fc_frame_low8(g_eax,ad_byte(AD_ENABLED));
    MEM32(sp-4)=g_ebx; MEM32(top)=g_esi;
    g_ebx=g_esi=0;
    fc_frame_cmp8(g_eax,0);
    if (!(uint8_t)g_eax) goto done;
    g_eax=ad_word(PC_MUSIC_PLAYER);
    player_sub(g_eax,0);
    if (!g_eax) goto done;
    uint32_t playing=ad_word(PC_MUSIC_PLAYING);
    player_sub(playing,0);
    if (playing) {
        g_eax=ad_word(g_eax+PC_MUSIC_BUFFER);
        g_ecx=ad_word(g_eax);
        AD_METHOD(top,0x43254e,g_ecx+0x48,g_eax);
        g_eax=ad_word(PC_MUSIC_PACKET);
        player_sub(g_eax,0);
        if (g_eax) {
            AD_CALL(top,0x43255c,FC_ENTRY(fc_guest_deferbuffer),g_eax,0);
            ad_store(PC_MUSIC_PACKET,0);
        }
        ad_store(PC_MUSIC_PLAYING,0);
    }
    ad_store(PC_MUSIC_AVAILABLE,FC_MUSIC_SEGMENTS);
    ad_store(PC_MUSIC_WRITE,0);
    ad_store(PC_MUSIC_PREVIOUS,0);
    ad_store(PC_MUSIC_TICKS,FC_MUSIC_SEGMENT_TICKS);
    AD_CALL(top,0x432590,FC_ENTRY(fc_guest_musicrefill));
    g_esi=g_eax;
    player_sub(g_esi,0);
    if (!g_esi) goto done;
    /* The first prefill controls success. An empty second prefill does
       not cancel the Seek, Play or level calls. */
    ad_store(PC_MUSIC_PLAYING,1);
    AD_CALL(top,0x4325a5,FC_ENTRY(fc_guest_musicrefill));
    g_edx=ad_word(PC_MUSIC_PLAYER);
    g_eax=ad_word(g_edx+PC_MUSIC_BUFFER);
    g_ecx=ad_word(g_eax);
    AD_METHOD(top,0x4325b7,g_ecx+0x34,g_eax,0);
    g_edx=ad_word(PC_MUSIC_PLAYER);
    g_eax=ad_word(g_edx+PC_MUSIC_BUFFER);
    g_ecx=ad_word(g_eax);
    AD_METHOD(top,0x4325ca,g_ecx+0x30,g_eax,0,0,1);
    AD_CALL(top,0x4325cd,FC_ENTRY(fc_guest_musicget));
    AD_CALL(top,0x4325d3,FC_ENTRY(fc_guest_musiclevel),g_eax);
done:
    g_eax=g_esi;
    g_esi=MEM32(top); g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

static void ad_release_music(void) {
    uint32_t sp=g_esp;
    g_eax=ad_word(STREAM_ENABLED);
    player_test(g_eax);
    if (g_eax) {
        uint32_t flags=ad_byte(STREAM_STATE);
        player_flags(FK_NARROW(FK_TEST,24),flags<<24,(uint32_t)FC_SPEECH_LOADING<<24,0);
        if (!(flags&FC_SPEECH_LOADING)) ad_store8(STREAM_RESUME_MUSIC,1);
        AD_CALL(sp,0x417819,FC_ENTRY(fc_guest_drainbuffers));
        ad_store(STREAM_ENABLED,0);
    }
    g_esp=sp+4;
}
void fc_guest_musicrelease(void) { ad_release_music(); }
void fc_guest_musicstop(void) {
    uint32_t sp=g_esp;
    g_eax=ad_word(PC_MUSIC_PLAYING);
    if (g_eax) {
        g_eax=ad_word(PC_MUSIC_PLAYER);
        player_test(g_eax);
        if (g_eax) {
            g_eax=ad_word(g_eax+PC_MUSIC_BUFFER);
            g_ecx=ad_word(g_eax);
            AD_METHOD(sp,0x432628,g_ecx+0x48,g_eax);
        }
        ad_store(PC_MUSIC_PLAYING,0);
    }
    g_eax=ad_word(PC_MUSIC_PACKET);
    player_test(g_eax);
    if (g_eax) {
        AD_CALL(sp,0x432641,FC_ENTRY(fc_guest_deferbuffer),g_eax,0);
        ad_store(PC_MUSIC_PACKET,0);
    }
    ad_release_music();
}

void fc_guest_musicrefill(void) {
    uint32_t sp=g_esp,top=sp-8;
    g_eax=ad_word(PC_MUSIC_PACKET);
    MEM32(sp-4)=g_esi; MEM32(top)=g_edi;
    g_edi=g_esi=0;
    player_test(g_eax);
    if (g_eax) {
        AD_CALL(top,0x432672,FC_ENTRY(fc_guest_deferbuffer),g_eax,1);
        g_eax=0;
        ad_store(PC_MUSIC_PACKET,0);
    }
    g_ecx=ad_word(PC_MUSIC_AVAILABLE);
    player_test(g_ecx);
    if (!g_ecx) goto done;
    AD_CALL(top,0x43268b,FC_ENTRY(fc_guest_takebuffer));
    ad_store(PC_MUSIC_PACKET,g_eax);
    if (g_eax) {
        g_edi=fc_music_payload_size(ad_word(g_eax+PC_PACKET_LENGTH));
        g_esi=g_eax+FC_MUSIC_HEADER_BYTES;
    } else {
        /* Starvation still rechecks availability. Neither arm submits
           silence or advances the ring without a source packet. */
        if (ad_word(PC_MUSIC_AVAILABLE)>=8) g_esi=0;
    }
    player_test(g_esi);
    if (!g_esi) goto done;
    g_ecx=ad_word(PC_MUSIC_PLAYER);
    g_eax=ad_word(PC_MUSIC_WRITE);
    MEM32(top-4)=g_edi; MEM32(top-8)=g_eax;
    g_edx=ad_word(g_ecx+PC_MUSIC_BUFFER);
    MEM32(top-12)=g_esi; MEM32(top-16)=g_edx;
    g_esp=top-16;
    ad_call(0x4326c5,FC_ENTRY(fc_guest_pcmupload),16);
    /* A submitted packet consumes one segment even after upload failure. */
    g_eax=ad_word(PC_MUSIC_WRITE);
    g_esi=ad_word(PC_MUSIC_AVAILABLE);
    FcMusicWrite next=fc_music_submitted(g_eax,g_esi);
    g_eax=next.offset;
    g_esi=next.available;
    player_sub(g_eax,FC_MUSIC_RING_BYTES);
    ad_store(PC_MUSIC_AVAILABLE,g_esi);
    ad_store(PC_MUSIC_WRITE,g_eax);
    if (next.wrap) ad_store(PC_MUSIC_WRITE,0);
    g_eax=ad_word(PC_MUSIC_PACKET);
done:
    g_edi=MEM32(top); g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

static void ad_music_cursor(void) {
    uint32_t sp=g_esp,top=sp-8;
    MEM32(sp-4)=g_ecx;
    g_eax=ad_word(PC_MUSIC_PLAYING);
    player_test(g_eax);
    if (g_eax) {
        g_eax=ad_word(PC_MUSIC_PLAYER);
        MEM32(top)=g_esi;
        g_esi=0;
        player_test(0);
        g_edx=sp-4;
        g_eax=ad_word(g_eax+PC_MUSIC_BUFFER);
        g_ecx=ad_word(g_eax);
        AD_METHOD(top,0x43272e,g_ecx+0x10,g_eax,g_edx,0);
        player_test(g_eax);
        if (!g_eax) {
            g_ecx=ad_word(PC_MUSIC_PREVIOUS);
            MEM32(sp-12)=g_edi;
            g_esp=sp-12;
            g_edi=MEM32(sp-4);
            FcMusicCursor movement=fc_music_cursor(g_ecx,g_edi);
            g_esi=movement.wrapped_segments;
            g_ecx=movement.previous_segment;
            g_eax=ad_word(PC_MUSIC_AVAILABLE);
            g_edx=movement.consumed;
            FcMusicCapacity space=fc_music_capacity(g_eax,g_edx);
            g_eax=space.value;
            player_sub(g_eax,FC_MUSIC_SEGMENTS);
            ad_store(PC_MUSIC_AVAILABLE,g_eax);
            if (space.clamp) ad_store(PC_MUSIC_AVAILABLE,FC_MUSIC_SEGMENTS);
            ad_store(PC_MUSIC_PREVIOUS,g_edi);
            g_edi=MEM32(sp-12);
        }
        /* A failed cursor query still gives the FIFO a refill attempt. */
        AD_CALL(top,0x432793,FC_ENTRY(fc_guest_musicrefill));
        g_esi=MEM32(top);
    }
    g_ecx=MEM32(sp-4);
    g_esp=sp+4;
}
void fc_guest_musictick(void) { ad_music_cursor(); }
void fc_guest_musiccursor(void) { ad_music_cursor(); }

void fc_guest_musicqueued(void) {
    g_ecx=ad_word(PC_MUSIC_AVAILABLE);
    player_sub(FC_MUSIC_SEGMENTS,g_ecx);
    int64_t product=fc_music_queued_ticks(g_ecx,ad_word(PC_MUSIC_TICKS));
    g_eax=(uint32_t)product;
    /* The translated two-operand IMUL retained the preceding SUB flags.
       Preserve that representation where it already gives the PC CF/OF.
       Only the two defined IMUL bits change on a discrepancy. */
    uint32_t mul_flags=product!=(int32_t)g_eax?0x801u:0;
    uint32_t prior=recomp_eflags(g_flag_k,g_flag_a,g_flag_b,g_flag_cf,1);
    if ((prior&0x801u)!=mul_flags)
        player_flags(FK_EFLAGS,(prior&~0x801u)|mul_flags,0,mul_flags&1);
    g_esp+=4;
}

/* Device startup. The callback is stdcall and owns all four incoming
   words. Enumeration and creation stay behind the existing IAT thunks. */
void fc_guest_audiochoose(void) {
    uint32_t sp=g_esp,top=sp-8;
    MEM32(sp-4)=g_esi; MEM32(top)=g_edi;
    g_esi=MEM32(sp+4);
    player_test(g_esi);
    if (!g_esi) goto next;
    g_edi=MEM32(sp+8);
    AD_CALL(top,0x431648,FC_ENTRY(fc_guest_findtext),g_edi,0x48b7c0);
    player_test(g_eax);
    if (g_eax) {
        /* Direct match. Copy in guest order in case the addresses alias. */
        g_eax=MEM32(sp+16);
        g_ecx=ad_word(g_esi);
        ad_store(g_eax,g_ecx);
        g_edx=ad_word(g_esi+4);
        ad_store(g_eax+4,g_edx);
        g_ecx=ad_word(g_esi+8);
        ad_store(g_eax+8,g_ecx);
        g_edx=ad_word(g_esi+12);
        ad_store(g_eax+12,g_edx);
        g_eax=0;
        player_test(0);
        goto done;
    }
    AD_CALL(top,0x43167b,FC_ENTRY(fc_guest_findtext),g_edi,0x48b7b8);
    player_test(g_eax);
    if (g_eax) {
        g_eax=ad_word(g_esi);
        ad_store(AD_PRIMARY,g_eax);
        g_ecx=ad_word(g_esi+4);
        ad_store(AD_PRIMARY+4,g_ecx);
        g_edx=ad_word(g_esi+8);
        ad_store(AD_PRIMARY+8,g_edx);
        g_eax=ad_word(g_esi+12);
        ad_store(AD_PRIMARY+12,g_eax);
    }
    g_ecx=MEM32(sp+16);
    g_edx=ad_word(AD_PRIMARY);
    ad_store(g_ecx,g_edx);
    g_eax=ad_word(AD_PRIMARY+4);
    ad_store(g_ecx+4,g_eax);
    g_edx=ad_word(AD_PRIMARY+8);
    ad_store(g_ecx+8,g_edx);
    g_eax=ad_word(AD_PRIMARY+12);
    ad_store(g_ecx+12,g_eax);
next:
    g_eax=1;
done:
    g_edi=MEM32(top); g_esi=MEM32(sp-4);
    g_esp=sp+20;
}

void fc_guest_audioclose(void) {
    uint32_t sp=g_esp;
    g_eax=fc_frame_low8(g_eax,ad_byte(AD_ENABLED));
    ad_test8(g_eax);
    if ((uint8_t)g_eax) {
        AD_CALL(sp,0x4316e9,FC_ENTRY(fc_guest_musicfree));
        AD_CALL(sp,0x4316f0,FC_ENTRY(fc_guest_soundenable),0);
        AD_CALL(sp,0x4316f8,FC_ENTRY(fc_guest_audioreset));
        AD_CALL(sp,0x4316fd,FC_ENTRY(fc_guest_audiopoolend));
        g_eax=ad_word(AD_DEVICE);
        player_test(g_eax);
        if (g_eax) {
            g_ecx=ad_word(g_eax);
            AD_METHOD(sp,0x43170e,g_ecx+8,g_eax);
            ad_store(AD_DEVICE,0);
        }
        ad_store8(AD_ENABLED,0);
    }
    g_esp=sp+4;
}

void fc_guest_audioopen(void) {
    uint32_t sp=g_esp,top=sp-16;
    player_sub(sp,16);
    AD_CALL(top,0x431593,FC_ENTRY(fc_guest_audioclose));
    g_eax=0;
    player_test(0);
    g_ecx=top;
    ad_store(AD_DICTIONARY,0);
    ad_store(AD_DICTIONARY+4,0);
    AD_THUNK(top,0x4315ae,FC_ENTRY(fc_guest_soundenumhost),0x431630,g_ecx);
    g_edx=top;
    AD_THUNK(top,0x4315bf,FC_ENTRY(fc_guest_soundcreatehost),g_edx,AD_DEVICE,0);
    player_test(g_eax);
    if (g_eax) {
        AD_THUNK(top,0x4315d1,FC_ENTRY(fc_guest_soundcreatehost),0,AD_DEVICE,0);
        player_test(g_eax);
    }
    if (g_eax) g_eax=fc_frame_low8(g_eax,0);
    else {
        g_eax=ad_word(AD_DEVICE);
        g_edx=ad_word(AD_WINDOW);
        g_ecx=ad_word(g_eax);
        AD_METHOD(top,0x4315f1,g_ecx+0x18,g_eax,g_edx,2);
        AD_CALL(top,0x4315f4,FC_ENTRY(fc_guest_audiopoolinit));
        ad_store(AD_ACTIVE,0);
        ad_store(AD_HANDLE,0);
        ad_store(AD_HANDLE+4,0);
        ad_store8(AD_ENABLED,1);
        AD_CALL(top,0x43161e,FC_ENTRY(fc_guest_musicreserve));
        g_eax=fc_frame_low8(g_eax,1);
    }
    player_add(top,16);
    g_esp=sp+4;
}
