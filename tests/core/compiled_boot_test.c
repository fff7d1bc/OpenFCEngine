/* Offline check for the installation build. All file bytes except the
   project's command dialog are synthetic. Replace the platform and hash
   service, keeping the real data reader, memory writes and formatter. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum { BASE=0x400000, SPAN=0x122000 };
static uint32_t guest[SPAN/4];
static unsigned bindings, sounds;
enum ReadFault { NORMAL, BUFFER, SEEK_LENGTH, LENGTH_QUERY, SEEK_SAMPLE, SHORT_SAMPLE };
static enum ReadFault fault;
static unsigned sample_reads;

static void *hle_ptr(uint32_t address) {
    assert(address>=BASE && address-BASE<SPAN);
    return (unsigned char *)guest+(address-BASE);
}
#define MEM32(p) (*(uint32_t *)hle_ptr(p))
#define MEM8(p) (*(unsigned char *)hle_ptr(p))

static uint32_t hle_vm_reserve(uint32_t address, uint32_t size) {
    assert(address==BASE && size==SPAN);
    memset(guest,0,sizeof guest);
    return address;
}

static int hle_module_add(const char *name,uint32_t base,uint32_t span,unsigned dialog,int main) {
    assert(name && name[0] && base==BASE && span<=SPAN && dialog==222 && main);
    return 0;
}

static uint32_t hle_resolve_or_stub(const char *name) {
    assert(name && *name);
    return ++bindings;
}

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
#include <core/compiled_boot.c>
#undef setvbuf
#undef ftell
#undef fseek
#undef fread
#include <core/startup/rewrite_formatter.h>

static unsigned char expected[sizeof initial_data];
static FcAudioStatus verification=FC_AUDIO_MISMATCH;

FcAudioStatus fc_check_menu_samples(unsigned char *bytes,unsigned n,const char *digest) {
    assert(n==sizeof expected-FC_DIALOG_SIZE && !strcmp(digest,FC_MENU_SHA256));
    assert(sample_reads==9 && !memcmp(bytes,expected+FC_DIALOG_SIZE,n));
    return verification;
}

int fc_ui_sound(const uint8_t *pcm,unsigned n) {
    assert(sounds<LENGTH(effects) && effects[sounds].size==n);
    assert(!memcmp(pcm,expected+effects[sounds].offset,n));
    return ++sounds;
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

static void label(uint32_t va,const char *text,unsigned capacity,int console) {
    unsigned size=(unsigned)strlen(text)+1;
    assert(size<=capacity && !strchr(text,'%'));
    assert(fc_format_allowed(va,console));
    assert(!fc_format_allowed(va,!console));
    for (unsigned i=0;i<size;++i) {
        assert(MEM8(va+i)==(unsigned char)text[i]);
        MEM8(va+i)^=1;
        assert(!fc_format_allowed(va,console));
        MEM8(va+i)^=1;
    }
}

static unsigned quarter_sample(unsigned phase) {
    uint16_t value;
    memcpy(&value,hle_ptr(0x48b8c8+2*phase),sizeof value);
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
    assert(!MEM32(0x48c110) && MEM32(0x48c150)==(1u<<29));
    for (unsigned i=1;i<=16;++i)
        assert(MEM32(0x48c110+4*i)>MEM32(0x48c110+4*(i-1)));
    for (unsigned i=1;i<256;++i) {
        unsigned exponent=MEM8(0x48c188+i);
        assert(exponent<8 && (1u<<exponent)<=i && i<(2u<<exponent));
    }

    /* Tags 10 and 11 are fatal on foot. Hovering avoids tags 12 and 13. */
    for (unsigned i=0;i<2;++i) {
        unsigned walk=0x48c290+i, hover=walk+10;
        assert(MEM8(walk+4)==0xff && MEM8(hover+4)==(8u<<i));
        assert(MEM8(walk+6)==(8u<<i) && !MEM8(hover+6));
        assert(MEM8(walk+8)==1 && MEM8(hover+8)==1);
    }
}

static void controls_and_results(void) {
    /* Both players have three presets. Each reserves a trailing empty pair. */
    for (unsigned player=0;player<2;++player) {
        unsigned keyboard=0x48afb8+player*360;
        assert(!MEM32(keyboard) && MEM32(keyboard+4)==FC_CI_NUM0+8);
        assert(MEM32(keyboard+8*7+4)==(player?FC_CI_DIV:'Z'));
        for (unsigned layout=0;layout<3;++layout) {
            unsigned pair=keyboard+120*layout;
            for (unsigned action=0;action<14;++action)
                assert(MEM32(pair+8*action)==(layout!=0));
            assert(!MEM32(pair+112) && !MEM32(pair+116));
            if (layout) assert(MEM32(pair+4)==20);
        }
    }

    /* The score renderer follows pointers and writes the two level digits
       in place. A translation must fit without moving any of those slots. */
    unsigned limit=0x4873f0;
    assert(MEM32(0x4871c4)==0x487160);
    for (unsigned i=0;i<25;++i) {
        unsigned label=MEM32(0x487160+4*i);
        assert(label>=0x487234 && label<limit && !(label%4));
        assert(MEM8(label) && memchr(hle_ptr(label),0,limit-label));
        limit=label;
    }
    assert(limit==0x487234 && MEM32(0x487168)==0x4873cc);
    assert(!strcmp(hle_ptr(0x4873cc+6),"10"));
    assert(MEM32(0x4875e8)==154 && MEM32(0x4875e8+7*4)==154);
}

static void drawing_modes(void) {
    assert(MEM32(0x48c988)==640 && MEM32(0x48c98c)==480);
    for (unsigned top=0;top<3;++top) {
        const uint32_t p=0x48ccf4+4*top;
        assert(MEM8(p)==MEM8(p+3) && MEM8(p+1)==MEM8(p+2));
        assert(MEM8(p)==32*((top+1)%3) && MEM8(p+1)==32*((top+2)%3));
    }
    assert(MEM32(0x48cd0c)==UINT32_MAX);
    for (unsigned mode=0;mode<15;++mode) {
        const uint32_t p=0x48cd10+16*mode;
        assert(MEM32(p) && MEM32(p+4)==FC_ENTRY_resume_rastersetup_17);
        assert(MEM32(p+8) && MEM32(p+8)==MEM32(p+12));
        for (unsigned other=0;other<mode;++other)
            assert(MEM32(p+8)!=MEM32(0x48cd18+16*other));
    }
    assert(MEM32(0x48cd30)==FC_ENTRY_rastersetup);
    assert(MEM32(0x48cd38)==FC_ENTRY_rastermode2);
    assert(MEM32(0x48ce08)==0 && MEM8(0x48ce0c)==4);
}

int main(void) {
    unsigned n=0;
    FILE *f=fopen("expected.dat","rb");
    assert(f && fread(expected,1,sizeof expected,f)==sizeof expected);
    assert(fgetc(f)==EOF && feof(f) && !fclose(f));
    assert(!fc_compiled_boot());
    assert(fc_menu_effect(154,&n)==-1 && !n);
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
    assert(bindings==200);
    for (unsigned i=0;i<bindings;++i) assert(MEM32(services[i].slot)==i+1);
    for (unsigned i=0;i<LENGTH(startup_parts);++i) {
        assert(!memcmp(hle_ptr(startup_parts[i].va),
                       expected+startup_parts[i].offset,startup_parts[i].size));
    }
    assert(fc_menu_effect(153,&n)==-1 && fc_menu_effect(163,&n)==-1 && !n);
    for (unsigned id=154;id<=162;++id) {
        assert(fc_menu_effect(id,&n)==(int)(id-153));
        assert(n==effects[id-154].size);
    }
    assert(sounds==9);
    label(0x488c40,FC_MENU_CONNECTION,14,0);
    label(0x48c8c4,FC_GEOMETRY_TITLE,21,0);
    label(0x48c8f8,FC_GEOMETRY_CONSOLE,35,1);
    /* A failed second read revokes the previously accepted audio. */
    verification=FC_AUDIO_MISMATCH;
    assert(read_source("source.dat")==FC_AUDIO_MISMATCH && !fc_compiled_boot());
    n=0;
    assert(fc_menu_effect(162,&n)==-1 && !n);
    assert(fc_format_allowed(0x488c40,0) && fc_format_allowed(0x48c8f8,1));
    return 0;
}
