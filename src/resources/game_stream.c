/* The game thread consumes completed archive reads. Music borrows chunks
   until the device acknowledges them. Speech and portrait data live in
   dedicated buffers so repeated lines need no new read. */
#include "rendering/hud/hud.h"
#include "platform/rewrite_display_layout.h"
#include "game_stream.h"
#include "archive_reader.h"
#include "game_pool.h"
#include "native_streamsvc.h"
#include "audio/game_audio.h"
#include "audio/native_speech.h"
#include "audio/playback.h"
#include "audio/audio_world.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "rendering/hud/rewrite_radio_layout.h"
#include "ui/install_settings.h"
#include "platform/records.h"
#include <string.h>

typedef struct {
    int16_t key;
    uint8_t bound;
    uint32_t actor;
} SpeechRequest;

typedef struct {
    uint32_t slots[FC_MUSIC_SLOTS];
    unsigned first,next;
} PacketQueue;

static struct {
    char mission[264];
    uint16_t loaded,total;
    uint32_t held,nodes,completed,current,filled,resources;
    uint32_t speech,image,frame_start,deadline,key;
    uint8_t state,stopped,replace;
    uint16_t first,count;
    SpeechRequest requests[FC_SPEECH_CAPACITY];
    uint32_t track_size,track_offset,sequence,primed;
    enum FcStreamPhase phase;
    PacketQueue incoming,returned;
} stream;

uint32_t fc_stream_frame_start(void) { return stream.frame_start; }
uint8_t fc_stream_flags(void) { return stream.state; }
uint32_t fc_stream_image(void) { return stream.image; }
uint32_t fc_stream_speech_key(void) { return stream.key; }
void fc_stream_set_resources(uint32_t table) { stream.resources=table; }

static FcReadBlock *block_at(uint32_t address) {
    return fc_game_pointer(address);
}

/* Sweep successors first. Releasing the head last preserves the order
   in which the reader will reuse blocks on the next visit. */
static void release_packet(uint32_t packet) {
    --block_at(fc_get_u32(packet))->references;
    if (!stream.held) return;
    FcReadBlock *block=block_at(stream.held);
    while (block->next) {
        uint32_t id=block->next;
        FcReadBlock *next=block_at(id);
        if (next->references) block=next;
        else {
            block->next=next->next;
            next->next=0;
            fc_reader_recycle(id);
        }
    }
    block=block_at(stream.held);
    if (!block->references) {
        uint32_t id=stream.held;
        stream.held=block->next;
        block->next=0;
        fc_reader_recycle(id);
    }
}

static int offer(PacketQueue *queue,uint32_t packet) {
    if (queue->slots[queue->next]) return 0;
    queue->slots[queue->next]=packet;
    queue->next=fc_stream_advance(queue->next,FC_MUSIC_SLOTS);
    return 1;
}

static uint32_t take(PacketQueue *queue) {
    uint32_t packet=queue->slots[queue->first];
    if (packet) {
        queue->slots[queue->first]=0;
        queue->first=fc_stream_advance(queue->first,FC_MUSIC_SLOTS);
    }
    return packet;
}

void fc_stream_return_packet(uint32_t packet) {
    if (!offer(&stream.returned,packet)) release_packet(packet);
}

static void reap(void) {
    uint32_t packet;
    while ((packet=take(&stream.returned))) release_packet(packet);
}

static void drain(void) {
    uint32_t packet;
    while ((packet=take(&stream.incoming))) fc_stream_return_packet(packet);
}

FcMusicPacket fc_stream_take_packet(void) {
    uint32_t packet=take(&stream.incoming);
    if (!packet) return (FcMusicPacket){0};
    uint32_t sequence=fc_get_u16(packet+22)+1;
    stream.sequence=fc_music_wrap_sequence(sequence,fc_get_u16(packet+20)) ? 0 : sequence;
    const uint8_t *data=fc_game_pointer(packet+FC_MUSIC_HEADER_BYTES);
    return (FcMusicPacket){data,fc_music_payload_size(fc_get_u32(packet+4)),packet};
}

void fc_stream_release_music(void) {
    if (stream.phase==FC_STREAM_OFF) return;
    if (!(stream.state&FC_SPEECH_LOADING)) fc_read_stream.stopped=1;
    drain();
    stream.phase=FC_STREAM_OFF;
}

void fc_stream_resume(int check_volume) {
    if (!stream.track_size || (check_volume && !fc_music_volume())) return;
    if (!fc_read_stream.stopped || (stream.state&FC_SPEECH_LOADING)) return;
    FcMusicResume resume=fc_music_resume(stream.phase);
    stream.phase=resume.phase;
    if (resume.clear_prefill) stream.primed=0;
    fc_read_stream.resource=UINT32_MAX;
    fc_read_stream.stopped=0;
    fc_read_stream.position=fc_music_position(fc_read_stream.data_base,stream.sequence)+stream.track_offset;
}

static void offer_music(uint32_t owner,uint32_t packet) {
    if (!fc_music_accepts(stream.phase) || !offer(&stream.incoming,packet)) return;
    ++block_at(owner)->references;
    fc_set_u32(packet,owner);
    if (stream.phase!=FC_STREAM_PRIMING) stream.phase=FC_STREAM_PLAYING;
    else if (fc_music_can_start(++stream.primed)) {
        if (fc_music_start()) stream.phase=FC_STREAM_PLAYING;
        else fc_stream_release_music();
    }
    if (!stream.phase) return;
    if (fc_music_track_end(fc_get_u16(packet+22)+1,fc_get_u16(packet+20)) && fc_read_stream.stopped==1) {
        fc_read_stream.stopped=0;
        fc_read_stream.position=fc_read_stream.data_base+stream.track_offset;
    }
}

static void release_part(uint8_t part) {
    FcSpeechRelease change=fc_speech_release(stream.state,part);
    stream.state=change.cleared;
    if (change.finish) stream.state|=FC_SPEECH_FINISHED;
}

void fc_stream_release_speech(void) {
    release_part(FC_SPEECH_VOICE);
}

void fc_stream_interrupt(void) {
    if (stream.stopped) return;
    stream.stopped=1;
    fc_speech_stop();
    stream.deadline=0;
    stream.replace=0;
    stream.state=fc_speech_interrupted(stream.state);
}

void fc_stream_watch(void) {
    reap();
    if (!stream.deadline || !fc_speech_watchdog(stream.deadline,fc_audio_now())) return;
    stream.deadline=0;
    fc_stream_interrupt();
    if (stream.state&FC_SPEECH_LOADING) {
        stream.state=0;
        stream.key=UINT32_MAX;
    }
    if (!fc_get_u32(PC_MISSION_PAUSED) && (!stream.phase || stream.phase==FC_STREAM_SPEECH)) {
        fc_read_stream.stopped=1;
        fc_stream_resume(1);
    }
}

static uint32_t put_request(SpeechRequest request,int prepend) {
    unsigned index;
    if (prepend) {
        stream.first=fc_speech_previous((int16_t)stream.first);
        index=stream.first;
    } else index=fc_speech_tail(stream.first,stream.count);
    stream.requests[index]=request;
    if (fc_speech_room((int16_t)stream.count)) ++stream.count;
    return index;
}

uint32_t fc_stream_append(uint32_t key) {
    if ((int32_t)fc_get_u32(PC_PHASE)>4 || !fc_movie_volume()) return 0;
    if (!fc_speech_room((int16_t)stream.count)) return fc_movie_volume();
    return put_request((SpeechRequest){.key=(int16_t)key},0);
}

uint32_t fc_stream_first(uint32_t key) {
    if ((int32_t)fc_get_u32(PC_PHASE)>4 || !fc_movie_volume()) return 0;
    enum FcSpeechPriority priority=fc_speech_priority((int16_t)stream.count,stream.state);
    if (priority==FC_SPEECH_ORDINARY) return fc_stream_append(key);
    if (priority==FC_SPEECH_REPLACE) stream.replace=1;
    else fc_stream_interrupt();
    return put_request((SpeechRequest){.key=(int16_t)key},1);
}

int fc_stream_request(uint32_t key,uint32_t actor,int force) {
    enum FcSpeechAdmission request=fc_speech_actor((int16_t)stream.count,force);
    if (request==FC_SPEECH_REJECT ||
        (request==FC_SPEECH_NEEDS_IDLE && !fc_speech_idle(stream.state)) ||
        (int32_t)fc_get_u32(PC_PHASE)>4) return 0;
    int prepend=request==FC_SPEECH_INTERRUPT;
    if (prepend) fc_stream_interrupt();
    /* A world screen requests the same portrait as the radio HUD. */
    if (fc_get_u8(actor+PC_ACTOR_CLASS)==34) {
        fc_set_u32(actor+PC_ACTOR_FLAGS,fc_get_u32(actor+PC_ACTOR_FLAGS)|8);
        fc_set_u32(PC_RADIO_SCREEN_COUNT,fc_get_u32(PC_RADIO_SCREEN_COUNT)+1);
        fc_set_u8(actor+VIDEO_FLAGS,fc_get_u8(actor+VIDEO_FLAGS)|1);
        fc_set_u16(actor+VIDEO_STREAM,key);
    }
    put_request((SpeechRequest){(int16_t)key,1,actor},prepend);
    return 1;
}

/* A repeat reuses the loaded bytes and does not drain the music ring. */
void fc_stream_service(void) {
    if (!stream.count || !fc_speech_idle(stream.state)) return;
    SpeechRequest request=stream.requests[stream.first];
    uint32_t key=(uint32_t)request.key;
    fc_bind_speech(request.bound ? key : UINT32_MAX,request.bound ? request.actor : 0);
    if (fc_speech_reuses_stream(key,stream.key)) {
        stream.state=fc_speech_restarted(stream.state);
    } else {
        if (fc_music_waiting(stream.phase)) return;
        if (stream.phase && fc_music_queued()<=FC_MUSIC_READY_TICKS) return;
        if (stream.phase && stream.phase!=FC_STREAM_SPEECH) {
            fc_read_stream.stopped=1;
            drain();
            reap();
            stream.phase=FC_STREAM_SPEECH;
        }
        stream.key=key;
        stream.deadline=fc_audio_now()+FC_SPEECH_TIMEOUT;
        stream.state=FC_SPEECH_LOADING;
        stream.replace=0;
    }
    stream.stopped=0;
    --stream.count;
    stream.first=fc_speech_tail(stream.first,1);
    if (stream.state==FC_SPEECH_LOADING) {
        fc_read_stream.seen=0;
        fc_read_stream.stopped=0;
        fc_read_stream.resource=key;
        fc_read_stream.position=fc_read_stream.data_base+fc_get_u32(stream.resources+12*key+4);
    }
}

uint32_t fc_stream_palette(void) {
    return fc_get_u32(stream.image)+4;
}

uint32_t fc_stream_radio_frame(void) {
    enum FcSpeechFrame frame=fc_speech_frame(stream.state);
    if (frame==FC_SPEECH_EMPTY) return 0;
    if (frame==FC_SPEECH_START) {
        stream.state|=FC_SPEECH_PLAYING;
        uint32_t voice=fc_get_u32(stream.speech);
        fc_speech_load(stream.key,fc_get_u32(voice),fc_game_pointer(voice+4));
        fc_speech_start();
        if (stream.state&FC_SPEECH_IMAGE) stream.frame_start=fc_get_u32(PC_MISSION_CLOCK)-FC_RADIO_INTERVAL;
        else stream.state&=~FC_SPEECH_PORTRAIT;
    }
    if (!(stream.state&FC_SPEECH_IMAGE)) return 0;
    uint32_t data=fc_get_u32(stream.image);
    int32_t index=fc_stream_frame(fc_get_u32(PC_MISSION_CLOCK)-stream.frame_start);
    if (index>=(int32_t)fc_get_u32(data)) {
        release_part(FC_SPEECH_PORTRAIT);
        return 0;
    }
    return data+PC_RADIO_HEADER_BYTES+(uint32_t)index*PC_RADIO_FRAME_BYTES;
}

void fc_stream_colours(void) {
    static int converted;
    if (converted) return;
    converted=1;
    if (fc_get_u8(PC_DISPLAY_RGB565) && !fc_get_u32(PC_DISPLAY_RENDERER))
        for (unsigned i=0;i<16;i++)
            fc_set_u16(PC_HUD_INKS+2*i,fc_stream_colour(fc_get_u16(PC_HUD_INKS+2*i)));
}

static void convert_portrait(uint32_t resource) {
    if (fc_get_u32(PC_DISPLAY_RENDERER) || !fc_get_u8(PC_DISPLAY_RGB565)) return;
    uint32_t palette=fc_get_u32(resource)+4;
    for (unsigned i=0;i<256;i++) {
        uint16_t rgb=fc_get_u16(palette+i*2);
        fc_set_u16(palette+i*2,fc_stream_colour(rgb)|((rgb>>10)&32));
    }
}

static void enqueue(uint32_t resource) {
    uint32_t node=fc_pool_take(stream.nodes);
    if (!node) return;
    fc_set_u32(node,0);
    fc_set_u32(node+4,resource);
    uint32_t tail=stream.completed;
    if (!tail) stream.completed=node;
    else {
        while (fc_get_u32(tail)) tail=fc_get_u32(tail);
        fc_set_u32(tail,node);
    }
}

static void advance_read(uint32_t id) {
    FcReadBlock *block=block_at(id);
    fc_read_stream.output=block->next;
    block->next=block->consumed=0;
    if ((int32_t)block->references<=0) {
        fc_reader_recycle(id);
        return;
    }
    uint32_t *link=&stream.held;
    while (*link) link=&block_at(*link)->next;
    *link=id;
}

/* Most headers contain a condition and a preparation program. Csac keeps
   the program bytes inline. Classes five and six use the media buffers
   reserved at open. Other resource types consume arena space on demand. */
static void read_header(uint32_t source) {
    uint32_t extra=0;
    if (fc_get_u32(source+24)==0x43736163) {
        extra=((fc_get_u32(source+48)+fc_get_u32(source+52)+3)&~3u)+8;
    } else {
        uint32_t initial=source+56+fc_get_u32(source+48);
        if (!(uint8_t)fc_run_expression(source+56,0,UINT32_MAX,0)) return;
        fc_run_expression(initial,0,UINT32_MAX,0);
    }
    switch (fc_get_u32(source+24)) {
    case 0x43626d70: case 0x43707972: fc_set_u32(source+20,1); break;
    case 0x43616374: fc_set_u32(source+20,3); break;
    }
    uint32_t kind=fc_get_u32(source+20),resource=source;
    if (kind<=3) {
        resource=fc_pool_alloc(fc_get_u32(source+32)+extra+48,kind);
        stream.current=resource;
    } else if (kind==5 || kind==6) {
        resource=kind==5 ? stream.speech : stream.image;
        stream.current=resource;
        stream.state|=kind==5 ? 1 : FC_SPEECH_IMAGE;
    }
    stream.filled=0;
    memmove(fc_game_pointer(resource+20),fc_game_pointer(source+20),extra+28);
    fc_set_u32(resource,resource+48+extra);
    for (unsigned i=1;i<=4;i++) fc_set_u32(resource+4*i,0);
}

static void read_data(uint32_t source,uint32_t bytes) {
    uint32_t resource=stream.current;
    if (!resource) return;
    uint32_t output=fc_get_u32(resource)+stream.filled;
    memmove(fc_game_pointer(output),fc_game_pointer(source),bytes);
    stream.filled+=bytes;
    if (stream.filled!=fc_get_u32(resource+32)) return;
    uint32_t kind=fc_get_u32(resource+20);
    if (kind<=3) enqueue(resource);
    else if (kind==5) {
        stream.deadline=0;
        stream.state=fc_speech_loaded(stream.state);
        if (stream.replace) {
            stream.state|=FC_SPEECH_FINISHED;
            stream.replace=0;
        }
        if (!fc_get_u32(PC_MISSION_PAUSED)) {
            fc_read_stream.stopped=1;
            fc_stream_resume(1);
        }
    } else convert_portrait(resource);
    stream.current=0;
}

static void parse_block(uint32_t id) {
    FcReadBlock *block=block_at(id);
    ++stream.loaded;
    while (block->consumed<FC_MUSIC_CHUNK_BYTES) {
        uint32_t packet=id+PC_READ_PAYLOAD+block->consumed;
        uint32_t remaining=FC_MUSIC_CHUNK_BYTES-block->consumed;
        if (remaining<8) break;
        uint32_t size=fc_get_u32(packet+4);
        if (size<8 || size>remaining) break;
        switch (fc_get_u32(packet)) {
        case 0x46494c4c: /* FILL */
            block->consumed=FC_MUSIC_CHUNK_BYTES;
            return;
        case 0x4354524c: /* CTRL */
            if (stream.total==UINT16_MAX) {
                stream.total=fc_get_u32(packet+20)/FC_MUSIC_CHUNK_BYTES;
                stream.track_size=fc_get_u32(packet+12);
                stream.track_offset=fc_get_u32(packet+16);
                fc_read_stream.data_base=fc_get_u32(packet+20);
            }
            break;
        case 0x4d534943: /* MSIC */
            if (size>=FC_MUSIC_HEADER_BYTES) offer_music(id,packet);
            break;
        case 0x53484f43: /* SHOC */
            if (size<20) break;
            if (fc_get_u32(packet+16)==0x53484452 && size>=56) read_header(packet);
            else if (fc_get_u32(packet+16)==0x53444154) read_data(packet+20,size-20);
            break;
        }
        block->consumed+=size;
    }
}

uint32_t fc_stream_progress(void) {
    if (!stream.total || stream.total==UINT16_MAX) return 0;
    return stream.loaded*1024u/stream.total;
}

uint32_t fc_poll_resource(int parse) {

    if (parse) {
        for (uint32_t id=fc_reader_pump(1);id;id=fc_reader_pump(0)) {
            parse_block(id);
            advance_read(id);
        }
    }
    if (fc_read_stream.phase==1 && !fc_read_stream.output) {
        stream.total=UINT16_MAX;
        stream.loaded=0;
        stream.track_size=stream.track_offset=0;
        fc_read_stream.data_base=0;
        fc_reader_open(stream.mission);
        fc_read_stream.position=0;
        fc_read_stream.stopped=0;
        fc_read_stream.phase=2;
    }
    uint32_t node=stream.completed;
    if (!node) return 0;
    stream.completed=fc_get_u32(node);
    uint32_t resource=fc_get_u32(node+4);
    fc_pool_return(stream.nodes,node);
    return resource;
}

void fc_stream_open(const char *mission) {
    /* Keep the last portrait origin across the transition. A new picture
       publishes its own origin when the first frame becomes available. */
    stream.speech=fc_pool_alloc(0x25b42,2);
    stream.image=fc_pool_alloc(PC_RADIO_STORAGE_BYTES,2);
    fc_set_u32(PC_RADIO_SCREEN_COUNT,0);
    stream.key=UINT32_MAX;
    stream.state=stream.replace=stream.stopped=0;
    stream.deadline=stream.resources=0;
    uint32_t blocks=fc_pool_alloc(FC_MUSIC_SLOTS*sizeof(FcReadBlock),2);
    fc_reader_reset(blocks,fc_game_pointer(blocks));
    stream.held=stream.current=stream.completed=0;
    stream.loaded=0;
    stream.total=UINT16_MAX;
    stream.track_size=stream.track_offset=0;
    stream.nodes=fc_pool_create(640,8,2);
    size_t length=strlen(mission);
    if (length<sizeof stream.mission) memcpy(stream.mission,mission,length+1);
    else stream.mission[0]=0;
    char shared[264];
    if (!fc_install_path(shared,sizeof shared,FC_PATH_MISSIONS,"GlblData")) shared[0]=0;
    fc_reader_open(shared);
    stream.returned=(PacketQueue){0};
    stream.incoming=(PacketQueue){0};
    stream.count=stream.first=0;
    stream.phase=FC_STREAM_OFF;
    stream.sequence=0;
}

void fc_stream_close(void) {
    fc_stream_interrupt();
    fc_reader_close();
    stream.track_size=stream.track_offset=0;
    if (stream.nodes) fc_pool_free(stream.nodes);
    stream.nodes=0;
    fc_pool_free(stream.speech);
    fc_pool_free(stream.image);
    stream.image=0;
}
