/* PC sound packets, pooled voices and event associations. The adapter
 * retains the width, order and aliasing of guest fields across calls. */
#include "native_voices.h"
#include "native_soundsvc.h"
#include "rewrite_voice_layout.h"
#include "math/native_vector.h"
#include "rewrite_voices.h"
#include "core/abi/rewrite_transfer.h"

static inline uint32_t sound_read(uint32_t p,unsigned width) {
    uint32_t v=width==4?MEM32(p):MEM8(p);
    return v;
}

static inline void sound_store(uint32_t p,unsigned width,uint32_t v) {
    if (width==4) MEM32(p)=v;
    else if (width==2) MEM16(p)=v=(uint16_t)v;
    else MEM8(p)=v=(uint8_t)v;
}

static inline uint32_t word_at(uint32_t p) {return sound_read(p,4);}
static inline uint32_t byte_at(uint32_t p) {return sound_read(p,1);}
static inline void put_word(uint32_t p,uint32_t v) {sound_store(p,4,v);}
static inline void put_byte(uint32_t p,uint32_t v) {sound_store(p,1,v);}

/* Arguments have already been placed at the requested depth. A
 * zero-argument call has no arithmetic stack adjustment on return. */
static inline void sound_call(uint32_t site,void (*child)(void),uint32_t slot,unsigned argc) {
    uint32_t caller=g_cur_func;
    g_esp=slot+4;
    (void)site;
    MEM32(slot)=RECOMP_RETADDR;
    g_esp=slot;
    child();
    g_cur_func=caller;
    if (argc) {
        player_add(g_esp,4*argc);
        g_esp+=4*argc;
    }
}

void fc_guest_association_add(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+4);
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=FC_SOUND_REQUEST_LIMIT;
    MEM32(sp-12)=PC_SOUND_REQUEST_ALIASES;
    MEM32(sp-16)=g_eax;
    player_test(g_esi=UINT32_MAX);
    sound_call(0x432c30,FC_ENTRY(fc_guest_resolve_sound_alias),sp-20,3);
    player_sub(g_eax,FC_SOUND_UNASSIGNED);
    if (g_eax!=FC_SOUND_UNASSIGNED) {
        uint32_t count=word_at(PC_ASSOC_COUNT);
        player_sub(count,PC_ASSOC_CAPACITY);
        if ((int32_t)count<PC_ASSOC_CAPACITY) {
            /* New rows join the ranked list at zero priority. The service
               will compute audibility and try for a voice on the next mixer pass. */
            uint32_t item=word_at(PC_ASSOC_FREE);
            MEM32(sp-8)=g_ecx=item;
            put_word(PC_ASSOC_FREE,word_at(item+PC_ASSOC_NEXT));
            uint32_t owner=MEM32(sp+8);
            g_esi=(uint32_t)(int8_t)byte_at(item+PC_ASSOC_INDEX);
            sound_store(item+PC_ASSOC_SAMPLE,2,g_eax);
            uint32_t x=MEM32(sp+12);
            put_word(item+PC_ASSOC_OWNER,owner);
            put_word(item+PC_ASSOC_X,x);
            g_eax=MEM32(sp+16);
            player_test(g_edx=0);
            put_word(item+PC_ASSOC_VOICE,0);
            put_word(item+PC_ASSOC_Z,g_eax);
            put_word(item+PC_ASSOC_PRIORITY,0);
            sound_call(0x432c7c,FC_ENTRY(fc_guest_association_rank),sp-12,1);
        }
    }
    g_eax=g_esi;
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

/* Local events and requests use different tables and exclusive bounds.
   Shared aliases 70..129 ignore both caller arguments. Only a sample
   with at least one variant can be used. */
void fc_guest_resolve_sound_alias(void) {
    uint32_t sp=g_esp,event=MEM32(sp+4);
    MEM32(sp-4)=g_esi;
    int shared=(int32_t)event>=FC_SOUND_COMMON;
    uint32_t limit=shared?FC_SOUND_ALIAS_LIMIT:MEM32(sp+12);
    g_edx=shared?PC_SOUND_SHARED_ALIASES:MEM32(sp+8);
    player_test(g_ecx=event);
    g_eax=FC_SOUND_UNASSIGNED;
    if ((int32_t)event>0) {
        player_sub(event,limit);
        if ((int32_t)event<(int32_t)limit) {
            uint32_t slot=shared?event-FC_SOUND_COMMON:event;
            uint32_t sample=byte_at(g_edx+slot);
            g_edx=15*sample;
            /* The PC probes the descriptor even for an unmapped byte (255). */
            uint32_t variants=byte_at(pc_sound_descriptor(sample)+PC_SAMPLE_VARIANTS);
            g_ecx=fc_frame_low8(sample*3,variants);
            fc_frame_test_value8(variants);
            if (variants) g_eax=sample;
        }
    }
    g_esp=sp+4;
}

/* Preserve insertion order for equal priorities. A row with zero
   priority goes straight to the tail without traversing the list. */
void fc_guest_association_rank(void) {
    uint32_t sp=g_esp,item=MEM32(sp+4);
    MEM32(sp-4)=g_esi;
    g_edx=word_at(item+PC_ASSOC_PRIORITY);
    uint32_t next=0,prev=0;
    if (g_edx) {
        next=word_at(PC_ASSOC_FIRST);
        while (next && (int32_t)g_edx<=(int32_t)word_at(next+PC_ASSOC_PRIORITY)) {
            prev=next;
            next=word_at(next+PC_ASSOC_NEXT);
        }
    } else prev=word_at(PC_ASSOC_LAST);
    put_word(item+PC_ASSOC_PREV,prev);
    put_word(item+PC_ASSOC_NEXT,next);
    put_word(prev?prev+PC_ASSOC_NEXT:PC_ASSOC_FIRST,item);
    if (next) put_word(next+PC_ASSOC_PREV,item);
    uint32_t n=word_at(PC_ASSOC_COUNT);
    if (!next) put_word(PC_ASSOC_LAST,item);
    g_ecx=prev;
    player_flags(FK_INC,n,1,0);
    put_word(PC_ASSOC_COUNT,g_eax=n+1);
    g_esp=sp+4;
}

void fc_guest_association_move(void) {
    uint32_t index=MEM32(g_esp+20);
    player_test(g_eax=index);
    if ((int32_t)index>=0) {
        g_ecx=MEM32(g_esp+8);
        g_edx=MEM32(g_esp+12);
        g_eax=pc_sound_association(index);
        put_word(g_eax+PC_ASSOC_X,g_ecx);
        put_word(g_eax+PC_ASSOC_Z,g_edx);
    }
    g_esp+=4;
}

void fc_guest_voice_bind(void) {
    uint32_t voice=g_ecx=MEM32(g_esp+8);
    player_test(voice);
    if (voice) {
        uint32_t handle=g_eax=MEM32(g_esp+4);
        player_test(handle);
        if (handle) {
            /* The handle slot can itself overlap the voice serial. */
            put_word(handle+PC_VOICE_HANDLE_SLOT,voice);
            g_ecx=word_at(voice+PC_VOICE_SERIAL);
            put_word(handle+PC_VOICE_HANDLE_SERIAL,g_ecx);
        }
    }
    g_esp+=4;
}

void fc_guest_voice_valid(void) {
    uint32_t handle=g_ecx=MEM32(g_esp+4);
    FcVoiceHandle held={word_at(handle+PC_VOICE_HANDLE_SLOT),0};
    g_eax=held.voice;
    if (held.voice) {
        g_eax=word_at(held.voice+PC_VOICE_SERIAL);
        held.serial=g_edx=word_at(handle+PC_VOICE_HANDLE_SERIAL);
    }
    int valid=fc_voice_matches(held,g_eax);
    if (valid) player_sub(g_eax,g_edx);
    else fc_frame_test_value8(0);
    g_eax=fc_frame_low8(g_eax,valid);
    g_esp+=4;
}

void fc_guest_voice_release(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    g_eax=fc_frame_low8(g_eax,0);
    uint32_t handle=g_esi=MEM32(sp+4);
    player_test(handle);
    if (handle) {
        FcVoiceHandle held={word_at(handle+PC_VOICE_HANDLE_SLOT),0};
        player_test(g_ecx=held.voice);
        if (held.voice) {
            uint32_t live=g_edx=word_at(held.voice+PC_VOICE_SERIAL);
            held.serial=g_edi=word_at(handle+PC_VOICE_HANDLE_SERIAL);
            player_sub(live,held.serial);
            /* A stale release leaves the handle and current occupant alone.
               Clear a matching pointer only after stop returns. */
            if (fc_voice_matches(held,live)) {
                MEM32(sp-12)=held.voice;
                sound_call(0x43443d,FC_ENTRY(fc_guest_voice_stop_if),sp-16,1);
                put_word(g_esi+PC_VOICE_HANDLE_SLOT,0);
                g_eax=fc_frame_low8(g_eax,1);
            }
        }
    }
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

/* Spatial, transient and reserved lanes each have a head and a word
   count. The per-sample queue has its own head and a byte count. */
static const uint32_t sound_heads[3]={0x4a1558,0x4a1d1c,0x4a1d20};
static const uint32_t sound_counts[3]={0x4a1bf8,0x4a1d18,0x4a1570};

/* Both ordered queues keep equal priorities in arrival order. Return
   the neighbors as they stood on insertion. An empty list skips the
   priority read and leaves the caller's saved register live. */
typedef struct { uint32_t before,after,priority; } VoiceNeighbors;
static VoiceNeighbors ordered_voice(uint32_t voice,uint32_t head,unsigned next,unsigned prev) {
    VoiceNeighbors n={0,word_at(head),g_esi};
    if (n.after) {
        n.priority=word_at(voice+PC_VOICE_PRIORITY);
        while (n.after && fc_voice_precedes(word_at(n.after+PC_VOICE_PRIORITY),n.priority)) {
            n.before=n.after;
            n.after=word_at(n.after+next);
        }
    }
    put_word(voice+prev,n.before);
    put_word(voice+next,n.after);
    put_word(n.before?n.before+next:head,voice);
    if (n.after) put_word(n.after+prev,voice);
    return n;
}

void fc_guest_voice_unlink(void) {
    uint32_t sp=g_esp,voice=MEM32(sp+4);
    MEM32(sp-4)=g_esi;
    uint32_t descriptor=g_edx=pc_sound_descriptor(word_at(voice+PC_VOICE_SAMPLE));
    uint32_t prev=word_at(voice+PC_VOICE_SAMPLE_PREV);
    uint32_t link=prev?prev+PC_VOICE_SAMPLE_NEXT:descriptor+PC_SAMPLE_HEAD;
    put_word(link,word_at(voice+PC_VOICE_SAMPLE_NEXT));
    g_ecx=word_at(voice+PC_VOICE_SAMPLE_NEXT);
    g_eax=voice;
    if (g_ecx) {
        g_eax=word_at(voice+PC_VOICE_SAMPLE_PREV);
        put_word(g_ecx+PC_VOICE_SAMPLE_PREV,g_eax);
    }
    uint32_t old=byte_at(descriptor+PC_SAMPLE_ACTIVE);
    g_eax=fc_frame_low8(g_eax,old-1);
    player_flags(FK_NARROW(FK_DEC,24),old<<24,1u<<24,0);
    put_byte(descriptor+PC_SAMPLE_ACTIVE,g_eax);
    g_esp=sp+4;
}

void fc_guest_voice_link(void) {
    uint32_t sp=g_esp;
    uint32_t voice=g_edx=MEM32(sp+4);
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    uint32_t descriptor=pc_sound_descriptor(word_at(voice+PC_VOICE_SAMPLE));
    VoiceNeighbors n=ordered_voice(voice,descriptor+PC_SAMPLE_HEAD,
                                   PC_VOICE_SAMPLE_NEXT,PC_VOICE_SAMPLE_PREV);
    g_ecx=n.before;
    uint32_t old=byte_at(descriptor+PC_SAMPLE_ACTIVE);
    player_flags(FK_NARROW(FK_INC,24),old<<24,1u<<24,0);
    g_eax=fc_frame_low8(n.after,old+1);
    put_byte(descriptor+PC_SAMPLE_ACTIVE,g_eax);
    g_esp=sp+4;
}

/* Read the live neighbors after device release. The free list takes
   over the forward lane link before the sample links are removed. */
static void return_voice_to_pool(uint32_t voice) {
    uint32_t prev=word_at(voice+PC_VOICE_LANE_PREV);
    if (prev) {
        g_ecx=word_at(voice+PC_VOICE_LANE_NEXT);
        put_word(prev+PC_VOICE_LANE_NEXT,g_ecx);
    } else {
        unsigned lane=fc_voice_lane(byte_at(voice+PC_VOICE_KIND));
        uint32_t first=word_at(voice+PC_VOICE_LANE_NEXT);
        if (lane==FC_VOICE_SPATIAL) g_ecx=first;
        if (lane==FC_VOICE_TRANSIENT) g_edx=first;
        put_word(sound_heads[lane],first);
    }
    uint32_t next=word_at(voice+PC_VOICE_LANE_NEXT);
    if (next) {
        g_edx=word_at(voice+PC_VOICE_LANE_PREV);
        put_word(next+PC_VOICE_LANE_PREV,g_edx);
    }
    put_word(voice+PC_VOICE_FREE_NEXT,word_at(PC_VOICE_FREE_HEAD));
    put_word(PC_VOICE_FREE_HEAD,voice);
    uint32_t count=sound_counts[fc_voice_lane(byte_at(voice+PC_VOICE_KIND))];
    put_word(count,word_at(count)-1);
    g_ecx=word_at(PC_VOICE_FREE_COUNT)+1;
    put_word(PC_VOICE_FREE_COUNT,g_ecx);
}

void fc_guest_voice_stop(void) {
    uint32_t sp=g_esp,voice=MEM32(sp+4);
    MEM32(sp-4)=g_esi;
    g_esi=voice;
    uint32_t serial=g_eax=word_at(voice+PC_VOICE_SERIAL);
    player_test(serial);
    if (serial) {
        /* Invalidate handles before the device can release the buffer. */
        MEM32(sp-8)=voice;
        put_word(voice+PC_VOICE_SERIAL,0);
        sound_call(0x433998,FC_ENTRY(fc_guest_samplestop),sp-12,1);
        return_voice_to_pool(voice);

        uint32_t sample=g_eax=word_at(voice+PC_VOICE_SAMPLE);
        player_sub(sample,FC_SOUND_UNASSIGNED);
        if (sample!=FC_SOUND_UNASSIGNED) {
            MEM32(sp-8)=voice;
            sound_call(0x433a31,FC_ENTRY(fc_guest_voice_unlink),sp-12,1);
        }
        /* Detach the association last. Its pointer in the voice is
           cleared when the slot is assigned to its next user. */
        uint32_t owner=word_at(voice+PC_VOICE_OWNER);
        player_test(owner);
        if (owner) put_word(owner+PC_ASSOC_VOICE,0);
    }
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_voice_stop_if(void) {
    uint32_t sp=g_esp;
    player_test(g_eax=MEM32(sp+4));
    if (g_eax) {
        MEM32(sp-4)=g_eax;
        sound_call(0x433af9,FC_ENTRY(fc_guest_voice_stop),sp-8,1);
    }
    g_esp=sp+4;
}

void fc_guest_voice_take(void) {
    g_eax=0;
    if (word_at(PC_VOICE_FREE_COUNT)) {
        g_eax=word_at(PC_VOICE_FREE_HEAD);
        put_word(PC_VOICE_FREE_HEAD,word_at(g_eax+PC_VOICE_FREE_NEXT));
        uint32_t n=word_at(PC_VOICE_FREE_COUNT);
        player_flags(FK_DEC,n,1,0);
        put_word(PC_VOICE_FREE_COUNT,g_ecx=n-1);
    } else player_test(0);
    g_esp+=4;
}

void fc_guest_voice_place(void) {
    uint32_t sp=g_esp,voice=MEM32(sp+4);
    g_ecx=voice;
    MEM32(sp-4)=g_esi;
    unsigned lane=fc_voice_lane(byte_at(voice+PC_VOICE_KIND));
    uint32_t head=sound_heads[lane],count=sound_counts[lane];
    if (lane==FC_VOICE_TRANSIENT) {
        VoiceNeighbors n=ordered_voice(voice,head,PC_VOICE_LANE_NEXT,PC_VOICE_LANE_PREV);
        g_esi=n.priority;
        g_eax=n.after;
        g_edx=n.before;
        put_word(count,word_at(count)+1);
    } else {
        uint32_t first=word_at(head);
        if (first) {
            put_word(first+PC_VOICE_LANE_PREV,voice);
            first=word_at(head);
        }
        put_word(voice+PC_VOICE_LANE_NEXT,first);
        put_word(voice+PC_VOICE_LANE_PREV,0);
        g_eax=word_at(count)+1;
        put_word(head,voice);
        put_word(count,g_eax);
    }
    uint32_t sample=word_at(voice+PC_VOICE_SAMPLE);
    player_sub(sample,FC_SOUND_UNASSIGNED);
    if (sample!=FC_SOUND_UNASSIGNED) {
        MEM32(sp-8)=voice;
        sound_call(0x433cf6,FC_ENTRY(fc_guest_voice_link),sp-12,1);
    }
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

static uint32_t choose_voice(uint32_t sp) {
    uint32_t sample=g_ebp;
    uint32_t descriptor=g_eax=pc_sound_descriptor(sample);
    player_sub(sample,FC_SOUND_UNASSIGNED);
    uint8_t active=0,limit=0;
    if (sample!=FC_SOUND_UNASSIGNED) {
        active=byte_at(descriptor+PC_SAMPLE_ACTIVE);
        g_ecx=fc_frame_low8(g_ecx,active);
        limit=byte_at(descriptor+PC_SAMPLE_LIMIT);
        g_edx=fc_frame_low8(g_edx,limit);
        fc_frame_cmp8(g_ecx,g_edx);
    }
    FcVoiceSearch search=fc_voice_search(sample,active,limit);
    if (search==FC_VOICE_SAMPLE_HEAD) {
        /* Reaching the sample cap bypasses even a nonempty free list. */
        g_eax=word_at(descriptor+PC_SAMPLE_HEAD);
    } else {
        sound_call(0x433b82,FC_ENTRY(fc_guest_voice_take),sp-20,0);
        if (g_eax) return g_eax;
        g_eax=word_at(sound_heads[FC_VOICE_TRANSIENT]);
    }

    uint32_t victim=g_eax;
    if (!victim) return 0;
    uint32_t existing=word_at(victim+PC_VOICE_PRIORITY),incoming=g_edi;
    if (!fc_voice_can_replace(existing,incoming)) return 0;
    player_sub(existing,incoming);
    if (search==FC_VOICE_SAMPLE_HEAD) {
        uint8_t kind=byte_at(victim+PC_VOICE_KIND);
        fc_frame_cmp8(kind,FC_VOICE_TRANSIENT);
        /* The exact transient kind bypasses the association read. */
        uint32_t owner=0;
        if (kind!=FC_VOICE_TRANSIENT) {
            owner=g_ecx=word_at(victim+PC_VOICE_OWNER);
            player_test(owner);
        }
        if (!fc_voice_capped_victim(kind,owner)) return 0;
    }

    /* Stopping returns a slot to the pool. The second take determines
       which slot we actually own after the callbacks. */
    MEM32(sp-20)=victim;
    sound_call(0x433b9c,FC_ENTRY(fc_guest_voice_stop),sp-24,1);
    sound_call(0x433ba4,FC_ENTRY(fc_guest_voice_take),sp-20,0);
    return g_eax;
}

static void assign_voice(uint32_t sp,uint32_t voice) {
    uint32_t kind=MEM32(sp+12),priority=g_edi;
    put_word(voice+PC_VOICE_SAMPLE,g_ebp);
    put_byte(voice+PC_VOICE_GAIN,g_ebx);
    put_byte(voice+PC_VOICE_KIND,kind);
    put_word(voice+PC_VOICE_OWNER,0);
    put_word(voice+PC_VOICE_PRIORITY,priority);

    /* A bonus is a second store. INC preserves carry from the full
       kind comparison or, on the bonus path, the wrapping addition. */
    uint32_t placed=fc_voice_placed_priority(priority,kind);
    uint32_t carry=kind<FC_VOICE_TRANSIENT;
    if (placed!=priority) {
        carry=placed<priority;
        put_word(voice+PC_VOICE_PRIORITY,placed);
    }
    put_word(voice+PC_VOICE_BUFFER,0);
    g_edx=word_at(PC_VOICE_NEXT_SERIAL);
    put_word(voice+PC_VOICE_SERIAL,g_edx);
    put_byte(voice+PC_VOICE_REQUESTED_GAIN,255);

    /* Reread the counter after publishing the slot. On wrap the pool
       advances to one while the child sees the zero increment in EAX. */
    uint32_t old=word_at(PC_VOICE_NEXT_SERIAL);
    FcVoiceSerial serial=fc_voice_advance_serial(old);
    player_flags(FK_INC,old,1,carry);
    g_eax=serial.incremented;
    put_word(PC_VOICE_NEXT_SERIAL,g_eax);
    if (serial.next!=serial.incremented) put_word(PC_VOICE_NEXT_SERIAL,serial.next);
    MEM32(sp-20)=voice;
    put_word(voice+PC_VOICE_VARIANT,0);
    sound_call(0x433bfb,FC_ENTRY(fc_guest_voice_place),sp-24,1);
}

void fc_guest_voice_alloc(void) {
    uint32_t sp=g_esp;
    fc_frame_save(sp);
    g_ebx=MEM32(sp+4);
    g_ebp=MEM32(sp+16);
    g_edi=fc_voice_priority(g_ebx,MEM32(sp+8));
    g_esi=0;
    uint32_t voice=g_esi=choose_voice(sp);
    g_ecx=0;
    player_sub(voice,0);
    if (voice) assign_voice(sp,voice);
    g_eax=voice;
    fc_frame_return(sp);
}

enum {
    LISTENERS=0x4a1b90, LISTENER_COUNT=0x4a1d10, MASTER_GAIN=0x4a1d30, STEREO_MIX=0x4a1554,
    PLAYER_COUNT=0x511f50, SHARED_VIEW=0x511f54, ACTIVE_VIEW=0x511fa0
};

static void centered_sound(uint32_t packet,uint32_t count,uint32_t actor) {
    g_edx=packet;
    put_byte(packet,byte_at(MASTER_GAIN));
    if (!byte_at(SHARED_VIEW) && word_at(PLAYER_COUNT)==2) count=1;
    unsigned pan=FC_CENTER_PAN;
    player_sub(count,2);
    if (count==2) {
        uint32_t stereo=word_at(STEREO_MIX);
        player_test(stereo);
        if (stereo) {
            player_test(actor);
            if (actor) {
                uint32_t player=word_at(actor+0xac);
                uint32_t side=(uint32_t)(int8_t)byte_at(player+0xc1);
                if (!side) {
                    player_sub(0,0);
                    pan=0;
                } else {
                    player_flags(FK_DEC,side,1,0);
                    if (side==1) pan=127;
                }
            }
        }
    }
    put_byte(packet+1,pan);
    put_byte(packet+2,1);
}

/* Both listeners use the same planar metric. In split view the first
 * call leaves the original coordinates live for the second listener. */
static uint32_t split_distance(uint32_t sp,uint32_t packet,uint32_t *first) {
    uint32_t z=word_at(LISTENERS+8);
    g_ebx=packet;
    g_ebp=word_at(LISTENERS);
    g_eax=g_edi-z;
    player_sub(g_esi,g_ebp);
    g_edx=g_esi-g_ebp;
    MEM32(sp-24)=g_ecx=packet+4;
    put_word(packet+8,g_eax);
    put_word(packet+4,g_edx);
    sound_call(0x433018,FC_ENTRY(fc_guest_distance2),sp-28,1);
    *first=g_ebp=g_eax;
    g_edx=word_at(LISTENERS+24);
    g_ecx=word_at(LISTENERS+16);
    g_edi-=g_edx;
    player_sub(g_esi,g_ecx);
    g_esi-=g_ecx;
    MEM32(sp-24)=g_eax=packet+12;
    put_word(packet+12,g_esi);
    put_word(packet+16,g_edi);
    sound_call(0x43303b,FC_ENTRY(fc_guest_distance2),sp-28,1);
    return g_eax;
}

static uint32_t single_distance(uint32_t sp,uint32_t packet,unsigned slot) {
    g_eax=LISTENERS+16*slot;
    uint32_t z=word_at(g_eax+8);
    g_ebx=word_at(g_eax);
    g_edi-=z;
    g_ebp=packet;
    player_sub(g_esi,g_ebx);
    g_esi-=g_ebx;
    g_ecx=packet+4;
    put_word(packet+8,g_edi);
    MEM32(sp-24)=g_ecx;
    put_word(packet+4,g_esi);
    sound_call(0x43332b,FC_ENTRY(fc_guest_distance2),sp-28,1);
    return g_eax;
}

static void position_sound(uint32_t sp,uint32_t packet,uint32_t count) {
    unsigned slot=0,carry=0;
    uint32_t view=byte_at(SHARED_VIEW);
    g_edx=fc_frame_low8(g_edx,view);
    if (!view) {
        uint32_t players=word_at(PLAYER_COUNT);
        carry=players<2;
        if (players==2) {
            slot=word_at(ACTIVE_VIEW)&1;
            count=1;
        }
    }
    int ok=1;
    unsigned pending=0;
    if (count!=1 && count!=2) {
        player_flags(FK_DEC,count-1,1,carry);
        g_edx=fc_frame_low8(g_edx,byte_at(MASTER_GAIN));
        put_byte(packet,g_edx);
    } else {
        uint32_t first=FC_HEARING_RADIUS;
        uint32_t last=count==2 ? split_distance(sp,packet,&first) : single_distance(sp,packet,slot);
        ok=(int32_t)first<FC_HEARING_RADIUS || (int32_t)last<FC_HEARING_RADIUS;
        if (!ok) {
            player_sub(last,FC_HEARING_RADIUS);
            MEM32(sp-4)=0;
            put_byte(packet,0);
        } else {
            uint32_t master=word_at(MASTER_GAIN);
            FcAttenuation right=fc_sound_level(last,master,count==2);
            uint32_t volume=right.volume;
            g_edx=right.raw;
            if (count==2) {
                FcAttenuation left=fc_sound_level(first,master,1);
                MEM32(sp+4)=right.volume;
                MEM32(sp+12)=right.volume;
                g_edx=left.raw==left.volume ? left.distance : left.raw;
                if ((right.volume-left.volume)>>31) volume=left.volume;
            }
            put_byte(packet,volume);
            uint32_t stereo=word_at(STEREO_MIX);
            player_test(stereo);
            pending=stereo!=0;
        }
    }
    if (!pending) put_byte(packet+1,FC_CENTER_PAN);
    put_byte(packet+2,!pending);
}

void fc_guest_audio_prepare(void) {
    uint32_t sp=g_esp;
    uint32_t count=word_at(LISTENER_COUNT);
    MEM32(sp-4)=1;
    MEM32(sp-8)=g_ebx;
    MEM32(sp-12)=g_ebp;
    MEM32(sp-16)=g_esi;
    MEM32(sp-20)=g_edi;
    g_esi=MEM32(sp+4);
    g_edi=MEM32(sp+8);
    uint32_t packet=MEM32(sp+12);
    if (g_esi || g_edi) position_sound(sp,packet,count);
    else centered_sound(packet,count,MEM32(sp+16));
    g_eax=g_ecx=MEM32(sp-4);
    g_edi=MEM32(sp-20);
    g_esi=MEM32(sp-16);
    g_ebp=MEM32(sp-12);
    g_ebx=MEM32(sp-8);
    g_esp=sp+4;
}

void fc_guest_audio_pan(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebx;
    uint32_t p=g_ebx=MEM32(sp+4);
    uint32_t done=byte_at(p+2);
    g_eax=fc_frame_low8(g_eax,done);
    fc_frame_test_value8(done);
    if (!done) {
        uint32_t view=byte_at(SHARED_VIEW);
        g_ecx=fc_frame_low8(g_ecx,view);
        MEM32(sp-8)=g_edi;
        MEM32(sp-12)=g_esi;
        g_edi=word_at(LISTENER_COUNT);
        unsigned slot=0;
        if (!view && word_at(PLAYER_COUNT)==2) {
            slot=word_at(ACTIVE_VIEW)&1;
            g_edi=1;
        }
        player_shift(slot*16,0);
        MEM32(sp-16)=g_esi=p+4;
        MEM32(sp-20)=g_eax=word_at(LISTENERS+slot*16+12);
        sound_call(0x4333e7,FC_ENTRY(fc_guest_audio_rotate),sp-24,2);
        int early_done=0;
        if (g_edi==2) {
            player_sub(g_edi,2);
            g_ecx=word_at(LISTENERS+28);
            MEM32(sp-16)=g_edi=p+12;
            MEM32(sp-20)=g_ecx;
            sound_call(0x433403,FC_ENTRY(fc_guest_audio_rotate),sp-24,2);
            uint32_t x=word_at(p+4);
            uint32_t other=word_at(p+12);
            FcSplitPan pan=fc_sound_pan(x,other);
            g_edx=pan.left+pan.right;
            g_ecx=fc_shift_signed(other,11)+32;
            if (g_edx>127) {
                player_sub(g_edx,127);
                g_eax=127;
            } else {
                early_done=g_ecx>>31;
                g_ecx=pan.right;
                g_eax=g_edx;
                player_add(pan.left,pan.right);
            }
        } else {
            g_edx=fc_shift_signed(word_at(p+4),10);
            uint32_t value=g_edx+64;
            if (value>>31) player_test(g_eax=0);
            else {
                player_sub(value,127);
                g_eax=value>127?127:value;
            }
        }
        if (early_done) put_byte(p+2,1);
        put_byte(p+1,g_eax);
        if (!early_done) put_byte(p+2,1);
        g_esi=MEM32(sp-12);
        g_edi=MEM32(sp-8);
    }
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_audio_rotate(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebp;
    MEM32(sp-16)=g_esi;
    g_ebp=sp-4;
    player_sub(g_ebp,8);
    MEM32(sp-20)=g_eax=sp+4;
    MEM32(sp-24)=g_ecx=sp-8;
    MEM32(sp-28)=g_edx=MEM32(sp+4);
    sound_call(0x457ee3,FC_ENTRY(fc_guest_sincos),sp-32,3);
    uint32_t p=g_ecx=MEM32(sp+8);
    uint32_t x=word_at(p);
    MEM32(sp-12)=x;
    uint32_t c=MEM32(sp+4),s=MEM32(sp-8);
    uint32_t z=word_at(p+4);
    put_word(p,fc_fixed_product(x,c)-fc_fixed_product(z,s));
    uint32_t zs=fc_fixed_product(x,s);
    MEM32(sp+8)=z=word_at(p+4);
    uint32_t zc=fc_fixed_product(z,c);
    player_add(zc,zs);
    g_eax=zc+zs;
    g_edx=zc&0xffff0000u;
    g_esi=MEM32(sp-16);
    put_word(p+4,g_eax);
    g_ebp=MEM32(sp-4);
    g_esp=sp+4;
}
