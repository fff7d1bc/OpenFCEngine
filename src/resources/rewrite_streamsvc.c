/* Resource input and the two rings that pass music chunks between
   the parser and the audio service. Guest addresses and live call
   boundaries are isolated here for comparison with the PC behavior. */
#include "core/play_session.h"
#include "native_streamsvc.h"
#include "rendering/rewrite_draw_layout.h"
#include "rewrite_streamsvc_frame.h"

#include "rewrite_stream_layout.h"
#ifdef FC_DESKTOP_PLAYER
#include "rendering/opengl/texture_source.h"
#endif

/* A chunk holds a reference to its enclosing read buffer. Sweep the
   rest of the list first. Testing the head last keeps a live predecessor
   available for every other unlink. */
void fc_guest_returnbuffer(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_eax=streamsvc_word(MEM32(sp+4)+PC_PACKET_OWNER);
    g_ecx=streamsvc_word(g_eax+PC_READ_REFERENCES)-1;
    streamsvc_store(g_eax+PC_READ_REFERENCES,g_ecx);
    g_esi=g_ecx=streamsvc_word(STREAM_HELD);
    player_test(g_ecx);
    if (g_ecx) {
        while (streamsvc_word(g_esi+PC_READ_NEXT)) {
            g_eax=streamsvc_word(g_esi+PC_READ_NEXT);
            g_edx=streamsvc_word(g_eax+PC_READ_REFERENCES);
            player_test(g_edx);
            if (g_edx) {
                g_esi=g_eax;
                continue;
            }
            g_ecx=streamsvc_word(g_eax+PC_READ_NEXT);
            MEM32(sp-8)=g_eax;
            streamsvc_store(g_esi+PC_READ_NEXT,g_ecx);
            streamsvc_store(g_eax+PC_READ_NEXT,0);
            streamsvc_call(0x416d83,FC_ENTRY(fc_guest_readerrecycle),sp-12,0);
            g_ecx=streamsvc_word(STREAM_HELD);
            player_add(sp-8,4);
        }
        g_eax=g_ecx;
        g_edx=streamsvc_word(g_ecx+PC_READ_REFERENCES);
        player_test(g_edx);
        if (!g_edx) {
            g_edx=streamsvc_word(g_ecx+PC_READ_NEXT);
            MEM32(sp-8)=g_eax;
            streamsvc_store(STREAM_HELD,g_edx);
            streamsvc_store(g_eax+PC_READ_NEXT,0);
            streamsvc_call(0x416db2,FC_ENTRY(fc_guest_readerrecycle),sp-12,1);
        }
    }
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_deferbuffer(void) {
    uint32_t sp=g_esp;
    g_eax=streamsvc_word(STREAM_DEFER);
    g_ecx=streamsvc_word(STREAM_RETURNED+4*g_eax);
    player_test(g_ecx);
    if (g_ecx) {
        /* Do not overwrite an occupied slot. Return the incoming
           chunk to its owner immediately. */
        g_ecx=MEM32(sp+4);
        STREAMSVC_INVOKE(sp,0x4176a5,FC_ENTRY(fc_guest_returnbuffer),g_ecx);
    } else {
        g_ecx=streamsvc_word(STREAM_DEFER);
        g_edx=streamsvc_word(STREAM_DEFER);
        g_eax=MEM32(sp+4);
        streamsvc_store(STREAM_RETURNED+4*g_edx,g_eax);
        streamsvc_store(STREAM_DEFER,++g_ecx);
        uint32_t index=streamsvc_word(STREAM_DEFER);
        player_sub(index,FC_MUSIC_SLOTS);
        if (fc_music_wrap_slot(index)) streamsvc_store(STREAM_DEFER,0);
    }
    g_esp=sp+4;
}

void fc_guest_takebuffer(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_edi;
    uint32_t draining=streamsvc_byte(STREAM_DRAIN);
    g_eax=fc_frame_low8(g_eax,draining);
    fc_frame_cmp8(draining,1);
    if (draining==1) {
        g_eax=0;
        player_test(0);
    } else {
        g_edx=streamsvc_word(STREAM_CONSUMER);
        g_eax=streamsvc_word(STREAM_CHUNKS+4*g_edx);
        player_test(g_eax);
        if (g_eax) {
            g_ecx=streamsvc_half(g_eax+PC_PACKET_INDEX)+1;
            streamsvc_store(STREAM_SEQUENCE,g_ecx);
            g_edi=streamsvc_half(g_eax+PC_PACKET_COUNT);
            player_sub(g_ecx,g_edi);
            if (fc_music_wrap_sequence(g_ecx,g_edi)) streamsvc_store(STREAM_SEQUENCE,0);
            streamsvc_store(STREAM_CHUNKS+4*g_edx,0);
            ++g_edx;
            player_sub(g_edx,FC_MUSIC_SLOTS);
            streamsvc_store(STREAM_CONSUMER,g_edx);
            if (fc_music_wrap_slot(g_edx)) streamsvc_store(STREAM_CONSUMER,0);
        }
    }
    g_edi=MEM32(sp-4);
    g_esp=sp+4;
}

/* Publish the intermediate end cursor before wrapping it. Both the
   return pump and the drain use this sequence. */
static inline void stream_remove_head(uint32_t cursor,uint32_t entries,uint32_t empty) {
    uint32_t index=streamsvc_word(cursor);
    streamsvc_store(entries+4*index,empty);
    streamsvc_store(cursor,index+1);
    uint32_t next=fc_stream_advance(index,FC_MUSIC_SLOTS);
    if (next!=index+1) streamsvc_store(cursor,next);
    g_eax=streamsvc_word(entries+4*next);
    player_sub(g_eax,empty);
}

void fc_guest_reapbuffers(void) {
    uint32_t sp=g_esp;
    g_eax=streamsvc_word(STREAM_REAP);
    MEM32(sp-4)=g_esi;
    g_esi=0;
    g_eax=streamsvc_word(STREAM_RETURNED+4*g_eax);
    player_sub(g_eax,g_esi);
    while (g_eax!=g_esi) {
        STREAMSVC_INVOKE(sp-4,0x417764,FC_ENTRY(fc_guest_returnbuffer),g_eax);
        stream_remove_head(STREAM_REAP,STREAM_RETURNED,g_esi);
    }
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_drainbuffers(void) {
    uint32_t sp=g_esp;
    g_eax=streamsvc_word(STREAM_ENABLED);
    MEM32(sp-4)=g_ebx;
    g_ebx=0;
    player_sub(g_eax,g_ebx);
    if (g_eax) {
        g_eax=streamsvc_word(STREAM_CONSUMER);
        streamsvc_store8(STREAM_DRAIN,1);
        g_eax=streamsvc_word(STREAM_CHUNKS+4*g_eax);
        player_sub(g_eax,g_ebx);
        while (g_eax!=g_ebx) {
            STREAMSVC_INVOKE(sp-4,0x4177c5,FC_ENTRY(fc_guest_deferbuffer),g_eax,g_ebx);
            stream_remove_head(STREAM_CONSUMER,STREAM_CHUNKS,g_ebx);
        }
        streamsvc_store8(STREAM_DRAIN,g_ebx);
    }
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_streamcolours(void) {
    uint32_t converted=streamsvc_word(0x4a01b8);
    if (!converted) {
        uint32_t use565=streamsvc_byte(0x511ee0);
        streamsvc_store(0x4a01b8,1);
        if (use565 && !streamsvc_word(0x511f90)) {
            for (g_ecx=0x48b2b0;g_ecx<0x48b2d0;g_ecx+=2) {
                g_edx=fc_stream_colour(streamsvc_half(g_ecx));
                streamsvc_store16(g_ecx,g_edx);
            }
        }
    }
    player_test(g_eax=0);
    g_esp+=4;
}

/* The loading bar uses 1024 units. Zero and -1 are the two unknown
   totals. The original reads the word and its adjacent half together. */
void fc_guest_loadpercent(void) {
    g_ecx=streamsvc_word(STREAM_TOTAL);
    uint32_t total=(uint16_t)g_ecx;
    if (!total || total==65535) {
        player_test(g_eax=0);
    } else {
        g_ecx=total;
        uint32_t scaled=streamsvc_half(STREAM_LOADED)*1024;
        player_shift(scaled,0);
        g_edx=scaled%total;
        g_eax=scaled/total;
    }
    g_esp+=4;
}

/* The normal entry hook yields once. No additional read or wait is
   needed between the end of GlblData and the mission file. */
void fc_guest_pollresource(void) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_wait_for_resource();
#endif
    uint32_t sp=g_esp;
    uint32_t parse=MEM8(sp+4);
    g_eax=fc_frame_low8(g_eax,parse);
    MEM32(sp-4)=g_esi;
    player_flags(FK_NARROW(FK_TEST,24),parse<<24,parse<<24,0);
    if (parse) streamsvc_call(0x416479,FC_ENTRY(fc_guest_parsechunks),sp-8,0);
    if (streamsvc_word(STREAM_PHASE)==1) {
        g_eax=streamsvc_word(STREAM_READER);
        player_test(g_eax);
        if (!g_eax) {
            streamsvc_call(0x416490,FC_ENTRY(fc_guest_reopenmission),sp-8,0);
            streamsvc_store(STREAM_PHASE,2);
        }
    }
    g_eax=streamsvc_word(STREAM_COMPLETED);
    player_test(g_eax);
    if (g_eax) {
        /* Return the node to its pool and retain only the descriptor. */
        g_edx=streamsvc_word(STREAM_NODES);
        g_ecx=streamsvc_word(g_eax);
        g_esi=streamsvc_word(g_eax+4);
        MEM32(sp-8)=g_eax;
        MEM32(sp-12)=g_edx;
        streamsvc_store(STREAM_COMPLETED,g_ecx);
        streamsvc_call(0x4164bd,FC_ENTRY(fc_guest_coordbase),sp-16,2);
        g_eax=g_esi;
    }
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_reopenmission(void) {
    uint32_t sp=g_esp;
    g_eax=streamsvc_word(STREAM_FILE);
    MEM32(sp-4)=g_ebx;
    STREAMSVC_INVOKE(sp-4,0x4164d7,FC_ENTRY(fc_guest_readerclose),g_eax);
    player_test(g_ebx=0);
    streamsvc_store16(STREAM_TOTAL,65535);
    streamsvc_store16(STREAM_LOADED,0);
    MEM32(sp-8)=STREAM_MISSION;
    for (unsigned field=STREAM_MUSIC;field<=STREAM_DATA_BASE;field+=4)
        streamsvc_store(field,0);
    streamsvc_call(0x416508,FC_ENTRY(fc_guest_readeropen),sp-12,1);
    streamsvc_store(STREAM_FILE,g_eax);
    STREAMSVC_INVOKE(sp-4,0x416516,FC_ENTRY(fc_guest_readerlength),g_eax);
    streamsvc_store(STREAM_OFFSET,g_ebx);
    streamsvc_store8(STREAM_RESUME_MUSIC,g_ebx);
    streamsvc_store(STREAM_LENGTH,g_eax);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_advanceread(void) {
    uint32_t sp=g_esp;
    g_edx=streamsvc_word(STREAM_READER);
    g_eax=streamsvc_word(g_edx);
    streamsvc_store(STREAM_READER,g_eax);
    g_eax=streamsvc_word(g_edx+12);
    player_test(g_eax);
    streamsvc_store(g_edx,0);
    streamsvc_store(g_edx+8,0);
    if ((int32_t)g_eax<=0) {
        STREAMSVC_INVOKE(sp,0x416a15,FC_ENTRY(fc_guest_readerrecycle),g_edx);
    } else {
        /* Live references keep this buffer in the held list until
           the final consumer has returned its chunk. */
        g_ecx=streamsvc_word(STREAM_HELD);
        player_test(g_ecx);
        if (!g_ecx) streamsvc_store(STREAM_HELD,g_edx);
        else {
            while ((g_eax=streamsvc_word(g_ecx))!=0) g_ecx=g_eax;
            player_test(g_eax);
            streamsvc_store(g_ecx,g_edx);
        }
    }
    g_esp=sp+4;
}

void fc_guest_queueresource(void) {
    uint32_t sp=g_esp;
    g_eax=streamsvc_word(STREAM_NODES);
    STREAMSVC_INVOKE(sp,0x416a56,FC_ENTRY(fc_guest_pooltake),g_eax);
    player_test(g_eax);
    if (g_eax) {
        g_ecx=MEM32(sp+4);
        streamsvc_store(g_eax,0);
        streamsvc_store(g_eax+4,g_ecx);
        g_edx=streamsvc_word(STREAM_COMPLETED);
        player_test(g_edx);
        if (!g_edx) streamsvc_store(STREAM_COMPLETED,g_eax);
        else {
            while ((g_ecx=streamsvc_word(g_edx))!=0) g_edx=g_ecx;
            player_test(g_ecx);
            streamsvc_store(g_edx,g_eax);
        }
    }
    g_esp=sp+4;
}

void fc_guest_streampalette(void) {
    uint32_t base=streamsvc_word(streamsvc_word(STREAM_IMAGE));
    player_add(base,4);
    g_eax=base+4;
    g_esp+=4;
}

static inline uint32_t stream_frame_offset(uint32_t index) {
    _Static_assert(3*1024==PC_RADIO_FRAME_BYTES,"The shift below also produces the saved flags");
    uint32_t triples=index*3;
    player_shift(triples<<10,(triples>>22)&1);
    return triples<<10;
}

/* Return a pointer to the 3072-byte portrait frame. Audio-only streams
   start through the same gate but have no image to submit. */
void fc_guest_streamframe(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+4);
    g_ecx=streamsvc_word(STREAM_ID);
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    streamsvc_store(g_eax,g_ecx);
    uint32_t flags=streamsvc_byte(STREAM_STATE);
    g_ecx=fc_frame_low8(g_ecx,flags);
    enum FcSpeechFrame action=fc_speech_frame(flags);
    if (action==FC_SPEECH_EMPTY) goto empty;
    if (action==FC_SPEECH_START) {
        g_edx=streamsvc_word(STREAM_SPEECH);
        flags|=FC_SPEECH_PLAYING;
        fc_frame_test8(flags,flags);
        g_ecx=fc_frame_low8(g_ecx,flags);
        streamsvc_store8(STREAM_STATE,flags);
        g_eax=streamsvc_word(g_edx);
        g_edx=streamsvc_word(g_eax);
        g_ecx=g_eax+4;
        g_eax=streamsvc_word(STREAM_ID);
        STREAMSVC_INVOKE(sp-8,0x416e39,FC_ENTRY(fc_guest_speechload),g_eax,g_edx,g_ecx);
        streamsvc_call(0x416e41,FC_ENTRY(fc_guest_speechstart),sp-12,0);
        flags=streamsvc_byte(STREAM_STATE);
        g_ecx=fc_frame_low8(g_ecx,flags);
        if (flags&FC_SPEECH_IMAGE) {
            g_eax=streamsvc_word(STREAM_CLOCK);
            /* Make the first picture available on the start call. */
            g_edx=g_eax-FC_RADIO_INTERVAL;
            streamsvc_store(STREAM_FRAME_START,g_edx);
        } else {
            g_ecx=fc_frame_low8(g_ecx,flags&~FC_SPEECH_PORTRAIT);
            streamsvc_store8(STREAM_STATE,g_ecx);
            g_eax=streamsvc_word(STREAM_CLOCK);
        }
    } else g_eax=streamsvc_word(STREAM_CLOCK);
    if (!(flags&FC_SPEECH_IMAGE)) goto empty;
    g_edi=streamsvc_word(streamsvc_word(STREAM_IMAGE));
    uint32_t elapsed=g_eax-streamsvc_word(STREAM_FRAME_START);
    g_esi=(uint32_t)fc_stream_frame(elapsed);
    /* EDX still holds the pre-correction signed quotient. */
    g_edx=g_esi+1-(elapsed>>31);
    g_eax=streamsvc_word(g_edi);
    if ((int32_t)g_esi>=(int32_t)g_eax) {
        FcSpeechRelease change=fc_speech_release(flags,FC_SPEECH_PORTRAIT);
        g_ecx=fc_frame_low8(g_ecx,change.cleared);
        streamsvc_store8(STREAM_STATE,change.cleared);
        if (change.finish) {
            g_ecx=fc_frame_low8(g_ecx,change.cleared|FC_SPEECH_FINISHED);
            streamsvc_store8(STREAM_STATE,g_ecx);
        }
        goto empty;
    }
    g_eax=streamsvc_word(0x511f90);
    if ((int32_t)g_eax>0 && g_esi!=streamsvc_word(STREAM_LAST_FRAME)) {
        g_edx=stream_frame_offset(g_esi);
        g_ecx=g_edi+4;
        g_eax=g_edi+PC_RADIO_HEADER_BYTES+g_edx;
        STREAMSVC_INVOKE(sp-8,0x416ee4,FC_ENTRY(fc_guest_patternbank),g_eax,g_ecx);
        streamsvc_store(STREAM_LAST_FRAME,g_esi);
    }
    g_ecx=stream_frame_offset(g_esi);
    g_eax=g_edi+PC_RADIO_HEADER_BYTES+g_ecx;
    goto done;
empty:
    player_test(g_eax=0);
done:
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

/* Eight requests share a circular queue. Priority insertion at capacity
   replaces the last request. The ordinary append rejects a full queue. */
static inline void stream_increment_count(unsigned carry) {
    uint32_t count=streamsvc_half(STREAM_COUNT);
    player_flags(FK_NARROW(FK_INC,16),count<<16,1u<<16,carry);
    streamsvc_store16(STREAM_COUNT,count+1);
}
static inline void stream_commit_first(uint32_t first) {
    uint32_t count=streamsvc_half(STREAM_COUNT);
    fc_frame_cmp16(count,FC_SPEECH_CAPACITY);
    streamsvc_store16(STREAM_FIRST,first);
    if (fc_speech_room((int16_t)count)) stream_increment_count(count<FC_SPEECH_CAPACITY);
}
static inline uint32_t stream_tail_index(void) {
    uint32_t first=streamsvc_half(STREAM_FIRST);
    g_ecx=streamsvc_word(STREAM_COUNT);
    return fc_speech_tail(first,g_ecx);
}
static inline uint32_t stream_previous_index(void) {
    return fc_speech_previous((int16_t)streamsvc_half(STREAM_FIRST));
}
static inline int stream_available(uint32_t sp,uint32_t site) {
    uint32_t level=streamsvc_word(STREAM_LEVEL);
    player_sub(level,4);
    if ((int32_t)level>4) return 0;
    streamsvc_call(site,FC_ENTRY(fc_guest_speechget),sp-4,0);
    player_test(g_eax);
    return g_eax!=0;
}

void fc_guest_streamappend(void) {
    uint32_t sp=g_esp;
    if (stream_available(sp,0x416f19)) {
        uint32_t count=streamsvc_half(STREAM_COUNT);
        fc_frame_cmp16(count,FC_SPEECH_CAPACITY);
        if (fc_speech_room((int16_t)count)) {
            g_eax=stream_tail_index();
            g_edx=fc_frame_low16(g_edx,MEM16(sp+4));
            uint32_t item=STREAM_QUEUE+PC_REQUEST_BYTES*g_eax;
            streamsvc_store16(item,g_edx);
            streamsvc_store8(item+PC_REQUEST_BOUND,0);
            stream_increment_count(0);
        }
    }
    g_esp=sp+4;
}

void fc_guest_streamfirst(void) {
    uint32_t sp=g_esp;
    if (stream_available(sp,0x416f69)) {
        uint32_t count=streamsvc_half(STREAM_COUNT);
        uint32_t state=streamsvc_byte(STREAM_STATE);
        g_eax=fc_frame_low8(g_eax,state);
        enum FcSpeechPriority priority=fc_speech_priority((int16_t)count,state);
        if (priority==FC_SPEECH_ORDINARY) {
            fc_frame_test8(state,FC_SPEECH_BUSY);
            g_eax=MEM32(sp+4);
            STREAMSVC_INVOKE(sp,0x416f8a,FC_ENTRY(fc_guest_streamappend),g_eax);
        } else {
            fc_frame_test8(state,FC_SPEECH_LOADING);
            if (priority==FC_SPEECH_REPLACE) streamsvc_store8(STREAM_REPLACE_SPEECH,1);
            else streamsvc_call(0x416fa0,FC_ENTRY(fc_guest_interruptspeech),sp-4,0);
            g_eax=stream_previous_index();
            g_ecx=fc_frame_low16(g_ecx,MEM16(sp+4));
            uint32_t item=STREAM_QUEUE+PC_REQUEST_BYTES*g_eax;
            streamsvc_store16(item,g_ecx);
            streamsvc_store8(item+PC_REQUEST_BOUND,0);
            stream_commit_first(g_eax);
        }
    }
    g_esp=sp+4;
}

/* The forced path can interrupt the current entry. A normal request
   from an actor is admitted only when both queue and service are idle. */
void fc_guest_streamrequest(void) {
    uint32_t sp=g_esp;
    uint32_t force=MEM8(sp+12);
    g_eax=fc_frame_low8(g_eax,force);
    uint32_t count=streamsvc_half(STREAM_COUNT);
    g_ecx=fc_frame_low16(g_ecx,count);
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    enum FcSpeechAdmission request=fc_speech_actor((int16_t)count,force);
    if (request==FC_SPEECH_REJECT ||
        (request==FC_SPEECH_NEEDS_IDLE && !fc_speech_idle(streamsvc_byte(STREAM_STATE))) ||
        (int32_t)streamsvc_word(STREAM_LEVEL)>4) {
        player_test(g_eax=0);
    } else {
        fc_frame_test8(force,force);
        if (force) fc_frame_test_value16(count);
        int prepend=request==FC_SPEECH_INTERRUPT;
        if (prepend) streamsvc_call(0x417030,FC_ENTRY(fc_guest_interruptspeech),sp-12,0);
        g_esi=MEM32(sp+4);
        g_edi=MEM32(sp+8);
        STREAMSVC_INVOKE(sp-8,prepend?0x41703f:0x417096,FC_ENTRY(fc_guest_commandkey),g_edi,g_esi);
        g_eax=prepend?stream_previous_index():stream_tail_index();
        uint32_t item=STREAM_QUEUE+PC_REQUEST_BYTES*g_eax;
        streamsvc_store16(item,g_esi);
        streamsvc_store8(item+PC_REQUEST_BOUND,1);
        streamsvc_store(item+PC_REQUEST_ACTOR,g_edi);
        if (prepend) stream_commit_first(g_eax);
        else stream_increment_count(0);
        g_eax=1;
    }
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_streamready(void) {
    uint32_t sp=g_esp;
    g_eax=streamsvc_word(STREAM_ENABLED);
    if (fc_music_waiting(g_eax)) {
        g_eax=fc_frame_low8(g_eax,0);
        fc_frame_test8(0,0);
    } else {
        player_test(g_eax);
        if (!g_eax) g_eax=1;
        else {
            streamsvc_call(0x417223,FC_ENTRY(fc_guest_musicqueued),sp-4,0);
            player_sub(g_eax,FC_MUSIC_READY_TICKS);
            g_eax=fc_frame_low8(g_eax,g_eax>FC_MUSIC_READY_TICKS);
        }
    }
    g_esp=sp+4;
}

/* Resume music at a 24 KiB chunk boundary after a higher-priority
   stream. The game retains the sequence across the interruption. */
void fc_guest_resumestream(void) {
    uint32_t sp=g_esp;
    uint32_t ask=MEM8(sp+4);
    g_eax=fc_frame_low8(g_eax,ask);
    fc_frame_test8(ask,ask);
    if (ask) streamsvc_call(0x417598,FC_ENTRY(fc_guest_musicget),sp-4,0);
    else g_eax=1;
    g_ecx=streamsvc_word(STREAM_MUSIC);
    player_test(g_ecx);
    if (!g_ecx) goto done;
    player_test(g_eax);
    if ((int32_t)g_eax<=0) goto done;
    uint32_t pending=streamsvc_byte(STREAM_RESUME_MUSIC);
    g_eax=fc_frame_low8(g_eax,pending);
    fc_frame_test8(pending,pending);
    if (!pending) goto done;
    uint32_t state=streamsvc_byte(STREAM_STATE);
    fc_frame_test8(state,FC_SPEECH_LOADING);
    if (state&FC_SPEECH_LOADING) goto done;
    g_eax=streamsvc_word(STREAM_ENABLED);
    FcMusicResume resume=fc_music_resume(g_eax);
    streamsvc_store(STREAM_ENABLED,resume.phase);
    if (resume.clear_prefill) streamsvc_store(STREAM_PRIMED,0);
    g_eax=streamsvc_word(STREAM_SEQUENCE);
    g_edx=streamsvc_word(STREAM_DATA_BASE);
    g_ecx=streamsvc_word(STREAM_MUSIC_BASE);
    streamsvc_store(STREAM_RESOURCE,UINT32_MAX);
    streamsvc_store8(STREAM_RESUME_MUSIC,0);
    g_eax=fc_music_position(g_edx,g_eax);
    player_add(g_eax,g_ecx);
    g_eax+=g_ecx;
    streamsvc_store(STREAM_OFFSET,g_eax);
done:
    g_esp=sp+4;
}

void fc_guest_streamwatch(void) {
    uint32_t sp=g_esp;
    streamsvc_call(0x417620,FC_ENTRY(fc_guest_reapbuffers),sp-4,0);
    g_eax=streamsvc_word(STREAM_DEADLINE);
    player_test(g_eax);
    if (!g_eax) goto done;
    uint32_t now=streamsvc_word(STREAM_TIME);
    player_sub(g_eax,now);
    if (!fc_speech_watchdog(g_eax,now)) goto done;
    streamsvc_store(STREAM_DEADLINE,0);
    streamsvc_call(0x417640,FC_ENTRY(fc_guest_interruptspeech),sp-4,0);
    if (streamsvc_byte(STREAM_STATE)&FC_SPEECH_LOADING) {
        streamsvc_store8(STREAM_STATE,0);
        streamsvc_store(STREAM_ID,UINT32_MAX);
    }
    g_eax=streamsvc_word(0x511f68);
    player_test(g_eax);
    if (g_eax) goto done;
    g_eax=streamsvc_word(STREAM_ENABLED);
    player_sub(g_eax,FC_STREAM_SPEECH);
    if (g_eax!=FC_STREAM_SPEECH) {
        player_test(g_eax);
        if (g_eax) goto done;
    }
    MEM32(sp-4)=1;
    streamsvc_store8(STREAM_RESUME_MUSIC,1);
    streamsvc_call(0x41767f,FC_ENTRY(fc_guest_resumestream),sp-8,1);
done:
    g_esp=sp+4;
}

/* Service one request. The script has already chosen the line. A busy
   voice, portrait or loader leaves the head of the queue intact. Changing
   resources can also wait for the producer ring to drain. */
void fc_guest_streamservice(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebx;
    g_ebx=0;
    uint32_t count=streamsvc_half(STREAM_COUNT);
    fc_frame_cmp16(count,0);
    MEM32(sp-8)=g_esi;
    if ((int16_t)count<=0) goto done;
    uint32_t state=streamsvc_byte(STREAM_STATE);
    fc_frame_test8(state,FC_SPEECH_BUSY);
    if (!fc_speech_idle(state)) goto done;
    g_eax=streamsvc_i16(STREAM_FIRST)*(uint32_t)PC_REQUEST_BYTES;
    uint32_t actor=streamsvc_byte(g_eax+STREAM_QUEUE+PC_REQUEST_BOUND);
    g_ecx=fc_frame_low8(g_ecx,actor);
    g_esi=streamsvc_i16(g_eax+STREAM_QUEUE);
    fc_frame_cmp8(actor,0);
    if (actor) g_eax=streamsvc_word(g_eax+STREAM_QUEUE+PC_REQUEST_ACTOR);
    MEM32(sp-12)=actor?g_eax:g_ebx;
    MEM32(sp-16)=actor?g_esi:UINT32_MAX;
    streamsvc_call(0x417136,FC_ENTRY(fc_guest_speechbind),sp-20,2);
    /* Read the current ID after binding the actor (or clearing it for
       script speech). A repeated taunt reuses the loaded bytes. Read
       the flags afresh and let fc_guest_streamframe start it again. */
    g_eax=streamsvc_word(STREAM_ID);
    if (fc_speech_reuses_stream(g_esi,g_eax)) {
        uint8_t latest=streamsvc_byte(STREAM_STATE);
        streamsvc_store8(STREAM_STATE,fc_speech_restarted(latest));
    } else {
        uint32_t phase=streamsvc_word(STREAM_ENABLED);
        player_sub(phase,FC_STREAM_PRIMING);
        if (phase==FC_STREAM_PRIMING) goto done;
        streamsvc_call(0x41715d,FC_ENTRY(fc_guest_streamready),sp-12,0);
        fc_frame_cmp8(g_eax,1);
        if ((uint8_t)g_eax!=1) goto done;
        g_eax=streamsvc_word(STREAM_ENABLED);
        if (g_eax!=FC_STREAM_SPEECH && g_eax!=g_ebx) {
            player_sub(g_eax,g_ebx);
            streamsvc_store8(STREAM_RESUME_MUSIC,1);
            streamsvc_call(0x41717f,FC_ENTRY(fc_guest_drainbuffers),sp-12,0);
            streamsvc_call(0x417184,FC_ENTRY(fc_guest_reapbuffers),sp-12,0);
            streamsvc_store(STREAM_ENABLED,FC_STREAM_SPEECH);
        }
        g_ecx=streamsvc_word(STREAM_TIME);
        streamsvc_store(STREAM_ID,g_esi);
        g_ecx+=FC_SPEECH_TIMEOUT;
        streamsvc_store8(STREAM_STATE,FC_SPEECH_LOADING);
        streamsvc_store(STREAM_DEADLINE,g_ecx);
        streamsvc_store8(STREAM_REPLACE_SPEECH,g_ebx);
    }
    g_edx=fc_frame_low8(g_edx,streamsvc_byte(STREAM_FIRST));
    g_eax=fc_frame_low8(g_eax,streamsvc_byte(STREAM_STATE));
    streamsvc_store8(STREAM_STOPPED,g_ebx);
    g_edx=fc_speech_tail(g_edx,1);
    streamsvc_store16(STREAM_COUNT,streamsvc_half(STREAM_COUNT)-1);
    fc_frame_cmp8(g_eax,FC_SPEECH_LOADING);
    streamsvc_store16(STREAM_FIRST,g_edx);
    if ((uint8_t)g_eax==FC_SPEECH_LOADING) {
        g_ecx=streamsvc_word(STREAM_RESOURCES);
        g_eax=g_esi*3;
        streamsvc_store8(RDR_SEEN,g_ebx);
        streamsvc_store8(STREAM_RESUME_MUSIC,g_ebx);
        streamsvc_store(STREAM_RESOURCE,g_esi);
        g_edx=streamsvc_word(g_ecx+4*g_eax+4);
        uint32_t base=streamsvc_word(STREAM_DATA_BASE);
        player_add(g_edx,base);
        g_edx+=base;
        streamsvc_store(STREAM_OFFSET,g_edx);
    }
done:
    g_esi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

/* The reader copies aligned words first and the final bytes separately.
   Preserve that order for the in-place descriptor case. Each endpoint
   is a guest address, so the host fixtures also work on sparse cells. */
static inline void stream_move(uint32_t destination,uint32_t source,uint32_t size) {
    for (;size>=4;size-=4) {
        uint32_t word=streamsvc_word(source);
        streamsvc_store(destination,word);
        source+=4;
        destination+=4;
    }
    for (;size;--size) streamsvc_store8(destination++,streamsvc_byte(source++));
}

/* A normal header has a condition followed by a preparation program.
   Csac keeps their bytes inline. Classes five and six borrow the speech
   and frame buffers that were reserved when the stream opened. */
void fc_guest_readheader(void) {
    uint32_t sp=g_esp;
    fc_frame_save(sp);
    g_edi=MEM32(sp+8);
    if (streamsvc_word(g_edi+24)==0x43736163) {
        g_eax=streamsvc_word(g_edi+48);
        g_ecx=streamsvc_word(g_edi+52);
        g_ebx=fc_frame_low8(g_ebx,1);
        g_ebp=((g_eax+g_ecx+3)&~3u)+8;
    } else {
        g_esi=streamsvc_word(g_edi+48);
        g_ebp=0;
        g_eax=g_edi+56;
        player_add(g_esi,g_eax);
        g_esi+=g_eax;
        STREAMSVC_INVOKE(sp-16,0x4168e4,FC_ENTRY(fc_guest_mission_expression),g_eax,0,UINT32_MAX,0);
        g_ebx=fc_frame_low8(g_ebx,g_eax);
        fc_frame_test8(g_ebx,g_ebx);
        if (!(uint8_t)g_ebx) goto done;
        STREAMSVC_INVOKE(sp-16,0x4168fb,FC_ENTRY(fc_guest_mission_expression),g_esi,g_ebp,UINT32_MAX,g_ebp);
    }
    if (!(uint8_t)g_ebx) goto done;
    g_eax=streamsvc_word(g_edi+24);
    if (g_eax==0x43626d70 || g_eax==0x43707972) streamsvc_store(g_edi+20,1);
    if (g_eax==0x43616374) streamsvc_store(g_edi+20,3);
    g_eax=streamsvc_word(g_edi+20);
    g_esi=MEM32(sp+4);
    g_ebx=g_edi+20;
    player_sub(g_eax,3);
    if (g_eax<=3) {
        g_edx=streamsvc_word(g_edi+32);
        MEM32(sp-20)=g_eax;
        g_eax=g_edx+g_ebp+48;
        MEM32(sp-24)=g_eax;
        streamsvc_call(0x41698a,FC_ENTRY(fc_guest_poolalloc),sp-28,2);
        streamsvc_store(g_esi,g_eax);
    } else if (g_eax==5 || g_eax==6) {
        int speech=g_eax==5;
        g_eax=streamsvc_word(speech?STREAM_SPEECH:STREAM_IMAGE);
        streamsvc_store(g_esi,g_eax);
        g_ecx=fc_frame_low8(g_ecx,streamsvc_byte(STREAM_STATE)|(speech?1u:2u));
        streamsvc_store8(STREAM_STATE,g_ecx);
    } else {
        /* Unknown classes initialize the source in place and preserve
           the previous current-resource pointer. */
        g_eax=MEM32(sp+8);
    }
    g_edx=0;
    streamsvc_store(g_esi+4,0);
    stream_move(g_eax+20,g_ebx,g_ebp+28);
    g_ecx=g_ebp+g_eax+48;
    streamsvc_store(g_eax+4,0);
    streamsvc_store(g_eax,g_ecx);
    streamsvc_store(g_eax+8,0);
    streamsvc_store(g_eax+12,0);
    streamsvc_store(g_eax+16,0);
done:
    fc_frame_return(sp);
    player_test(g_eax=0);
}

#if defined(FC_DESKTOP_PLAYER) && defined(FC_COMPILED_BOOT)
#include "win32hle.h"
#include <SDL3/SDL_timer.h>
#endif
void fc_guest_closestream(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    g_esi=streamsvc_word(STREAM_FILE);
    streamsvc_store(STREAM_FILE,UINT32_MAX);
    streamsvc_call(0x4172d2,FC_ENTRY(fc_guest_interruptspeech),sp-12,0);

    g_eax=streamsvc_word(STREAM_NODES);
    g_ebx=0;
    player_sub(g_eax,0);
    streamsvc_store(STREAM_LENGTH,0);
    streamsvc_store(STREAM_OFFSET,0);
    streamsvc_store(STREAM_MUSIC,0);
    streamsvc_store(STREAM_MUSIC_BASE,0);
    streamsvc_store(STREAM_DATA_BASE,0);
    if (g_eax) {
        STREAMSVC_INVOKE(sp-8,0x417301,FC_ENTRY(fc_guest_poolrelease),g_eax);
        streamsvc_store(STREAM_NODES,0);
    }
    player_sub(g_esi,UINT32_MAX);
    if (g_esi!=UINT32_MAX) {
        /* The reader must take the same machine lock before its callback
           can clear BUSY. Keep the handle open and resample under the lock.
           Only the file owner can have an outstanding read to drain. */
        while (streamsvc_byte(STREAM_BUSY)) {
#if defined(FC_DESKTOP_PLAYER) && defined(FC_COMPILED_BOOT)
            hle_block_begin();
            SDL_Delay(1);
            hle_block_end();
#endif
        }
        fc_frame_cmp8(0,0);
        STREAMSVC_INVOKE(sp-8,0x417325,FC_ENTRY(fc_guest_readerclose),g_esi);
    }
    g_eax=streamsvc_word(STREAM_SPEECH);
    STREAMSVC_INVOKE(sp-8,0x417333,FC_ENTRY(fc_guest_poolfree),g_eax);
    g_ecx=streamsvc_word(STREAM_IMAGE);
    STREAMSVC_INVOKE(sp-8,0x417342,FC_ENTRY(fc_guest_poolfree),g_ecx);
    g_esi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

/* Reserve media scratch space, a free list of four 24 KiB
   buffers and a table of 640 resource descriptors. Reset the two
   ownership rings only after the open and length calls. */
void fc_guest_openstream(void) {
    uint32_t sp=g_esp,top=sp-12;
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    MEM32(top)=g_edi;
    player_test(g_esi=UINT32_MAX);
    streamsvc_store(STREAM_LAST_FRAME,g_esi);
    STREAMSVC_INVOKE(top,0x417363,FC_ENTRY(fc_guest_poolalloc),0x25b42,2);
    streamsvc_store(STREAM_SPEECH,g_eax);
    STREAMSVC_INVOKE(top,0x417377,FC_ENTRY(fc_guest_poolalloc),0x34a54,2);

    g_ecx=g_edx=0;
    streamsvc_store(RDR_PENDING,0);
    streamsvc_store(RDR_READY,0);
    player_test(g_ebx=0);
    streamsvc_store(RDR_PENDING+4,0);
    streamsvc_store(RDR_READY+4,0);
    streamsvc_store(STREAM_IMAGE,g_eax);
    streamsvc_store(RDR_PENDING_HEAD,0);
    g_eax=streamsvc_word(RDR_PENDING_HEAD);
    streamsvc_store(RDR_PENDING+8,0);
    streamsvc_store(RDR_READY+8,0);
    streamsvc_store(0x511c10,0);
    streamsvc_store8(STREAM_STATE,0);
    streamsvc_store(STREAM_ID,UINT32_MAX);
    streamsvc_store8(STREAM_REPLACE_SPEECH,0);
    streamsvc_store(STREAM_DEADLINE,0);
    streamsvc_store8(STREAM_STOPPED,0);
    streamsvc_store8(STREAM_BUSY,0);
    streamsvc_store(STREAM_RESOURCES,0);
    streamsvc_store(RDR_INFLIGHT,0);
    streamsvc_store(RDR_READY_HEAD,0);
    streamsvc_store(RDR_READY_TAIL,0);
    streamsvc_store(RDR_PENDING_TAIL,g_eax);
    streamsvc_store(RDR_PENDING+12,0);
    streamsvc_store(RDR_READY+12,0);
    streamsvc_store(STREAM_NODES,0);
    STREAMSVC_INVOKE(top,0x417419,FC_ENTRY(fc_guest_poolalloc),FC_MUSIC_SLOTS*STREAM_NODE_BYTES,2);
    streamsvc_store(STREAM_POOL,g_eax);
    g_ecx=0;
    for (g_edx=FC_MUSIC_SLOTS;g_edx;--g_edx) {
        streamsvc_store(g_eax+PC_READ_NEXT,g_ecx);
        streamsvc_store(g_eax+8,0);
        streamsvc_store(g_eax+PC_READ_REFERENCES,0);
        g_ecx=g_eax;
        g_eax+=STREAM_NODE_BYTES;
    }
    player_flags(FK_DEC,1,1,g_eax<STREAM_NODE_BYTES);
    streamsvc_store(RDR_FREE,g_ecx);
    streamsvc_store(STREAM_READER,0);
    streamsvc_store(STREAM_HELD,0);
    streamsvc_store(STREAM_WINDOW,FC_MUSIC_CHUNK_BYTES);
    streamsvc_store(STREAM_OFFSET,0);
    streamsvc_store(STREAM_CURRENT,0);
    streamsvc_store8(STREAM_RESUME_MUSIC,0);
    streamsvc_store(STREAM_COMPLETED,0);
    streamsvc_store8(RDR_SEEN,1);
    streamsvc_store16(STREAM_LOADED,0);
    streamsvc_store16(STREAM_TOTAL,65535);
    streamsvc_store(STREAM_MUSIC,0);
    streamsvc_store(STREAM_MUSIC_BASE,0);
    streamsvc_store(STREAM_DATA_BASE,0);
    streamsvc_store(STREAM_RESOURCE,UINT32_MAX-1);
    STREAMSVC_INVOKE(top,0x4174af,FC_ENTRY(fc_guest_poolcreate),640,8,2);

    g_edi=MEM32(sp+4);
    streamsvc_store(STREAM_NODES,g_eax);
    streamsvc_store(STREAM_PHASE,0);
    uint32_t length=0;
    while (length!=UINT32_MAX && streamsvc_byte(g_edi+length++)) {}
    stream_move(STREAM_MISSION,g_edi,length);
    g_eax=length;
    g_esi=g_edi+length;
    g_edi=STREAM_MISSION+length;
    g_ecx=0;
    player_flags(FK_TEST,length,3,0);
    STREAMSVC_INVOKE(top,0x4174ec,FC_ENTRY(fc_guest_datapath),1,0x48b2d8);
    STREAMSVC_INVOKE(top,0x4174f5,FC_ENTRY(fc_guest_readeropen),g_eax);
    streamsvc_store(STREAM_FILE,g_eax);
    STREAMSVC_INVOKE(top,0x417503,FC_ENTRY(fc_guest_readerlength),g_eax);

    g_ecx=g_edx=0;
    for (unsigned i=0;i<3;++i) {
        streamsvc_store(STREAM_RETURNED+4*i,0);
        streamsvc_store(STREAM_CHUNKS+4*i,0);
    }
    player_add(top-4,4);
    g_edi=MEM32(top);
    streamsvc_store16(STREAM_COUNT,0);
    streamsvc_store16(STREAM_FIRST,0);
    streamsvc_store(STREAM_CONSUMER,0);
    streamsvc_store(STREAM_REAP,0);
    streamsvc_store(STREAM_PRODUCER,0);
    streamsvc_store(STREAM_DEFER,0);
    streamsvc_store(STREAM_ENABLED,FC_STREAM_OFF);
    streamsvc_store(STREAM_SEQUENCE,0);
    g_esi=MEM32(sp-8);
    streamsvc_store(STREAM_LENGTH,g_eax);
    streamsvc_store(STREAM_RETURNED+12,0);
    streamsvc_store(STREAM_CHUNKS+12,0);
    streamsvc_store(RDR_RANGE,1);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_registerbitmap(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    g_eax=streamsvc_word(g_esi+28);
    g_ecx=streamsvc_word(g_esi+32);
    g_edx=streamsvc_word(g_esi);
    player_flags(FK_DEC,g_eax,1,g_flag_cf);
    --g_eax;
    STREAMSVC_INVOKE(sp-4,0x451141,FC_ENTRY(fc_guest_uploadbitmap),g_edx,g_ecx,g_eax);
    STREAMSVC_INVOKE(sp-4,0x45114a,FC_ENTRY(fc_guest_poolfree),g_esi);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

/* Read the chunk directory. A CCB block describes pixel storage.
   Last occurrence wins for the data, colour table and lookup table. */
void fc_guest_findbitmap(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ecx;
    uint32_t lookup=MEM32(sp+16);
    MEM32(sp-8)=g_ebx;
    uint32_t depth=MEM32(sp+12);
    MEM32(sp-12)=g_ebp;
    uint32_t base=MEM32(sp+4);
    MEM32(sp-16)=g_esi;
    MEM32(sp-20)=g_edi;
    uint32_t pixels=0,descriptor=0,offset=0;
    streamsvc_store(depth,0);
    MEM32(sp-4)=0;
    streamsvc_store(lookup,0);
    do {
        uint32_t block=base+offset,content=block+8;
        switch (streamsvc_word(block)) {
        case 0x43434220: descriptor=content+4; break; /* CCB */
        case 0x4c6b5570: streamsvc_store(MEM32(sp+16),content); break; /* LkUp */
        case 0x50444154: streamsvc_store(depth,8); pixels=content; break; /* PDAT */
        case 0x50495834: streamsvc_store(depth,4); pixels=content; break; /* PIX4 */
        case 0x50583136: streamsvc_store(depth,16); pixels=content; break; /* PX16 */
        case 0x504c5554: MEM32(sp-4)=content+4; break; /* PLUT */
        }
        offset+=streamsvc_word(block+4);
        g_ecx=MEM32(sp+8);
    } while ((int32_t)offset<(int32_t)g_ecx);
    player_sub(offset,g_ecx);
    g_edx=offset;
    g_eax=descriptor;
    g_ecx=MEM32(sp-4);
    streamsvc_store(descriptor+40,pixels);
    g_edi=MEM32(sp-20);
    g_esi=MEM32(sp-16);
    g_ebp=MEM32(sp-12);
    streamsvc_store(descriptor+44,g_ecx);
    g_ebx=MEM32(sp-8);
    g_ecx=MEM32(sp-4);
    g_esp=sp+4;
}

/* Three 256-word tables live in the guest frame. Preserve the work
   words and the caller's updated source and destination arguments.
   The first equal candidate wins. Index zero is reserved for zero
   input, and an empty range for nonzero input emits 255. */
void fc_guest_nearestcolour(void) {
    uint32_t sp=g_esp,frame=sp-0x624;
    uint32_t red=frame+0x24,blue=frame+0x224,green=frame+0x424;
    uint32_t palette=MEM32(sp+12);
    fc_frame_save(sp-0x614);
    MEM32(frame+16)=palette-red;
    for (uint32_t i=0;i<512;i+=2) {
        uint32_t c=streamsvc_half(palette+i);
        streamsvc_store16(red+i,fc_stream_square(c,10));
        MEM16(green+i)=(uint16_t)fc_stream_square(c,5);
        MEM16(blue+i)=(uint16_t)fc_stream_square(c,0);
        g_ecx=fc_stream_square(c,0);
    }
    g_edx=512;
    g_eax=MEM32(sp+16);
    if ((int32_t)g_eax>0) {
        MEM32(frame+16)=g_eax;
        do {
            g_ecx=MEM32(sp+4);
            uint32_t colour=streamsvc_half(g_ecx);
            g_ecx+=2;
            MEM32(sp+4)=g_ecx;
            if (colour) {
                uint32_t range=MEM32(sp+20)+fc_stream_range(colour);
                uint32_t index=streamsvc_byte(range);
                uint32_t end=streamsvc_byte(range+256);
                uint32_t r=fc_stream_square(colour,10);
                uint32_t g=fc_stream_square(colour,5);
                uint32_t b=fc_stream_square(colour,0);
                g_ecx=(colour>>5)&31;
                MEM32(frame+24)=end;
                MEM32(frame+32)=b;
                g_edx=0x40000000;
                MEM32(frame+20)=UINT32_MAX;
                if (index<=end) {
                    MEM32(frame+28)=blue+2*index;
                    for (;index<=end;++index) {
                        uint32_t distance=fc_stream_distance(r,MEM16(red+2*index));
                        if (distance<g_edx) {
                            distance+=fc_stream_distance(g,MEM16(green+2*index));
                            if (distance<g_edx) {
                                g_ecx=fc_stream_distance(b,streamsvc_half(MEM32(frame+28)));
                                distance+=g_ecx;
                                if (distance<g_edx) {
                                    MEM32(frame+20)=index;
                                    g_edx=distance;
                                    if (!distance) break;
                                }
                            }
                        }
                        g_ecx=MEM32(frame+28)+2;
                        MEM32(frame+28)=g_ecx;
                    }
                }
            } else MEM32(frame+20)=0;
            uint32_t dest=MEM32(sp+8);
            g_edx=fc_frame_low8(g_edx,MEM8(frame+20));
            streamsvc_store8(dest,g_edx);
            MEM32(sp+8)=dest+1;
            g_eax=MEM32(frame+16)-1;
            MEM32(frame+16)=g_eax;
        } while (g_eax);
    }
    fc_frame_return(sp-0x614);
    player_add(sp-0x614,0x614);
    g_esp=sp+4;
}

#ifdef FC_DESKTOP_PLAYER
static const uint8_t *bitmap_read(uint32_t address,size_t bytes) {
    winport_read_cache cache={0};
    const uint8_t *data=(const uint8_t *)ADDR(address);
    return winport_readable(&cache,data,bytes)?data:NULL;
}
#endif
/* The installed bitmap has a 64-byte descriptor followed by a
   256 x 256 index surface and 64 prelit palettes. Direct-colour
   sources feed the palette search before the renderer sees them. */
void fc_guest_uploadbitmap(void) {
    uint32_t sp=g_esp,top=sp-24;
#ifdef FC_DESKTOP_PLAYER
    /* The parameters become loop counters and a descriptor below. */
    uint32_t asset=MEM32(sp+4),size=MEM32(sp+8),slot=MEM32(sp+12);
    fc_texture_forget(slot);
#endif
    fc_frame_save(sp-8);
    player_sub(sp,8);
    STREAMSVC_INVOKE(top,0x45116e,FC_ENTRY(fc_guest_poolalloc),0x18040,2);
    g_edx=MEM32(sp+8);
    g_ebp=MEM32(sp+12);
    g_ebx=g_eax;
    g_ecx=sp-8;
    g_eax=MEM32(sp+4);
    streamsvc_store(fc_draw_sheet_slot(g_ebp),g_ebx);
    STREAMSVC_INVOKE(top,0x451197,FC_ENTRY(fc_guest_findbitmap),g_eax,g_edx,sp-8,sp-4);
    g_edx=g_eax;
    stream_move(g_ebx,g_edx,64);
    g_esi=g_edx+64;
    g_edi=g_ebx+64;
    g_ecx=fc_frame_low16(streamsvc_word(g_ebx+36),g_ebp);
    streamsvc_store(g_ebx+40,g_edi);
    streamsvc_store(g_ebx+36,g_ecx);
    streamsvc_store(g_ebx+48,g_edi+65536);
    g_eax=MEM32(sp-8);
    MEM32(sp+12)=g_edx;
    if (g_eax==16) {
        uint32_t lookup=MEM32(sp-4);
        g_eax=streamsvc_word(g_edx+44);
        g_ecx=streamsvc_word(g_edx+40);
        player_add(g_eax,8);
        g_eax+=8;
        STREAMSVC_INVOKE(top,0x4511f0,FC_ENTRY(fc_guest_nearestcolour),g_ecx,g_edi,g_eax,65536,lookup);
    } else {
        g_esi=streamsvc_word(g_edx+40);
        stream_move(g_edi,g_esi,65536);
        g_edi+=65536;
        g_esi+=65536;
        g_ecx=0;
    }
    g_eax=streamsvc_word(0x511f90);
    if ((int32_t)g_eax>0) {
        uint32_t depth=MEM32(sp-8);
        uint32_t source=MEM32(sp+12);
        g_edx=streamsvc_word(source+44);
        g_eax=streamsvc_word(source+40);
        player_add(g_edx,8);
        g_edx+=8;
        STREAMSVC_INVOKE(top,0x45123f,FC_ENTRY(fc_guest_textureupload),g_eax,g_edx,256,256,depth==16?512:256,depth,g_ebp,0,0);
    }
    uint32_t out=streamsvc_word(g_ebx+48);
    streamsvc_store(g_ebx+44,out+32*512);
    for (unsigned level=0;level<64;++level) {
        MEM32(sp+8)=256;
        for (unsigned i=0;i<256;++i) {
            uint32_t palette=streamsvc_word(MEM32(sp+12)+44);
            uint32_t c=streamsvc_half(palette+8+2*i);
            uint32_t r=fc_stream_lit((c>>10)&31,level);
            g_edx=fc_stream_lit((c>>5)&31,level);
            g_ecx=fc_stream_lit(c&31,level);
            uint32_t high=(r<<5)|g_edx;
            uint32_t packed=streamsvc_byte(0x511ee0)?
                (high<<6)|((c&0x8000)>>10):(high<<5)|(c&0x8000);
            streamsvc_store16(out,packed|g_ecx);
            out+=2;
            MEM32(sp+8)=MEM32(sp+8)-1;
        }
    }
#ifdef FC_DESKTOP_PLAYER
    if (MEM32(sp-8)==16 && MEM8(0x511ee0))
        fc_texture_capture(slot,g_ebx,asset,size,MEM32(sp+12),bitmap_read);
#endif
    g_eax=0;
    fc_frame_return(sp-8);
    player_add(sp-8,8);
    g_esp=sp+4;
}

enum stream_step {
    STREAM_BEGIN, STREAM_READER_NEXT, STREAM_DISPATCH, STREAM_RESTORE,
    STREAM_SKIP, STREAM_CHECK, STREAM_RELEASE, STREAM_DONE,
    STREAM_COLOUR_TABLE, STREAM_ENQUEUE, STREAM_CLEAR, STREAM_OFFER, STREAM_TRACK
};

/* A music chunk retains a reference to its enclosing buffer. A full
   ring leaves the chunk unclaimed. The priming path waits until the
   second offer before deciding whether to start playback. */
static void stream_offer(uint32_t frame,int track_only) {
    if (!track_only) {
        g_eax=streamsvc_word(STREAM_ENABLED);
        if (!fc_music_accepts(g_eax)) return;
        g_eax=streamsvc_word(STREAM_PRODUCER);
        g_ecx=streamsvc_word(STREAM_CHUNKS+4*g_eax);
        if (g_ecx) return;
        g_ecx=streamsvc_word(STREAM_PRODUCER);
        streamsvc_store(STREAM_CHUNKS+4*g_ecx,g_esi);
        g_ecx=streamsvc_word(STREAM_PRODUCER)+1;
        streamsvc_store(STREAM_PRODUCER,g_ecx);
        g_eax=streamsvc_word(STREAM_PRODUCER);
        if (fc_music_wrap_slot(g_eax)) streamsvc_store(STREAM_PRODUCER,0);
        g_ecx=streamsvc_word(g_edi+PC_READ_REFERENCES)+1;
        streamsvc_store(g_edi+PC_READ_REFERENCES,g_ecx);
        streamsvc_store(g_esi+PC_PACKET_OWNER,g_edi);
        int start=streamsvc_word(STREAM_ENABLED)!=FC_STREAM_PRIMING;
        if (!start) {
            g_eax=streamsvc_word(STREAM_PRIMED)+1;
            player_sub(g_eax,FC_MUSIC_PREFILL);
            streamsvc_store(STREAM_PRIMED,g_eax);
            if (fc_music_can_start(g_eax)) {
                streamsvc_call(0x41683a,FC_ENTRY(fc_guest_musicstart),frame-4,0);
                player_test(g_eax);
                if (g_eax) start=1;
                else streamsvc_call(0x416843,FC_ENTRY(fc_guest_musicrelease),frame-4,0);
            }
        }
        if (start) streamsvc_store(STREAM_ENABLED,FC_STREAM_PLAYING);
    }
    g_eax=streamsvc_word(STREAM_ENABLED);
    if (!g_eax) return;
    g_eax=streamsvc_half(g_esi+PC_PACKET_INDEX)+1;
    g_edx=streamsvc_half(g_esi+PC_PACKET_COUNT);
    if (fc_music_track_end(g_eax,g_edx) && streamsvc_byte(STREAM_RESUME_MUSIC)==1) {
        g_ecx=streamsvc_word(STREAM_MUSIC_BASE);
        g_edx=streamsvc_word(STREAM_DATA_BASE);
        g_ecx+=g_edx;
        streamsvc_store8(STREAM_RESUME_MUSIC,0);
        streamsvc_store(STREAM_OFFSET,g_ecx);
    }
}

static void stream_colour_table(void) {
    g_ecx=streamsvc_word(0x511f90);
    if (g_ecx) return;
    g_ecx=streamsvc_byte(0x511ee0);
    if (!g_ecx) return;
    g_eax=streamsvc_word(g_eax)+4;
    g_ecx=g_eax+510;
    for (g_esi=256;g_esi;--g_esi) {
        uint32_t colour=streamsvc_half(g_ecx);
        g_edx=colour&31;
        g_eax=(colour>>10)&32;
        g_edi=fc_stream_colour((uint16_t)colour)|g_eax;
        streamsvc_store16(g_ecx,g_edi);
        g_ecx-=2;
    }
}

/* The stream is sliced into windows. The low half of the saved
   counter counts records in a window. A resource can span several
   SHOC data chunks and its condition can refuse the header. */
static void stream_parse(uint32_t frame,enum stream_step step) {
    switch (step) {
    case STREAM_READER_NEXT: goto reader_next;
    case STREAM_DISPATCH: goto dispatch;
    case STREAM_RESTORE: goto restore;
    case STREAM_SKIP: goto skip;
    case STREAM_CHECK: goto check;
    case STREAM_RELEASE: goto release;
    case STREAM_DONE: goto done;
    case STREAM_COLOUR_TABLE: goto colour_table;
    case STREAM_ENQUEUE: goto enqueue;
    case STREAM_CLEAR: goto clear;
    case STREAM_OFFER: goto offer;
    case STREAM_TRACK: goto track;
    case STREAM_BEGIN: break;
    }

    fc_frame_save(frame+16);
    player_test(g_esi=0);
    STREAMSVC_INVOKE(frame,0x41654b,FC_ENTRY(fc_guest_readerpump),1);
    if (!g_eax) goto done;
    g_eax=streamsvc_word(STREAM_READER);
    MEM32(frame+16)=g_edi=g_eax;
    if (!g_eax) goto done;
    goto reader;

reader_next:
    g_edi=MEM32(frame+16);
    g_esi=MEM32(frame+20);
reader:
    streamsvc_store16(STREAM_LOADED,streamsvc_half(STREAM_LOADED)+1);
    g_ecx=streamsvc_word(g_eax+8);
    g_edx=streamsvc_word(STREAM_WINDOW);
    g_ebx=g_eax+8;
    g_esi=(g_esi+65536)&0xffff0000u;
    player_sub(g_ecx,g_edx);
    MEM32(frame+20)=g_esi;
    if ((int32_t)g_ecx>=(int32_t)g_edx) goto release;

dispatch:
    g_eax=MEM32(frame+20)+1;
    g_ebp=streamsvc_word(g_edi+g_ecx+PC_READ_PAYLOAD+PC_PACKET_LENGTH);
    g_esi=g_edi+g_ecx+PC_READ_PAYLOAD;
    MEM32(frame+20)=g_eax;
    g_eax=streamsvc_word(g_esi);
    switch (g_eax) {
    case 0x46494c4c: /* FILL */
        streamsvc_store(g_ebx,g_edx);
        goto check;
    case 0x4354524c: /* CTRL */
        if (streamsvc_half(STREAM_TOTAL)==65535) {
            g_edx=streamsvc_word(g_esi+20)/FC_MUSIC_CHUNK_BYTES;
            streamsvc_store16(STREAM_TOTAL,g_edx);
            g_eax=streamsvc_word(g_esi+12);
            streamsvc_store(STREAM_MUSIC,g_eax);
            g_ecx=streamsvc_word(g_esi+16);
            streamsvc_store(STREAM_MUSIC_BASE,g_ecx);
            g_edx=streamsvc_word(g_esi+20);
            streamsvc_store(STREAM_DATA_BASE,g_edx);
        }
        goto skip;
    case 0x4d534943: goto offer; /* MSIC */
    case 0x53484f43: break;     /* SHOC */
    default: goto skip;
    }

    g_eax=streamsvc_word(g_esi+16);
    if (g_eax==0x53484452) { /* SHDR */
        player_sub(g_eax,0x53484452);
        STREAMSVC_INVOKE(frame,0x416637,FC_ENTRY(fc_guest_readheader),STREAM_CURRENT,g_esi);
        if (g_eax) goto done;
        goto skip;
    }
    if (g_eax!=0x53444154) goto skip; /* SDAT */
    g_ecx+=20;
    g_ebp-=20;
    streamsvc_store(g_ebx,g_ecx);
    g_eax=streamsvc_word(STREAM_CURRENT);
    if (!g_eax) goto skip;
    g_edi=streamsvc_word(g_eax);
    g_edi+=streamsvc_word(STREAM_FILLED);
    g_esi+=20;
    stream_move(g_edi,g_esi,g_ebp);
    g_edi+=g_ebp;
    g_esi+=g_ebp;
    g_ecx=streamsvc_word(STREAM_FILLED);
    g_eax=streamsvc_word(STREAM_CURRENT);
    g_ecx+=g_ebp;
    streamsvc_store(STREAM_FILLED,g_ecx);
    g_edx=streamsvc_word(g_eax+32);
    if (g_ecx!=g_edx) goto restore;

    g_ecx=streamsvc_word(g_eax+20);
    player_sub(g_ecx,3);
    if (g_ecx<=3) goto enqueue;
    if (g_ecx!=5) goto colour_table;
    g_eax=fc_frame_low8(g_eax,fc_speech_loaded(streamsvc_byte(STREAM_STATE)));
    g_ecx=streamsvc_byte(STREAM_REPLACE_SPEECH);
    streamsvc_store(STREAM_DEADLINE,0);
    streamsvc_store8(STREAM_STATE,g_eax);
    if (g_ecx) {
        g_eax|=FC_SPEECH_FINISHED;
        streamsvc_store8(STREAM_REPLACE_SPEECH,0);
        streamsvc_store8(STREAM_STATE,g_eax);
    }
    g_eax=streamsvc_word(0x511f68);
    player_test(g_eax);
    if (!g_eax) {
        streamsvc_store8(STREAM_RESUME_MUSIC,1);
        STREAMSVC_INVOKE(frame,0x4166fd,FC_ENTRY(fc_guest_resumestream),1);
    }
    goto clear;

colour_table:
    stream_colour_table();
    goto clear;
enqueue:
    STREAMSVC_INVOKE(frame,0x4167a9,FC_ENTRY(fc_guest_queueresource),g_eax);
clear:
    streamsvc_store(STREAM_CURRENT,0);
restore:
    g_edi=MEM32(frame+16);
    goto skip;
offer:
    stream_offer(frame,0);
    goto skip;
track:
    stream_offer(frame,1);
skip:
    streamsvc_store(g_ebx,streamsvc_word(g_ebx)+g_ebp);
check:
    g_ecx=streamsvc_word(g_ebx);
    g_edx=streamsvc_word(STREAM_WINDOW);
    player_sub(g_ecx,g_edx);
    if ((int32_t)g_ecx<(int32_t)g_edx) goto dispatch;
release:
    streamsvc_call(0x416725,FC_ENTRY(fc_guest_advanceread),frame-4,0);
    STREAMSVC_INVOKE(frame,0x41672c,FC_ENTRY(fc_guest_readerpump),0);
    g_eax=streamsvc_word(STREAM_READER);
    MEM32(frame+16)=g_eax;
    if (g_eax) goto reader_next;
done:
    fc_frame_return(frame+16);
    player_add(frame+16,8);
    g_esp=frame+28;
}

void fc_guest_parsechunks(void) { stream_parse(g_esp-24,STREAM_BEGIN); }
void fc_guest_resume_parsechunks_0(void) { stream_parse(g_esp,STREAM_READER_NEXT); }
void fc_guest_resume_parsechunks_1(void) { stream_parse(g_esp,STREAM_DISPATCH); }
void fc_guest_resume_parsechunks_2(void) { stream_parse(g_esp,STREAM_RESTORE); }
void fc_guest_resume_parsechunks_3(void) { stream_parse(g_esp,STREAM_SKIP); }
void fc_guest_resume_parsechunks_4(void) { stream_parse(g_esp,STREAM_CHECK); }
void fc_guest_resume_parsechunks_5(void) { stream_parse(g_esp,STREAM_RELEASE); }
void fc_guest_resume_parsechunks_6(void) { stream_parse(g_esp,STREAM_DONE); }
void fc_guest_resume_parsechunks_7(void) { stream_parse(g_esp,STREAM_COLOUR_TABLE); }
void fc_guest_resume_parsechunks_8(void) { stream_parse(g_esp,STREAM_ENQUEUE); }
void fc_guest_resume_parsechunks_9(void) { stream_parse(g_esp,STREAM_CLEAR); }
void fc_guest_resume_parsechunks_10(void) { stream_parse(g_esp,STREAM_OFFER); }
void fc_guest_resume_parsechunks_11(void) { stream_parse(g_esp,STREAM_TRACK); }
