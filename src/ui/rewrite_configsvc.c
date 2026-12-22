/* PC configuration routines. All persistent I/O stays behind the
   existing guest services. The adapters preserve both status bytes and
   the live words that the original callers and callbacks can observe. */
#include "rewrite_configsvc_frame.h"
#include "key_import.h"
#if FC_KEY_IMPORT
#include <stdio.h>
#include "platform/runtime/rewrite_file_layout.h"
#endif

enum {
    CFG_PRODUCT=0x48743c, CFG_SETTINGS=0x487448, CFG_RECOVERY=0x4874b0,
    CFG_PLAYER_NAME=0x4874d0, CFG_PERSON=0x511de0, CFG_COLOR=0x511f78,
    CFG_RESOLUTION=0x511e58, CFG_FULLSCREEN=0x4a0060, CFG_DEBUG=0x511e50,
    CFG_SOFTWARE=0x511f90, CFG_PROCESSOR=0x48ce0e, CFG_BACKEND=0x499970,
    CFG_DRIVE=0x499758, CFG_SCRATCH=0x499760, CFG_INSTALL=0x499868, CFG_CACHE=0x499a74,
    CFG_ROOTS=0x487520, CFG_PRESETS=0x4a01b0, CFG_KEYS1=0x511c20, CFG_KEYS2=0x511ca0,
    CFG_KEYBOARD=0x48b2e8, CFG_JOYSTICK=0x48b498, CFG_DEVICES=0x48b488,
    CFG_UNKNOWN=0x48b540, CFG_BINDING=0x4a0410, CFG_CONTROLS=0x48b768
};

enum { CFG_IAT_CREATE=0x514424, CFG_IAT_CLOSE=0x514428, CFG_IAT_SET=0x514434,
       CFG_IAT_OPEN=0x514438, CFG_IAT_QUERY=0x51443c };

typedef struct {
    unsigned local,read,count;
    uint32_t offsets[4],open[4],action;
    uint32_t close[4][4];
} ConfigRegistry;

static int cfg_open_key(uint32_t top,uint32_t site,uint32_t parent,uint32_t name,uint32_t out) {
    CONFIG_IMPORT_CALL(top,site,0,parent,name,0,0,out);
    player_test(g_eax);
    return !g_eax;
}

static void cfg_query(uint32_t sp,uint32_t top,uint32_t handle,uint32_t site,int numeric) {
    /* The reserved word is a zero-valued local passed by address. For the
       generic getter the type and length are the caller's own argument words. */
    uint32_t data=MEM32(sp+(numeric?12:16));
    uint32_t type=numeric?sp-8:sp+12;
    uint32_t length=numeric?sp-12:sp+20;
    g_ecx=MEM32(sp+8);
    g_eax=sp-4;
    g_edx=MEM32(handle);
    CONFIG_IMPORT_CALL(top,site,CFG_IAT_QUERY,g_edx,g_ecx,g_eax,type,data,length);
}

static void cfg_set(uint32_t sp,uint32_t top,uint32_t handle,uint32_t site,int numeric) {
    g_eax=MEM32(sp+8);
    g_ecx=MEM32(handle);
    if (numeric) {
        g_edx=sp+12;
        CONFIG_IMPORT_CALL(top,site,CFG_IAT_SET,g_ecx,g_eax,0,4,g_edx,4);
    } else {
        g_edx=MEM32(sp+12);
        CONFIG_IMPORT_CALL(top,site,CFG_IAT_SET,g_ecx,g_eax,0,g_edx,MEM32(sp+16),MEM32(sp+20));
    }
}

static void cfg_close_keys(const ConfigRegistry *op,uint32_t sp,uint32_t top,unsigned opened) {
    if (!opened) return;
    if (opened==1) {
        g_eax=MEM32(sp-op->offsets[0]);
        CONFIG_IMPORT_CALL(top,op->close[0][0],CFG_IAT_CLOSE,g_eax);
        return;
    }
    /* Each failure continuation unwinds only the prefix it owns. The PC
       cycles the live argument register in the unrolled close sequence. */
    uint32_t *reg[]={&g_eax,&g_ecx,&g_edx};
    unsigned first=opened==2?1:op->read?0:2;
    for (unsigned j=0;j<opened;j++) {
        uint32_t h=MEM32(sp-op->offsets[opened-j-1]);
        *reg[(first+j)%3]=h;
        if (!j) g_esi=cfg_word(CFG_IAT_CLOSE);
        CONFIG_IMPORT_CALL(top,op->close[opened-1][j],0,h);
    }
}

static void cfg_registry(const ConfigRegistry *op) {
    uint32_t sp=g_esp,base=sp-op->local;
    int numeric=op->count==4,create=numeric && !op->read;
    uint32_t top=base-(create?12:8);
    uint32_t h0=sp-op->offsets[0],h1=sp-op->offsets[1],h2=sp-op->offsets[2];
    player_sub(sp,op->local);
    MEM32(base-4)=g_ebx;
    MEM32(base-8)=g_esi;
    if (create) MEM32(top)=g_edi;
    if (op->read) {
        MEM32(sp-4)=0;
        if (numeric) {
            MEM32(sp-12)=4;
            MEM32(sp-8)=4;
        }
    }
    unsigned opened=0;
    g_eax=h0;
    g_esi=cfg_word(CFG_IAT_OPEN);
    g_ebx=cfg_low8(g_ebx,1);
    if (!cfg_open_key(top,op->open[0],0x80000002u,0x4863ec,h0)) goto done;
    opened=1;
    g_edx=MEM32(h0);
    g_ecx=h1;
    if (!cfg_open_key(top,op->open[1],g_edx,0x4875ac,h1)) goto done;
    opened=2;
    g_edx=numeric?cfg_word(CFG_PRODUCT):MEM32(sp+4);
    g_eax=MEM32(h1);
    g_ecx=h2;
    if (!cfg_open_key(top,op->open[2],g_eax,g_edx,h2)) goto done;
    opened=3;
    if (numeric) {
        g_eax=sp-op->offsets[3];
        if (create) {
            g_edi=MEM32(sp+4);
            g_ecx=MEM32(h2);
            if (!cfg_open_key(top,op->open[3],g_ecx,g_edi,g_eax)) {
                /* RegCreateKeyExA writes the disposition over the caller's
                   original key argument. EDI still holds the key pointer. */
                g_edx=sp+4;
                g_ecx=MEM32(h2);
                g_eax=sp-op->offsets[3];
                CONFIG_IMPORT_CALL(top,0x408bfb,CFG_IAT_CREATE,
                                   g_ecx,g_edi,0,0,0,0xf003f,0,g_eax,g_edx);
                player_test(g_eax);
                if (g_eax) goto done;
            }
        } else {
            g_ecx=MEM32(sp+4);
            g_edx=MEM32(h2);
            if (!cfg_open_key(top,op->open[3],g_edx,g_ecx,g_eax)) goto done;
        }
        opened=4;
    }
    if (op->read) cfg_query(sp,top,sp-op->offsets[opened-1],op->action,numeric);
    else cfg_set(sp,top,sp-op->offsets[opened-1],op->action,numeric);
    player_test(g_eax);
    if (g_eax) {
        g_ebx&=0xffffff00u;
        cfg_test8(0);
    }
done:
    cfg_close_keys(op,sp,top,opened);
    g_eax=cfg_low8(g_eax,opened==op->count?g_ebx:0);
    if (create) g_edi=MEM32(top);
    g_esi=MEM32(base-8);
    g_ebx=MEM32(base-4);
    player_add(base,op->local);
    g_esp=sp+4;
}

void fc_guest_regsetdword(void) {
    static const ConfigRegistry op={16,0,4,{16,8,12,4},
        {0x408b51,0x408b73,0x408ba2,0x408bd8},0x408c3e,
        {{0x408b7e},{0x408bb3,0x408bba},{0x408c10,0x408c17,0x408c1e},
         {0x408c55,0x408c5c,0x408c63,0x408c6a}}};
    cfg_registry(&op);
}
void fc_guest_reggetdword(void) {
    static const ConfigRegistry op={28,1,4,{28,24,20,16},
        {0x408cd5,0x408cf6,0x408d24,0x408d59},0x408da0,
        {{0x408d01},{0x408d35,0x408d3c},{0x408d6a,0x408d71,0x408d78},
         {0x408db7,0x408dbe,0x408dc5,0x408dcc}}};
    cfg_registry(&op);
}
void fc_guest_reggetvalue(void) {
    static const ConfigRegistry op={16,1,3,{16,12,8},
        {0x409108,0x409129,0x409155},0x409195,
        {{0x409134},{0x409166,0x40916d},{0x4091ac,0x4091b3,0x4091ba}}};
    cfg_registry(&op);
}
void fc_guest_regsetvalue(void) {
    static const ConfigRegistry op={12,0,3,{12,8,4},
        {0x4091f0,0x409211,0x40923d},0x40927a,
        {{0x40921c},{0x40924e,0x409255},{0x409291,0x409298,0x40929f}}};
    cfg_registry(&op);
}

void fc_guest_recoveryset(void) {
    uint32_t sp=g_esp;
    CONFIG_CALL(sp,0x408b1c,FC_ENTRY(fc_guest_regsetdword),CFG_SETTINGS,CFG_RECOVERY,1);
    g_esp=sp+4;
}
void fc_guest_recoveryclear(void) {
    uint32_t sp=g_esp;
    CONFIG_CALL(sp,0x408c8c,FC_ENTRY(fc_guest_regsetdword),CFG_SETTINGS,CFG_RECOVERY,0);
    g_esp=sp+4;
}

void fc_guest_volumeload(void) {
    /* The three getters share a single word, initially the incoming ECX.
       A short successful query leaves its high bytes intact. */
    uint32_t sp=g_esp,scratch=sp-4;
    MEM32(scratch)=g_ecx;
    g_eax=scratch;
    CONFIG_CALL(scratch,0x408df0,FC_ENTRY(fc_guest_reggetdword),CFG_SETTINGS,0x4874f0,scratch);
    cfg_test8(g_eax);
    if ((uint8_t)g_eax) {
        g_edx=MEM32(sp+4);
        g_eax=cfg_low8(g_eax,MEM8(scratch));
        cfg_store8(g_edx,g_eax);
    } else {
        g_ecx=MEM32(sp+4);
        cfg_store8(g_ecx,63);
    }
    g_ecx=scratch;
    CONFIG_CALL(scratch,0x408e1e,FC_ENTRY(fc_guest_reggetdword),CFG_SETTINGS,0x487500,scratch);
    cfg_test8(g_eax);
    if ((uint8_t)g_eax) {
        g_eax=MEM32(sp+8);
        g_ecx=cfg_low8(g_ecx,MEM8(scratch));
        cfg_store8(g_eax,g_ecx);
    } else {
        g_edx=MEM32(sp+8);
        cfg_store8(g_edx,63);
    }
    g_edx=scratch;
    CONFIG_CALL(scratch,0x408e4c,FC_ENTRY(fc_guest_reggetdword),CFG_SETTINGS,0x487510,scratch);
    cfg_test8(g_eax);
    if ((uint8_t)g_eax) {
        g_ecx=MEM32(sp+12);
        g_edx=cfg_low8(g_edx,MEM8(scratch));
        cfg_store8(g_ecx,g_edx);
    } else {
        g_eax=MEM32(sp+12);
        cfg_store8(g_eax,63);
    }
    g_ecx=MEM32(scratch);
    g_esp=sp+4;
}
void fc_guest_volumesave(void) {
    uint32_t sp=g_esp;
    g_eax=cfg_mask(MEM32(sp+4),255);
    CONFIG_CALL(sp,0x408e84,FC_ENTRY(fc_guest_regsetdword),CFG_SETTINGS,0x4874f0,g_eax);
    g_ecx=cfg_mask(MEM32(sp+8),255);
    CONFIG_CALL(sp,0x408ea1,FC_ENTRY(fc_guest_regsetdword),CFG_SETTINGS,0x487500,g_ecx);
    g_edx=cfg_mask(MEM32(sp+12),255);
    CONFIG_CALL(sp,0x408ebe,FC_ENTRY(fc_guest_regsetdword),CFG_SETTINGS,0x487510,g_edx);
    g_esp=sp+4;
}

typedef struct { uint32_t name,load,save,offset; } ConfigPreference;
static const ConfigPreference config_preferences[]={
    {0x4874e0,0x408ee3,0x409032,24}, /* coloring */
    {0x487458,0x408f04,0x40904b,16}, /* resolution */
    {0x487468,0x408f27,0x409066,12}, /* fullscreen */
    {0x487488,0x408f46,0x409080, 8}, /* debug text */
    {0x487498,0x408f65,0x409099,20}, /* software rendering */
    {0x4874c0,0x408f84,0x4090b4, 4}  /* processor */
};
void fc_guest_prefsload(void) {
    uint32_t sp=g_esp,top=sp-28;
    player_sub(sp,24);
    MEM32(top)=g_esi;
    uint32_t *dest[]={&g_eax,&g_ecx,&g_edx};
    for (unsigned i=0;i<6;i++) {
        const ConfigPreference *field=&config_preferences[i];
        uint32_t address=sp-field->offset;
        *dest[i%3]=address;
        CONFIG_CALL(top,field->load,FC_ENTRY(fc_guest_reggetdword),CFG_SETTINGS,field->name,address);
        if (!i) g_esi=0;
        cfg_test8(g_eax);
        if (!(uint8_t)g_eax) MEM32(address)=i==1?4:0;
    }
    g_eax=cfg_word(CFG_PRODUCT);
    CONFIG_CALL(top,0x408fa8,FC_ENTRY(fc_guest_reggetvalue),g_eax,CFG_PLAYER_NAME,1,CFG_PERSON,16);
    if ((uint8_t)g_eax!=1) {
        /* Only the nine default bytes are replaced. */
        g_ecx=cfg_word(0x4875bc);
        g_edx=cfg_word(0x4875c0);
        g_eax=cfg_low8(g_eax,cfg_byte(0x4875c4));
        cfg_store(CFG_PERSON,g_ecx);
        cfg_store(CFG_PERSON+4,g_edx);
        cfg_store8(CFG_PERSON+8,g_eax);
    }
    g_edx=MEM32(sp-20)&255;
    g_ecx=cfg_low8(g_ecx,MEM8(sp-24));
    g_eax=MEM32(sp-16);
    cfg_store8(CFG_COLOR,g_ecx);
    g_ecx=cfg_low8(g_ecx,MEM8(sp-12));
    cfg_store(CFG_SOFTWARE,g_edx);
    g_edx=cfg_low8(g_edx,MEM8(sp-8));
    cfg_store(CFG_RESOLUTION,g_eax);
    g_eax=cfg_low8(g_eax,MEM8(sp-4));
    cfg_store8(CFG_FULLSCREEN,g_ecx);
    cfg_store8(CFG_DEBUG,g_edx);
    cfg_store8(CFG_PROCESSOR,g_eax);
    g_esi=MEM32(top);
    player_add(sp-24,24);
    g_esp=sp+4;
}
void fc_guest_prefssave(void) {
    uint32_t sp=g_esp;
    uint32_t *src[]={&g_eax,&g_ecx,&g_edx};
    const uint32_t addresses[]={CFG_COLOR,CFG_RESOLUTION,CFG_FULLSCREEN,
                                CFG_DEBUG,CFG_SOFTWARE,CFG_PROCESSOR};
    player_test(0);
    for (unsigned i=0;i<6;i++) {
        const ConfigPreference *field=&config_preferences[i];
        /* The PC reads the full software word on save but only loads
           its low byte from the corresponding query. */
        uint32_t value=(i==1 || i==4)?cfg_word(addresses[i]):cfg_byte(addresses[i]);
        *src[i%3]=value;
        CONFIG_CALL(sp,field->save,FC_ENTRY(fc_guest_regsetdword),CFG_SETTINGS,field->name,value);
    }
    g_eax=cfg_word(CFG_PRODUCT);
    CONFIG_CALL(sp,0x4090d0,FC_ENTRY(fc_guest_regsetvalue),g_eax,CFG_PLAYER_NAME,1,CFG_PERSON,16);
    g_esp=sp+4;
}

void fc_guest_backendname(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+4);
    g_edx=cfg_word(CFG_PRODUCT);
    g_ecx=cfg_word(0x487538+4*g_eax);
    CONFIG_CALL(sp,0x4092cf,FC_ENTRY(fc_guest_reggetvalue),g_edx,g_ecx,1,CFG_BACKEND,256);
    g_eax=cfg_mask((uint8_t)g_eax==1?UINT32_MAX:0,CFG_BACKEND);
    g_esp=sp+4;
}
void fc_guest_backenddevice(void) {
    uint32_t sp=g_esp;
    g_ecx=MEM32(sp+4);
    g_edx=cfg_word(0x487540+4*g_ecx);
    g_eax=cfg_word(CFG_PRODUCT);
    CONFIG_CALL(sp,0x40930b,FC_ENTRY(fc_guest_reggetvalue),g_eax,g_edx,4,sp+4,4);
    g_ecx=MEM32(sp+4);
    g_eax=cfg_mask((uint8_t)g_eax==1?UINT32_MAX:0,g_ecx);
    g_esp=sp+4;
}

void fc_guest_installinit(void) {
    uint32_t sp=g_esp;
    g_eax=cfg_word(0x487440);
    g_ecx=cfg_word(CFG_PRODUCT);
    CONFIG_CALL(sp,0x409349,FC_ENTRY(fc_guest_reggetvalue),g_ecx,g_eax,1,CFG_INSTALL,256);
    cfg_cmp8(g_eax,1);
    if ((uint8_t)g_eax!=1) {
        g_edx=(g_edx&0xffff0000u)|config_read(0x4875c8,2);
        g_eax=cfg_low8(g_eax,cfg_byte(0x4875ca));
        config_write(CFG_INSTALL,g_edx,2);
        cfg_store8(CFG_INSTALL+2,g_eax);
    }
    cfg_cdecl(sp,0x40936d,FC_ENTRY(fc_guest_mediarefresh),NULL,0);
    g_eax=cfg_low8(g_eax,1);
    g_esp=sp+4;
}
void fc_guest_installend(void) { g_esp+=4; }
void fc_guest_installdir(void) { g_eax=CFG_INSTALL; g_esp+=4; }
void fc_guest_mediarefresh(void) {
    uint32_t sp=g_esp;
    g_eax=cfg_word(0x487438);
    CONFIG_CALL(sp,0x4094cb,FC_ENTRY(fc_guest_findmediaroot),g_eax,CFG_DRIVE);
    cfg_store(CFG_CACHE,g_eax);
    g_esp=sp+4;
}

void fc_guest_datapath(void) {
    uint32_t sp=g_esp,top=sp-8;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    MEM32(top)=g_edi;
    g_edi=MEM32(sp+8);

    /* A null filename chooses a different format even for the installation
       root. Modes 1 and 2 are local. Later modes retry an uncached drive. */
    player_test(g_esi);
    if (!g_esi) {
        if (g_edi) {
            CONFIG_CALL(top,0x409475,FC_ENTRY(fc_guest_bufferformat),CFG_SCRATCH,0x4875d0,CFG_INSTALL,g_edi);
        } else {
            CONFIG_CALL(top,0x409494,FC_ENTRY(fc_guest_bufferformat),CFG_SCRATCH,0x4875cc,CFG_INSTALL);
        }
    } else {
        uint32_t base=CFG_INSTALL,suffix;
        if ((int32_t)g_esi>0) player_sub(g_esi,2);
        int local=g_esi<=2;
        if (local) {
            g_eax=cfg_word(CFG_ROOTS+4*g_esi);
            suffix=g_eax;
        } else {
            g_eax=cfg_word(CFG_CACHE);
            player_test(g_eax);
            if (!g_eax) {
                cfg_cdecl(top,g_edi?0x4093bd:0x409441,FC_ENTRY(fc_guest_mediarefresh),NULL,0);
                g_eax=cfg_word(CFG_CACHE);
                player_test(g_eax);
            }
            suffix=cfg_word(CFG_ROOTS+4*g_esi);
            if (g_eax) {
                base=CFG_DRIVE;
                g_ecx=suffix;
            } else g_edx=suffix;
        }
        if (g_edi) {
            CONFIG_CALL(top,0x4093f3,FC_ENTRY(fc_guest_bufferformat),CFG_SCRATCH,0x4875d8,base,suffix,g_edi);
        } else {
            CONFIG_CALL(top,local?0x409428:0x409475,FC_ENTRY(fc_guest_bufferformat),CFG_SCRATCH,0x4875d0,base,suffix);
        }
    }
    g_eax=CFG_SCRATCH;
    g_edi=MEM32(top);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

/* Both searches share the prefix and aligned word scan. A single-byte
   substring restores its own three saves before entering this path. */
static void cfg_prefix_hit(void) {
    g_eax=g_edx-1;
    g_ebx=MEM32(g_esp);
    g_esp+=8;
}

static void cfg_word_search(void) {
    const uint32_t bias=0x7efefeff,markers=0x81010100u;
    uint32_t top=g_esp;
    for (;;) {
        uint32_t value=cfg_word(g_edx);
        uint32_t match=value^g_ebx;
        g_ecx=((match+bias)^~match)&markers;
        g_edx+=4;
        if (g_ecx) {
            /* The detector admits a high-byte false positive. Check the
               original second load and stop at the earliest hit or NUL. */
            value=cfg_word(g_edx-4);
            for (unsigned lane=0;lane<4;lane++) {
                uint32_t ch=(value>>(lane*8))&255;
                if (ch==(uint8_t)g_ebx) {
                    cfg_cmp8(ch,g_ebx);
                    g_eax=g_edx-4+lane;
                    goto leave;
                }
                if (!ch) goto missing;
            }
        } else {
            uint32_t sum=value+bias;
            uint32_t zeros=(sum^~value)&markers;
            if ((zeros&0x01010100u) || (zeros && !(sum&0x80000000u))) break;
        }
    }
missing:
    player_test(g_eax=0);
leave:
    g_esi=MEM32(top);
    g_edi=MEM32(top+4);
    g_ebx=MEM32(top+8);
    g_esp=top+16;
}

static void cfg_prefix_search(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebx;
    g_ebx=g_eax;
    g_edx=MEM32(sp+4);
    while (g_edx&3) {
        g_ecx=cfg_low8(g_ecx,cfg_byte(g_edx));
        ++g_edx;
        if ((uint8_t)g_ecx==(uint8_t)g_ebx) {
            cfg_cmp8(g_ecx,g_ebx);
            g_esp=sp-4;
            cfg_prefix_hit();
            return;
        }
        if (!(uint8_t)g_ecx) {
            player_test(g_eax=0);
            g_ebx=MEM32(sp-4);
            g_esp=sp+4;
            return;
        }
    }
    g_ebx|=g_ebx<<8;
    g_ebx|=g_ebx<<16;
    MEM32(sp-8)=g_edi;
    MEM32(sp-12)=g_esi;
    g_esp=sp-12;
    cfg_word_search();
}
void fc_guest_findbyte(void) {
    g_eax=MEM8(g_esp+8);
    cfg_prefix_search();
}
void fc_guest_resume_findbyte_0(void) { cfg_prefix_hit(); }
void fc_guest_resume_findbyte_1(void) { cfg_prefix_search(); }
void fc_guest_resume_findbyte_2(void) { cfg_word_search(); }
void fc_guest_findtext(void) {
    uint32_t sp=g_esp;
    g_ecx=MEM32(sp+8);
    MEM32(sp-4)=g_edi;
    MEM32(sp-8)=g_ebx;
    MEM32(sp-12)=g_esi;
    uint32_t first=cfg_byte(g_ecx);
    g_edx=cfg_low8(g_edx,first);
    uint32_t start=MEM32(sp+4);
    if (!first) {
        cfg_test8(0);
        g_eax=start;
        goto leave;
    }
    uint32_t second=cfg_byte(g_ecx+1);
    g_edx=cfg_high8(g_edx,second);
    if (!second) {
        g_eax=first;
        g_esi=MEM32(sp-12);
        g_ebx=MEM32(sp-8);
        g_edi=MEM32(sp-4);
        cfg_prefix_search();
        return;
    }
    for (;;) {
        /* Reconsider the mismatching byte as a possible first byte. */
        uint32_t next=start;
        g_ecx=MEM32(sp+8);
        uint32_t ch=cfg_byte(next++);
        for (;;) {
            if (ch==first) {
                ch=cfg_byte(next++);
                if (ch==second) break;
            } else {
                if (!ch) {
                    player_test(g_eax=0);
                    goto leave;
                }
                ch=cfg_byte(next++);
            }
        }
        start=next-1;
        /* A later mismatch restarts at the second byte of this match.
           Match the original alternating needle/source load order. */
        for (;;) {
            uint32_t a=cfg_byte(g_ecx+2);
            if (!a) goto found;
            uint32_t b=cfg_byte(next);
            next+=2;
            if (a!=b) break;
            a=cfg_byte(g_ecx+3);
            if (!a) goto found;
            b=cfg_byte(next-1);
            g_ecx+=2;
            if (a!=b) break;
        }
    }
found:
    cfg_test8(0);
    g_eax=start-1;
leave:
    g_esi=MEM32(sp-12);
    g_ebx=MEM32(sp-8);
    g_edi=MEM32(sp-4);
    g_esp=sp+4;
}

/* Compare bytes exactly. The last source byte stays in DL even after a
   failed comparison. Keyboard and joystick names use separate tables. */
static int cfg_same_name(uint32_t text,uint32_t name) {
    for (;;) {
        uint32_t ch=cfg_byte(text++);
        g_edx=cfg_low8(g_edx,ch);
        if (ch!=cfg_byte(name++)) return 0;
        if (!ch) return 1;
    }
}

void fc_guest_bindingparse(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=UINT32_MAX;
    MEM32(sp-8)=g_ebx;
    g_ebx=MEM32(sp+4);
    MEM32(sp-12)=g_ebp;
    MEM32(sp-16)=g_esi;
    MEM32(sp-20)=g_edi;
    CONFIG_CALL(sp-20,0x417884,FC_ENTRY(fc_guest_findbyte),g_ebx,58);
    if (!g_eax) goto invalid;
    cfg_store8(g_eax,0);
    g_eax+=2;
    MEM32(sp+4)=g_eax;
    unsigned kind=0;
    while (kind<3 && !cfg_same_name(g_ebx,cfg_word(CFG_DEVICES+4*kind))) ++kind;
    if (kind==3) goto invalid;

    /* Device recognition is published before validating its code. The PC
       leaves this partial record intact on unsupported input. */
    g_edx=MEM32(sp+8);
    cfg_store(g_edx,kind);
    if (kind==2) goto invalid;
    g_eax=MEM32(sp+4);
    uint32_t table=kind?CFG_JOYSTICK:CFG_KEYBOARD;
    uint32_t end=kind?CFG_UNKNOWN:CFG_DEVICES;
    for (uint32_t p=table;p<end;p+=8) {
        uint32_t name=cfg_word(p);
        if (cfg_same_name(g_eax,name)) {
            player_test(0);
            uint32_t out=MEM32(sp+8),code=cfg_word(p+4);
            cfg_store(out+4,code);
            if (kind) g_eax=code;
            else { g_eax=out; g_edx=code; }
            g_eax=cfg_low8(g_eax,1);
            goto leave;
        }
    }
    if (kind) goto invalid;
    /* Unknown keyboard names use the signed initial byte, including NUL. */
    player_sub(end,end);
    int8_t initial=(int8_t)cfg_byte(g_eax);
    g_edx=MEM32(sp+8);
    g_eax=cfg_low8(g_eax,1);
    cfg_store(g_edx+4,(uint32_t)initial);
    goto leave;
invalid:
    g_eax&=0xffffff00u;
    cfg_test8(0);
leave:
    g_edi=MEM32(sp-20);
    g_esi=MEM32(sp-16);
    g_ebp=MEM32(sp-12);
    g_ebx=MEM32(sp-8);
    g_ecx=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_bindingtext(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    uint32_t kind=cfg_word(g_esi);
    if (kind>1) {
        player_flags(FK_DEC,kind,1,0);
        goto unknown;
    }
    g_edx=cfg_word(g_esi+4);
    uint32_t table=kind?CFG_JOYSTICK:CFG_KEYBOARD;
    uint32_t end=kind?CFG_UNKNOWN:CFG_DEVICES;
    g_ecx=0;
    for (uint32_t p=table;p<end;p+=8,++g_ecx) {
        uint32_t code=cfg_word(p+4);
        if (code==g_edx) {
            /* The first match is significant. Two keyboard rows encode Space. */
            player_sub(g_edx,code);
            uint32_t text=cfg_word(p);
            uint32_t device=cfg_word(CFG_DEVICES+4*kind);
            if (kind) { g_eax=text; g_ecx=device; }
            else { g_edx=text; g_eax=device; }
            CONFIG_CALL(sp-4,0x417a6c,FC_ENTRY(fc_guest_bufferformat),CFG_BINDING,0x48b760,device,text);
            goto formatted;
        }
    }
    if (kind) {
        player_sub(end+4,end+4);
        goto unknown;
    }
    if (g_edx>=48 && g_edx<=57) player_sub(g_edx,57);
    else {
        player_sub(g_edx,65);
        if ((int32_t)g_edx<65) goto unknown;
        player_sub(g_edx,90);
        if (g_edx>90) goto unknown;
    }
    g_eax=end+4;
    g_ecx=(uint32_t)(int8_t)cfg_byte(g_esi+4);
    g_edx=cfg_word(CFG_DEVICES);
    CONFIG_CALL(sp-4,0x417a6c,FC_ENTRY(fc_guest_bufferformat),CFG_BINDING,0x48b758,g_edx,g_ecx);
formatted:
    g_eax=CFG_BINDING;
    goto leave;
unknown:
    g_eax=cfg_word(CFG_UNKNOWN);
leave:
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

/* REPNE SCASB leaves EDI one byte past the NUL. The caller subsequently
   uses either this full count or the length with the terminator removed. */
static uint32_t cfg_text_bytes(uint32_t text) {
    g_edi=text;
    uint32_t count=0;
    do {
        ++count;
        if (!cfg_byte(g_edi++)) break;
    } while (count!=UINT32_MAX);
    return count;
}
static void cfg_copy(uint32_t count,unsigned width) {
    for (;count;--count) {
        uint32_t v=config_read(g_esi,width);
        config_write(g_edi,v,width);
        g_esi+=width;
        g_edi+=width;
    }
    g_ecx=0;
}

#if FC_KEY_IMPORT
fc_key_source fc_key_sources[2];

static int cfg_key_lookup(unsigned type,const char *name,uint32_t *code) {
    uint32_t first=type?CFG_JOYSTICK:CFG_KEYBOARD;
    uint32_t end=type?CFG_UNKNOWN:CFG_DEVICES;
    for (uint32_t p=first;p<end;p+=8) {
        if (!strcmp(name,(const char *)ADDR(cfg_word(p)))) {
            *code=cfg_word(p+4);
            return 1;
        }
    }
    return 0;
}

/* Use the game's case-resolved, read-only stream. Keep each complete set
   private until all rows pass, including the last row without a newline.
   Limit work on a corrupt file with no line breaks. */
static void cfg_import_keys(uint32_t line) {
    static const char *const names[]={
        "loaded","missing","empty","absent","incomplete","invalid","read-error"
    };
    unsigned reads=0;
    for (unsigned player=0;player<2;player++) {
        fc_key_set set={0};
        fc_key_source source=FC_KEYS_MISSING;
        if (g_ebp) {
            while (set.rows<FC_KEY_ROWS && reads<256) {
                ++reads;
                char *text=(char *)ADDR(line);
                memset(text,0xff,FC_KEY_CHUNK);
                CONFIG_CALL(line-16,player?0x417b27:0x417adf,FC_ENTRY(fc_guest_readline),line,FC_KEY_CHUNK,g_ebp);
                if (!g_eax) break;
                fc_key_chunk(&set,text,cfg_key_lookup);
            }
            source=fc_key_result(&set,player);
            if ((cfg_word(g_ebp+PC_STREAM_FLAGS)&FC_IO_ERROR) ||
                (reads==256 && set.rows<FC_KEY_ROWS)) source=FC_KEYS_READ_ERROR;
            if (player && fc_key_sources[0]==FC_KEYS_EMPTY) source=FC_KEYS_EMPTY;
        }
        fc_key_sources[player]=source;
        uint32_t dest=player?CFG_KEYS2:CFG_KEYS1;
        if (source==FC_KEYS_LOADED) {
            for (unsigned i=0;i<FC_KEY_ROWS;i++) {
                cfg_store(dest+8*i,set.keys[i].type);
                cfg_store(dest+8*i+4,set.keys[i].code);
            }
        } else {
            /* Leave player two and joystick presets as on the PC. Only
               the preview's P1 keyboard preset uses the arrow layout. */
            uint32_t preset=cfg_word(CFG_PRESETS+4*player);
            uint32_t base=(player?0x48b120:0x48afb8)+120*preset;
            for (unsigned i=0;i<30;i++) cfg_store(dest+4*i,cfg_word(base+4*i));
            if (!player && !preset)
                for (unsigned i=0;i<FC_KEY_ROWS;i++) cfg_store(dest+8*i+4,fc_preview_keys[i]);
        }
    }
    if (!g_ebp) fprintf(stderr,"keyboard defaults=preview reason=no-controls-file\n");
    fprintf(stderr,"keyboard import p1=%s p2=%s\n",names[fc_key_sources[0]],names[fc_key_sources[1]]);
}
#else
static int cfg_load_player(uint32_t line,unsigned second) {
    uint32_t top=line-16;
    g_esi=second?CFG_KEYS2:CFG_KEYS1;
    uint32_t end=g_esi+14*8;
    do {
        if (second) g_edx=line;
        else g_eax=line;
        CONFIG_CALL(top,second?0x417b27:0x417adf,FC_ENTRY(fc_guest_readline),line,80,g_ebp);
        if (!g_eax) return 0;
        uint32_t bytes=cfg_text_bytes(line);
        player_flags(FK_DEC,bytes,1,0);
        g_ecx=bytes-1;
        /* The original removes the last byte even without a newline. A
           leading NUL addresses the top saved EBX byte in guest memory. */
        MEM8(line+g_ecx-1)=0;
        if (second) g_eax=line;
        else { g_eax=0; g_ecx=line; }
        CONFIG_CALL(top,second?0x417b4b:0x417b03,FC_ENTRY(fc_guest_bindingparse),line,g_esi);
        if (!(uint8_t)g_eax) return 0;
        g_esi+=8;
        player_sub(g_esi,end);
    } while (g_esi<end);
    return 1;
}

static void cfg_default_keys(void) {
    /* Disk records cover fourteen pairs. Fallback replaces fifteen pairs
       for each player, including the final reserved entry. */
    uint32_t first=cfg_word(CFG_PRESETS);
    g_eax=3*cfg_word(CFG_PRESETS+4);
    g_edx=5*g_eax;
    g_edi=CFG_KEYS1;
    g_esi=0x48afb8+120*first;
    cfg_copy(30,4);
    g_edi=CFG_KEYS2;
    g_esi=0x48b120+8*g_edx;
    cfg_copy(30,4);
}
#endif

void fc_guest_bindingsload(void) {
    uint32_t sp=g_esp,line=sp-256,top=line-16;
    MEM32(line-4)=g_ebx;
    MEM32(line-8)=g_ebp;
    MEM32(line-12)=g_esi;
    MEM32(line-16)=g_edi;
    player_test(g_ebx=0);
    CONFIG_CALL(top,0x417ab2,FC_ENTRY(fc_guest_datapath),0,CFG_CONTROLS);
    CONFIG_CALL(top,0x417ac0,FC_ENTRY(fc_guest_streamopen),g_eax,0x486794);
    g_ebp=g_eax;
    player_sub(g_ebp,g_ebx);
#if FC_KEY_IMPORT
    cfg_import_keys(line);
#else
    if (!g_ebp || !cfg_load_player(line,0) || !cfg_load_player(line,1)) cfg_default_keys();
#endif
    player_sub(g_ebp,g_ebx);
    if (g_ebp) CONFIG_CALL(top,0x417ba5,FC_ENTRY(fc_guest_streamclose),g_ebp);
    g_edi=MEM32(line-16);
    g_esi=MEM32(line-12);
    g_ebp=MEM32(line-8);
    g_ebx=MEM32(line-4);
    player_add(line,256);
    g_esp=sp+4;
}

static int cfg_save_player(uint32_t line,unsigned second) {
    uint32_t top=line-16;
    g_ebp=second?CFG_KEYS2:CFG_KEYS1;
    uint32_t end=g_ebp+14*8;
    do {
        CONFIG_CALL(top,second?0x417c5d:0x417bf7,FC_ENTRY(fc_guest_bindingtext),g_ebp);
        uint32_t count=cfg_text_bytes(g_eax);
        g_esi=g_edi-count;
        g_edx=line;
        g_edi=line;
        cfg_copy(count/4,4);
        cfg_copy(count%4,1);
        /* The second scan uses the actual local copy. Its terminator is
           replaced by a single newline, counted in the one-item write. */
        g_eax=0;
        uint32_t n=cfg_text_bytes(line);
        MEM8(line+n-1)=10;
        player_flags(FK_INC,n-1,1,0);
        g_ecx=line;
        CONFIG_CALL(top,second?0x417ca5:0x417c3f,FC_ENTRY(fc_guest_streamwrite),line,n,1,g_ebx);
        player_sub(g_eax,1);
        if (g_eax!=1) return 0;
        g_ebp+=8;
        player_sub(g_ebp,end);
    } while (g_ebp<end);
    return 1;
}

void fc_guest_bindingssave(void) {
    uint32_t sp=g_esp,line=sp-256;
    player_sub(sp,256);
    MEM32(line-4)=g_ebx;
    CONFIG_CALL(line-4,0x417bce,FC_ENTRY(fc_guest_datapath),0,CFG_CONTROLS);
    CONFIG_CALL(line-4,0x417bdc,FC_ENTRY(fc_guest_streamopen),g_eax,0x48b778);
    g_ebx=g_eax;
    player_test(g_ebx);
    if (g_ebx) {
        MEM32(line-8)=g_edi;
        MEM32(line-12)=g_esi;
        MEM32(line-16)=g_ebp;
        if (cfg_save_player(line,0)) cfg_save_player(line,1);
        CONFIG_CALL(line-16,0x417cbe,FC_ENTRY(fc_guest_streamclose),g_ebx);
        g_ebp=MEM32(line-16);
        g_esi=MEM32(line-12);
        g_edi=MEM32(line-8);
    }
    g_ebx=MEM32(line-4);
    player_add(line,256);
    g_esp=sp+4;
}

void fc_guest_settingsinit(void) {
    const uint32_t options=0x511e00;
    uint32_t sp=g_esp;
    /* This is a packed guest structure. The byte and unaligned word stores
       intentionally leave holes, including the optional channel levels. */
    cfg_store(options+7,0);
    cfg_store8(options+3,1);
    cfg_store8(options,1);
    cfg_store8(options+21,1);
    cfg_store8(options+20,1);
    cfg_store(0x511f50,1);
    cfg_store8(options+19,1);
    config_write(options+11,0,2);
    cfg_store(options+13,0);
    cfg_store8(options+26,32);
    cfg_store8(options+27,32);
    g_ecx=MEM8(sp+4);
    g_eax=0;
    config_write(options+17,0,2);
    g_edx=16;
    cfg_cmp8(g_ecx,0);
    for (unsigned j=1;j<=6;j++) if (j!=3) cfg_store8(options+j,0);
    cfg_store8(options+36,0);
    cfg_store8(options+22,0);
    cfg_store8(options+24,16);
    cfg_store8(options+23,0);
    cfg_store8(options+25,16);
    cfg_store(0x499aa8,0);
    if (g_ecx) {
        CONFIG_CALL(sp,0x409ac7,FC_ENTRY(fc_guest_volumeload),options+37,options+38,options+39);
        g_eax=cfg_byte(options+37);
        CONFIG_CALL(sp,0x409ad7,FC_ENTRY(fc_guest_effectslevel),g_eax);
        g_ecx=cfg_byte(options+38);
        CONFIG_CALL(sp,0x409ae8,FC_ENTRY(fc_guest_musicmaster),g_ecx);
        g_edx=cfg_byte(options+39);
        CONFIG_CALL(sp,0x409af9,FC_ENTRY(fc_guest_speechlevel),g_edx);
        g_eax=cfg_low8(g_eax,cfg_byte(CFG_COLOR));
        cfg_store8(options+40,g_eax);
    }
    g_esp=sp+4;
}

void fc_guest_resolutionpick(void) {
    uint32_t sp=g_esp;
    g_edx=cfg_word(CFG_RESOLUTION);
    MEM32(sp-4)=g_ebx;
    g_eax=g_edx;
    g_ecx=0x48708c+20*g_eax;
    /* Exactly one denotes availability. Search higher modes first, then
       restart at the original mode and walk back to slot zero. */
    uint32_t available=cfg_byte(g_ecx);
    while (available!=1 && (int32_t)g_ecx<0x487154) {
        available=cfg_byte(g_ecx+20);
        g_ecx+=20;
        ++g_eax;
    }
    cfg_cmp8(available,1);
    if (available!=1) {
        g_eax=g_edx;
        g_ecx=0x48708c+20*g_eax;
        g_edx=cfg_low8(g_edx,cfg_byte(g_ecx));
        cfg_cmp8(g_edx,1);
        while ((uint8_t)g_edx!=1) {
            if ((int32_t)g_eax<=0) {
                player_test(g_eax=0);
                break;
            }
            g_edx=cfg_low8(g_edx,cfg_byte(g_ecx-20));
            g_ecx-=20;
            --g_eax;
            cfg_cmp8(g_edx,1);
        }
    }
    cfg_store(CFG_RESOLUTION,g_eax);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_missionpath(void) {
    uint32_t sp=g_esp,top=sp-12;
    MEM32(sp-4)=g_ebx;
    g_ebx=MEM32(sp+4);
    MEM32(sp-8)=g_esi;
    MEM32(top)=g_edi;
    for (unsigned media=0;media<2;media++) {
        CONFIG_CALL(top,media?0x40adab:0x40ad8a,FC_ENTRY(fc_guest_datapath),media?3:1,g_ebx);
        g_edi=g_eax;
        CONFIG_CALL(top,media?0x40adbb:0x40ad9a,FC_ENTRY(fc_guest_streamopen),g_edi,0x4867d4);
        g_esi=g_eax;
        player_test(g_esi);
        if (g_esi) break;
    }
    if (!g_esi) {
        g_eax=cfg_word(0x4a0054);
        CONFIG_IMPORT_CALL(top,0x40addb,0x51464c,g_eax,0x488c64,0x488c78,16);
        g_edi=0;
        player_test(g_esi);
    }
    if (g_esi) CONFIG_CALL(top,0x40ade8,FC_ENTRY(fc_guest_streamclose),g_esi);
    g_eax=g_edi;
    g_edi=MEM32(top);
    g_esi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}
