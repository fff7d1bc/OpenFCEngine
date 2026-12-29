/* Exercise the installed sound reader and startup tables with
   synthetic input and the same bounds checks as the desktop player. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "platform/game_memory.h"
#include "platform/records.h"
#include "audio/menu_audio.h"
FcAudioStatus fc_read_installed_data(FILE *file, const char **digest);
int fc_compiled_boot(void);
size_t fc_test_sound_sample(unsigned id, uint8_t *bytes, size_t capacity);
#define FC_MENU_SHA256 "f696a33885602b79f311604ee25f9f20db865674ec4c11befb2aef6ab4b9fac3"
enum ReadFault { NORMAL, BUFFER, SEEK_LENGTH, LENGTH_QUERY, SEEK_SAMPLE, SHORT_SAMPLE };
static enum ReadFault fault;
static unsigned sample_reads;

/* Exercise failures which can leave the stream error flag clear. */
static int unbuffer(FILE *file, char *buffer, int mode, size_t size) {
    assert(!buffer && mode==_IONBF && !size);
    return fault==BUFFER ? -1 : setvbuf(file,buffer,mode,size);
}
static int move_stream(FILE *file, long offset, int whence) {
    if ((fault==SEEK_LENGTH && whence==SEEK_END) ||
        (fault==SEEK_SAMPLE && whence==SEEK_SET)) return -1;
    return fseek(file,offset,whence);
}
static long query_length(FILE *file) {
    return fault==LENGTH_QUERY ? -1L : ftell(file);
}
static size_t read_sample(void *dest, size_t size, size_t count, FILE *file) {
    assert(size==1 && count>0);
    ++sample_reads;
    return fread(dest,size,count-(fault==SHORT_SAMPLE),file);
}
#define fread read_sample
#define fseek move_stream
#define ftell query_length
#define setvbuf unbuffer
#include <platform/data_stream.c>
#undef setvbuf
#undef ftell
#undef fseek
#undef fread
#include "ui/rewrite_menu_layout.h"
enum { FC_CI_NUM0=96, FC_CI_DIV=111 };
enum { FC_MN_CONNECTED=0x487ac8, FC_MN_LEFT=0x488148, FC_MN_RIGHT=0x488170 };

static unsigned char expected[19347];
static FcAudioStatus verification=FC_AUDIO_MISMATCH;

int fc_sample_digest(unsigned char *bytes,unsigned n,char digest[65]) {
    assert(n==sizeof expected && sample_reads==9 && !memcmp(bytes,expected,n));
    if(verification==FC_AUDIO_CHECK_FAILED)return 0;
    memcpy(digest,FC_MENU_SHA256,65);
    if(verification==FC_AUDIO_MISMATCH)digest[63]=digest[63]=='0'?'1':'0';
    return 1;
}

static FcAudioStatus read_source(const char *name) {
    FILE *f=fopen(name,"rb");
    assert(f);
    sample_reads=0;
    const char *pin="stale";
    FcAudioStatus result=fc_read_installed_data(f,&pin);
    if (result==FC_AUDIO_READY) assert(pin && !strcmp(pin,FC_MENU_SHA256));
    else assert(!pin);
    assert(!fclose(f));
    return result;
}

static void label(uint32_t va,const char *text,unsigned capacity) {
    size_t size=strlen(text)+1;
    assert(size<=capacity && !strchr(text,'%'));
    assert(!memcmp(fc_game_pointer(va),text,size));
}

static unsigned quarter_sample(unsigned phase) {
    uint16_t value;
    memcpy(&value,fc_game_pointer(0x48b8c8+2*phase),sizeof value);
    return value;
}

static void directions_and_surfaces(void) {
    /* Each reflected pair must form a unit vector to Q15 rounding error. */
    assert(!quarter_sample(0) && quarter_sample(1024)==32768);
    for (unsigned phase=1;phase<=1024;++phase) {
        unsigned x=quarter_sample(phase), y=quarter_sample(1024-phase);
        assert(quarter_sample(phase-1)<=x && x<=32768);
        unsigned square=x*x+y*y, unit=1u<<30;
        /* Two half-unit rounding errors change r^2 by at most sqrt(2)*r+0.5. */
        assert(square>=unit-46342 && square<=unit+46342);
    }
    /* Horizontal and diagonal are the endpoints of the bearing octant. */
    assert(!fc_get_u32(0x48c110) && fc_get_u32(0x48c150)==(1u<<29));
    for (unsigned i=1;i<=16;++i)
        assert(fc_get_u32(0x48c110+4*i)>fc_get_u32(0x48c110+4*(i-1)));
    /* A 16.16 identity basis followed by zero translation. */
    for (unsigned i=0;i<12;i++)
        assert(fc_get_u32(0x48c158+4*i)==(i%4==0 ? 65536u : 0));
    for (unsigned i=1;i<256;++i) {
        unsigned exponent=fc_get_u8(0x48c188+i);
        assert(exponent<8 && (1u<<exponent)<=i && i<(2u<<exponent));
    }

    /* Tags 10 and 11 are fatal on foot. Hovering avoids tags 12 and 13. */
    for (unsigned i=0;i<2;++i) {
        unsigned walk=0x48c290+i, hover=walk+10;
        assert(fc_get_u8(walk+4)==0xff && fc_get_u8(hover+4)==(8u<<i));
        assert(fc_get_u8(walk+6)==(8u<<i) && !fc_get_u8(hover+6));
        assert(fc_get_u8(walk+8)==1 && fc_get_u8(hover+8)==1);
    }
}

static void controls_and_results(void) {
    /* Both players have three presets. Each reserves a trailing empty pair. */
    for (unsigned player=0;player<2;++player) {
        unsigned keyboard=0x48afb8+player*360;
        assert(!fc_get_u32(keyboard) && fc_get_u32(keyboard+4)==FC_CI_NUM0+8);
        assert(fc_get_u32(keyboard+8*7+4)==(player?FC_CI_DIV:'Z'));
        for (unsigned layout=0;layout<3;++layout) {
            unsigned pair=keyboard+120*layout;
            for (unsigned action=0;action<14;++action)
                assert(fc_get_u32(pair+8*action)==(layout!=0));
            assert(!fc_get_u32(pair+112) && !fc_get_u32(pair+116));
            if (layout) assert(fc_get_u32(pair+4)==20);
        }
    }

    /* The score renderer follows pointers and writes the two level digits
       in place. A translation must fit without moving any of those slots. */
    unsigned limit=0x4873f0;
    assert(fc_get_u32(0x4871c4)==0x487160);
    for (unsigned i=0;i<25;++i) {
        unsigned label=fc_get_u32(0x487160+4*i);
        assert(label>=0x487234 && label<limit && !(label%4));
        assert(fc_get_u8(label) && memchr(fc_game_pointer(label),0,limit-label));
        limit=label;
    }
    assert(limit==0x487234 && fc_get_u32(0x487168)==0x4873cc);
    assert(!strcmp(fc_game_pointer(0x4873cc+6),"10"));
}

static uint32_t action_at(unsigned buttons,unsigned index) {
    return fc_get_u32(buttons+index*PC_MENU_BUTTON_BYTES+PC_MENU_BUTTON_ACTION);
}

static void menu_actions(void) {
    static const FcMenuAction main_actions[]={
        FC_MENU_NEW,FC_MENU_LOAD,FC_MENU_SAVE,FC_MENU_HOST,FC_MENU_JOIN,
        FC_MENU_SETTINGS,FC_MENU_HELP,FC_MENU_QUIT,FC_MENU_PLAYERS,
        FC_MENU_MODE,FC_MENU_MOVIE,FC_MENU_START
    };
    static const FcMenuAction linked_actions[]={FC_MENU_LEAVE,FC_MENU_SETTINGS,FC_MENU_MODE,FC_MENU_START};
    for (unsigned i=0;i<12;i++) assert(action_at(PC_MENU_MAIN_BUTTONS,i)==main_actions[i]);
    for (unsigned i=0;i<4;i++) assert(action_at(0x487a18,i)==linked_actions[i]);
    for (unsigned i=0;i<PC_MENU_GEAR_PER_PLAYER;i++) {
        int weapon=i<PC_MENU_WEAPON_ARROWS;
        assert(action_at(PC_MENU_GEAR_P1,i)==(weapon?FC_MENU_GEAR_ONE:FC_MENU_DIFFICULTY_ONE));
        assert(action_at(PC_MENU_GEAR_P2,i)==(weapon?FC_MENU_GEAR_TWO:FC_MENU_DIFFICULTY_TWO));
    }
    for (unsigned i=0;i<FC_CAMPAIGN_SLOTS;i++) assert(action_at(PC_MENU_CW_BUTTONS,i)==FC_MENU_MAP);
    for (unsigned i=0;i<FC_ASSAULT_SLOTS;i++) assert(action_at(PC_MENU_PA_BUTTONS,i)==FC_MENU_MAP);
    assert(action_at(PC_MENU_CW_MOVIE,0)==FC_MENU_BRIEF);
    assert(action_at(PC_MENU_PA_MOVIE,0)==FC_MENU_BRIEF);
    for (unsigned i=0;i<2;i++) assert(action_at(PC_MENU_LEVEL_BUTTONS,i)==FC_MENU_LEVEL);
}

static void drawing_modes(void) {
    menu_actions();
    assert(fc_get_u32(FC_MN_CONNECTED+PC_MENU_PANEL_CAPTION)==FC_MENU_CAPTION_NONE);
    assert(fc_get_u32(FC_MN_LEFT+PC_MENU_PANEL_CAPTION)==FC_MENU_CAPTION_LEFT);
    assert(fc_get_u32(FC_MN_RIGHT+PC_MENU_PANEL_CAPTION)==FC_MENU_CAPTION_RIGHT);
    assert(fc_get_u32(0x48c988)==640 && fc_get_u32(0x48c98c)==480);
    /* No startup slots hold setup, edge or scan converter addresses. */
    for (unsigned i=0;i<15*4;i++) assert(fc_get_u32(0x48cd10+4*i)==0);
}

int main(void) {
    uint8_t sample[6000];
    FILE *f=fopen("expected.dat","rb");
    assert(f && fread(expected,1,sizeof expected,f)==sizeof expected);
    assert(fgetc(f)==EOF && feof(f) && !fclose(f));
    assert(!fc_compiled_boot());
    assert(!fc_test_sound_sample(154,sample,sizeof sample));
    assert(read_source("source.dat")==FC_AUDIO_MISMATCH && !fc_compiled_boot());
    verification=FC_AUDIO_CHECK_FAILED;
    assert(read_source("source.dat")==FC_AUDIO_CHECK_FAILED && !fc_compiled_boot());
    verification=FC_AUDIO_READY;
    assert(read_source("short.dat")==FC_AUDIO_MISMATCH && !sample_reads && !fc_compiled_boot());
    for (fault=BUFFER;fault<=SHORT_SAMPLE;++fault) {
        assert(read_source("source.dat")==FC_AUDIO_UNREADABLE && !fc_compiled_boot());
        assert(sample_reads==(fault==SHORT_SAMPLE));
    }
    fault=NORMAL;
    assert(read_source("source.dat")==FC_AUDIO_READY && fc_compiled_boot());
    drawing_modes();
    directions_and_surfaces();
    controls_and_results();
    /* Initialization leaves former host service slots empty. */
    for (unsigned i=0x514424;i<=0x51476c;i+=4)
        assert(fc_get_u32(i)==0);
    assert(!fc_test_sound_sample(153,sample,sizeof sample));
    assert(!fc_test_sound_sample(163,sample,sizeof sample));
    const unsigned lengths[]={669,1751,989,2936,1821,2085,2397,896,5803};
    size_t offset=0;
    for (unsigned id=154;id<=162;++id) {
        size_t n=lengths[id-154];
        assert(!fc_test_sound_sample(id,sample,n-1));
        assert(fc_test_sound_sample(id,sample,sizeof sample)==n);
        assert(!memcmp(sample,expected+offset,n));
        offset+=n;
    }
    assert(offset==sizeof expected);
    label(0x488c40,"Linked player",14);
    label(0x48c8c4,"Future Cop LAPD",21);
    label(0x48c8f8,"\nNot enough memory to start.",35);
    /* A failed second read revokes the previously accepted audio. */
    verification=FC_AUDIO_MISMATCH;
    assert(read_source("source.dat")==FC_AUDIO_MISMATCH && !fc_compiled_boot());
    assert(!fc_test_sound_sample(162,sample,sizeof sample));
    label(0x488c40,"Linked player",14);
    label(0x48c8f8,"\nNot enough memory to start.",35);
    fc_game_storage_end();
    return 0;
}
