/* PC process startup helpers. Keep all data and service crossings in
 * the guest address space, including byte counts in a parent frame. */
#include "rewrite_envsvc_frame.h"

enum {
    ENV_ARGC=0x4cd664,ENV_ARGV=0x4cd668,ENV_VECTOR=0x4cd670,
    ENV_PROGRAM=0x4cd680,ENV_BLOCK=0x4cd69c,ENV_PATH=0x4cd728,
    ENV_ENCODING=0x4cd830,ENV_BYTES=0x4cd839,ENV_PAGE=0x4cd93c,
    ENV_LOCALE=0x4cd940,ENV_RANGES=0x4cd948,ENV_DEFAULT=0x4cd954,
    ENV_HOSTPAGE=0x4cd978,ENV_RAW=0x513fe4,
    ENV_MASK=0x497ac8,ENV_PROFILES=0x497ad0,ENV_CTYPE=0x497c5a,
    ENV_GET_NAME=0x5144b4,ENV_GET_OEM=0x51450c,ENV_GET_ACP=0x514510,
    ENV_GET_INFO=0x514514,ENV_CONVERT=0x514518,ENV_WIDE=0x51451c,
    ENV_NARROW=0x514520,ENV_DROP_WIDE=0x514524,ENV_DROP_NARROW=0x514528
};

void fc_guest_isleadbyte(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+4);
    ENV_CALL(sp,0x47d559,FC_ENTRY(fc_guest_matchbyte),g_eax,0,4);
    g_esp=sp+4;
}

void fc_guest_matchbyte(void) {
    uint32_t sp=g_esp;
    uint32_t ch=MEM32(sp+4)&255;
    g_ecx=fc_frame_low8(g_ecx,MEM8(sp+12));
    uint32_t bits=env_byte(ENV_BYTES+ch);
    fc_frame_test8(bits,g_ecx);
    if (env_byte_class(bits,0,g_ecx,0)) {
        g_eax=1;
    } else {
        g_ecx=MEM32(sp+8);
        g_eax=0;
        if (g_ecx) {
            g_edx=env_half(ENV_CTYPE+2*ch);
            g_eax=g_edx & g_ecx;
        }
        player_test(g_eax);
        g_eax=(g_eax!=0);
    }
    g_esp=sp+4;
}

static uint32_t env_scan(uint32_t start) {
    uint32_t p=start;
    while (env_byte(p++)) {}
    g_edi=p;
    g_ecx=p-start-1;
    g_eax=0;
    return p-start;
}

/* Count non-drive entries first. The CRT returns the result of releasing
 * the original block, with ECX pointing at the final NULL slot. */
void fc_guest_expandenv(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ecx;
    g_edx=env_word(ENV_BLOCK);
    uint32_t frame=env_save4(sp-4);
    g_esi=0;
    g_eax=fc_frame_low8(g_eax,env_byte(g_edx));
    while ((uint8_t)g_eax) {
        if ((uint8_t)g_eax!='=') ++g_esi;
        uint32_t bytes=env_scan(g_edx);
        g_eax=env_byte(g_edx+bytes);
        g_edx+=bytes;
    }
    fc_frame_test8(g_eax,g_eax);
    g_eax=4+4*g_esi;
    ENV_CALL(frame,0x47d5e8,FC_ENTRY(fc_guest_heaprequest),g_eax);
    g_esi=g_eax;
    player_test(g_esi);
    MEM32(sp-4)=g_esi;
    env_put(ENV_VECTOR,g_esi);
    if (!g_esi) ENV_CALL(frame,0x47d602,FC_ENTRY(fc_guest_fatalruntime),9);

    g_ebp=env_word(ENV_BLOCK);
    g_edx=fc_frame_low8(g_edx,env_byte(g_ebp));
    while ((uint8_t)g_edx) {
        g_ebx=env_scan(g_ebp);
        fc_frame_cmp8(g_edx,'=');
        if ((uint8_t)g_edx!='=') {
            ENV_CALL(frame,0x47d62c,FC_ENTRY(fc_guest_heaprequest),g_ebx);
            env_put(g_esi,g_eax);
            player_test(g_eax);
            if (!g_eax) ENV_CALL(frame,0x47d63c,FC_ENTRY(fc_guest_fatalruntime),9);

            /* A child may have changed the block. The third scan is
               authoritative for the copy, the previous one for walking. */
            g_edx=env_scan(g_ebp);
            g_eax=MEM32(sp-4);
            g_esi=g_ebp;
            g_edi=env_word(g_eax);
            uint32_t words=g_edx/4;
            env_copy(g_edi,g_esi,words,4);
            g_edi+=4*words;
            g_esi+=4*words;
            g_eax+=4;
            env_copy(g_edi,g_esi,g_edx&3,1);
            g_edi+=g_edx&3;
            g_ecx=0;
            g_esi=g_eax;
            MEM32(sp-4)=g_eax;
        }
        g_edx=fc_frame_low8(g_edx,env_byte(g_ebp+g_ebx));
        g_ebp+=g_ebx;
    }
    fc_frame_test8(g_edx,g_edx);
    g_eax=env_word(ENV_BLOCK);
    ENV_CALL(frame,0x47d680,FC_ENTRY(fc_guest_heaprelease),g_eax);
    env_put(ENV_BLOCK,0);
    env_put(g_esi,0);
    env_restore4(frame);
    g_ecx=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_buildargv(void) {
    uint32_t sp=g_esp,frame=sp-16;
    player_sub(sp,8);
    MEM32(sp-12)=g_esi;
    MEM32(sp-16)=g_edi;
    ENV_SERVICE(frame,0x47d6b1,ENV_GET_NAME,0,ENV_PATH,260);
    g_edi=env_word(ENV_RAW);
    env_put(ENV_PROGRAM,ENV_PATH);
    uint32_t first=env_byte(g_edi);
    fc_frame_cmp8(first,0);
    if (!first) g_edi=ENV_PATH;

    /* Sizing includes the trailing pointer. Allocate addresses first,
       then the argument bytes, in one contiguous block. */
    g_eax=sp-4;
    g_ecx=sp-8;
    ENV_CALL(frame,0x47d6e0,FC_ENTRY(fc_guest_parseargv),g_edi,0,0,g_ecx,g_eax);
    g_edx=MEM32(sp-4);
    g_eax=MEM32(sp-8);
    g_ecx=g_edx+4*g_eax;
    ENV_CALL(frame,0x47d6f4,FC_ENTRY(fc_guest_heaprequest),g_ecx);
    g_esi=g_eax;
    player_test(g_esi);
    if (!g_esi) ENV_CALL(frame,0x47d704,FC_ENTRY(fc_guest_fatalruntime),8);
    g_ecx=MEM32(sp-8);
    g_eax=sp-8;
    g_edx=g_esi+4*g_ecx;
    ENV_CALL(frame,0x47d720,FC_ENTRY(fc_guest_parseargv),g_edi,g_esi,g_edx,g_eax,sp-4);
    g_eax=MEM32(sp-8)-1;
    env_put(ENV_ARGV,g_esi);
    g_edi=MEM32(frame);
    env_put(ENV_ARGC,g_eax);
    g_esi=MEM32(frame+4);
    player_add(sp-8,8);
    g_esp=sp+4;
}

typedef struct {
    uint32_t frame,input,output,length,slot,quoted;
} EnvParse;

static void env_inc_count(uint32_t p) {
    env_put(p,env_word(p)+1);
}
static void env_arg_char(EnvParse *p,uint32_t ch) {
    if (p->output) env_put8(p->output++,ch);
    env_inc_count(p->length);
}
static void env_arg_slot(EnvParse *p,uint32_t stride) {
    if (p->slot) {
        env_put(p->slot,p->output);
        p->slot+=stride;
        MEM32(p->frame+24)=p->slot;
    }
}

/* The executable name does not use general slash escaping. In a quoted
   name the sizing pass counts a lead byte twice without advancing on
   the first count. Preserve both the extra byte and the early delimiter
   when a trail byte itself equals a quote. */
static void env_program_name(EnvParse *p) {
    if (env_byte(p->input)=='"') {
        uint32_t ch=env_byte(++p->input);
        while (ch && ch!='"') {
            if (env_byte(ENV_BYTES+ch)&4) {
                env_inc_count(p->length);
                if (p->output) env_put8(p->output++,env_byte(p->input++));
            }
            env_inc_count(p->length);
            if (p->output) env_put8(p->output++,env_byte(p->input));
            ch=env_byte(++p->input);
        }
        env_inc_count(p->length);
        if (p->output) env_put8(p->output++,0);
        if (env_byte(p->input)=='"') ++p->input;
    } else {
        for (;;) {
            env_inc_count(p->length);
            if (p->output) env_put8(p->output++,env_byte(p->input));
            uint32_t ch=env_byte(p->input++);
            MEM8(p->frame+36)=(uint8_t)ch;
            if (env_byte(ENV_BYTES+(MEM32(p->frame+36)&255))&4) {
                env_inc_count(p->length);
                if (p->output) env_put8(p->output++,env_byte(p->input));
                ++p->input;
            }
            if (!ch) {
                --p->input;
                break;
            }
            if (env_separator(ch)) {
                if (p->output) env_put8(p->output-1,0);
                break;
            }
        }
    }
    p->quoted=0;
    MEM32(p->frame+36)=0;
}

enum EnvPoint { NEXT_ARG, SKIP_SPACE, NEXT_CHARACTER, TOGGLE_QUOTE };
static void env_arguments(EnvParse p,enum EnvPoint point,uint32_t stride) {
    uint32_t ch,slashes=0,emit=0;
    switch (point) {
    case NEXT_ARG: break;
    case SKIP_SPACE: goto space;
    case NEXT_CHARACTER: goto character;
    case TOGGLE_QUOTE:
        slashes=g_ecx;
        emit=g_ebp;
        goto toggle;
    }
next:
    if (!env_byte(p.input)) goto end;
space:
    while (env_separator(env_byte(p.input))) ++p.input;
    if (!env_byte(p.input)) goto end;
    env_arg_slot(&p,stride);
    env_inc_count(MEM32(p.frame+32));
character:
    ch=env_byte(p.input);
    slashes=0;
    emit=1;
    while (ch=='\\') {
        ch=env_byte(++p.input);
        ++slashes;
    }
    if (env_byte(p.input)=='"') {
        int pair=!(slashes&1) && p.quoted && env_byte(p.input+1)=='"';
        EnvQuote quote=env_quoted_slashes(slashes,p.quoted,pair);
        emit=quote.copy;
        p.input+=quote.skip;
        if (quote.toggle) goto toggle;
        slashes=quote.slashes;
    }
    goto literal;
toggle:
    p.quoted=!MEM32(p.frame+36);
    MEM32(p.frame+36)=p.quoted;
    slashes/=2;
literal:
    while (slashes) {
        env_arg_char(&p,'\\');
        --slashes;
    }
    ch=env_byte(p.input);
    if (!ch || (!p.quoted && env_separator(ch))) {
        env_arg_char(&p,0);
        p.slot=MEM32(p.frame+24);
        stride=4;
        goto next;
    }
    if (emit) {
        if (env_byte(ENV_BYTES+ch)&4) {
            env_arg_char(&p,ch);
            ++p.input;
        }
        if (p.output) env_put8(p.output++,env_byte(p.input));
        env_inc_count(p.length);
    }
    ++p.input;
    goto character;
end:
    if (p.slot) env_put(p.slot,0);
    g_eax=MEM32(p.frame+32);
    g_edx=p.quoted;
    env_restore4(p.frame);
    g_ecx=env_word(g_eax);
    player_flags(FK_INC,g_ecx,1,0);
    env_put(g_eax,++g_ecx);
    g_esp=p.frame+20;
}
void fc_guest_parseargv(void) {
    uint32_t f=env_save4(g_esp);
    EnvParse p={f,MEM32(f+20),MEM32(f+28),MEM32(f+36),MEM32(f+24),0};
    env_put(p.length,0);
    env_put(MEM32(f+32),1);
    env_arg_slot(&p,4);
    env_program_name(&p);
    env_arguments(p,NEXT_ARG,4);
}
static void env_resume_argument(enum EnvPoint point) {
    EnvParse p={g_esp,g_eax,g_esi,g_edi,g_ebp,g_edx};
    env_arguments(p,point,g_ebx);
}
void fc_guest_resume_parseargv_0(void) { env_resume_argument(NEXT_ARG); }
void fc_guest_resume_parseargv_1(void) { env_resume_argument(SKIP_SPACE); }
void fc_guest_resume_parseargv_2(void) { env_resume_argument(NEXT_CHARACTER); }
void fc_guest_resume_parseargv_3(void) { env_resume_argument(TOGGLE_QUOTE); }

/* The block ends with an empty string. An entirely empty block consumes
   only its first zero. Do not query the host environment from native C. */
static uint32_t env_wide_chars(uint32_t p) {
    uint32_t end=p;
    if (env_half(end)) {
        do {
            do { end+=2; } while (env_half(end));
            end+=2;
        } while (env_half(end));
    }
    return ((end-p)>>1)+1;
}
static uint32_t env_narrow_bytes(uint32_t p) {
    uint32_t end=p;
    if (env_byte(end)) {
        do {
            do { ++end; } while (env_byte(end));
            ++end;
        } while (env_byte(end));
    }
    return end-p+1;
}

static void env_read_wide(uint32_t f) {
    g_eax=g_ebp=env_wide_chars(g_esi);
    player_flags(FK_INC,g_eax-1,1,0);
    ENV_SERVICE(f,0x47d9da,ENV_CONVERT,0,0,g_esi,g_ebp,0,0,0,0);
    g_edi=g_eax;
    player_test(g_edi);
    if (g_edi) {
        ENV_CALL(f,0x47d9e7,FC_ENTRY(fc_guest_heaprequest),g_edi);
        g_ebx=g_eax;
        player_test(g_ebx);
    }
    if (!g_edi || !g_ebx) {
        ENV_SERVICE(f,0x47da25,ENV_DROP_WIDE,g_esi);
        player_test(g_eax=0);
        return;
    }
    ENV_SERVICE(f,0x47da01,ENV_CONVERT,0,0,g_esi,g_ebp,g_ebx,g_edi,0,0);
    player_test(g_eax);
    if (!g_eax) {
        ENV_CALL(f,0x47da0c,FC_ENTRY(fc_guest_heaprelease),g_ebx);
        player_test(g_ebx=0);
    }
    ENV_SERVICE(f,0x47da17,ENV_DROP_WIDE,g_esi);
    g_eax=g_ebx;
}

static void env_read_narrow(uint32_t f) {
    g_eax=g_esi=env_narrow_bytes(g_ebx);
    g_ecx=fc_frame_low8(g_ecx,0);
    player_flags(FK_INC,g_eax-1,1,(g_ebx+g_eax-1)<g_ebx);
    ENV_CALL(f,0x47da61,FC_ENTRY(fc_guest_heaprequest),g_esi);
    g_ebp=g_eax;
    player_test(g_ebp);
    if (!g_ebp) {
        ENV_SERVICE(f,0x47da70,ENV_DROP_NARROW,g_ebx);
        player_test(g_eax=0);
        return;
    }
    g_eax=g_esi;
    g_esi=g_ebx;
    g_edi=g_ebp;
    uint32_t whole=g_eax&~3u;
    env_copy(g_edi,g_esi,whole/4,4);
    g_edi+=whole;
    g_esi+=whole;
    MEM32(f-4)=g_ebx;
    player_flags(FK_TEST,g_eax,3,0);
    env_copy(g_edi,g_esi,g_eax&3,1);
    g_edi+=g_eax&3;
    g_esi+=g_eax&3;
    g_ecx=0;
    ENV_SERVICE(f,0x47da92,ENV_DROP_NARROW,g_ebx);
    g_eax=g_ebp;
}

void fc_guest_readenv(void) {
    uint32_t f=env_save4(g_esp);
    g_eax=env_word(ENV_ENCODING);
    g_ebp=env_word(ENV_NARROW);
    g_esi=0;
    g_ebx=0;
    g_edi=env_word(ENV_WIDE);
    player_test(g_eax);
    if (!g_eax) {
        env_service(f,0x47d96d,0,g_edi,NULL,0);
        g_esi=g_eax;
        player_test(g_esi);
        if (g_esi) {
            g_eax=1;
        } else {
            env_service(f,0x47d97c,0,g_ebp,NULL,0);
            g_ebx=g_eax;
            if (!g_ebx) goto missing;
            g_eax=2;
        }
        env_put(ENV_ENCODING,g_eax);
    }
    if (g_eax==1) {
        if (!g_esi) {
            player_test(g_esi);
            env_service(f,0x47d99f,0,g_edi,NULL,0);
            g_esi=g_eax;
            if (!g_esi) goto missing;
        }
        env_read_wide(f);
    } else if (g_eax==2) {
        if (!g_ebx) {
            player_test(g_ebx);
            env_service(f,0x47da3b,0,g_ebp,NULL,0);
            g_ebx=g_eax;
            if (!g_ebx) goto missing;
        }
        env_read_narrow(f);
    } else {
missing:
        player_test(g_eax=0);
    }
    env_restore4(f);
    g_esp=f+20;
}

static void env_clear_bytes(void) {
    g_eax=g_ecx=0;
    g_edi=ENV_BYTES-1;
    for (unsigned i=0;i<64;i++,g_edi+=4) env_put(g_edi,0);
    env_put8(g_edi++,0);
}
static void env_zero_ranges(void) {
    env_put(ENV_RANGES,0);
    env_put(ENV_RANGES+4,0);
    env_put(ENV_RANGES+8,0);
}

/* A built-in record is the code page, three words of conversion ranges,
   then four byte-pair lists. Multiple groups can mark the same byte. */
static void env_configure_profile(uint32_t f,uint32_t index) {
    env_clear_bytes();
    g_ebx=index*48;
    g_ebp=ENV_PROFILES+16+g_ebx;
    for (g_edi=0;g_edi<4;g_edi++,g_ebp+=8) {
        g_esi=g_ebp;
        while (env_byte(g_esi)) {
            g_ecx=fc_frame_low8(g_ecx,env_byte(g_esi+1));
            if (!(uint8_t)g_ecx) break;
            g_ecx&=255;
            g_eax=env_byte(g_esi);
            if (g_eax<=g_ecx) g_edx=fc_frame_low8(g_edx,env_byte(ENV_MASK+g_edi));
            for (;g_eax<=g_ecx;++g_eax) {
                uint32_t p=ENV_BYTES+g_eax;
                env_put8(p,env_byte(p)|g_edx);
            }
            g_esi+=2;
        }
    }
    player_sub(g_edi,4);
    g_eax=MEM32(f+40);
    env_put(ENV_PAGE,g_eax);
    ENV_CALL(f,0x47dc84,FC_ENTRY(fc_guest_pagelocale),g_eax);
    g_ecx=env_word(ENV_PROFILES+4+g_ebx);
    g_edx=env_word(ENV_PROFILES+8+g_ebx);
    env_put(ENV_LOCALE,g_eax);
    env_put(ENV_RANGES,g_ecx);
    g_eax=env_word(ENV_PROFILES+12+g_ebx);
    env_put(ENV_RANGES+4,g_edx);
    env_put(ENV_RANGES+8,g_eax);
    ENV_CALL(f,0x47dcb9,FC_ENTRY(fc_guest_crtunlock),25);
}

static void env_configure_system(uint32_t f) {
    env_clear_bytes();
    if (MEM32(f+16)>1) {
        /* Only dynamic pair references are non-ESP operands. The
           buffer itself belongs to this stack frame. */
        if (MEM8(f+22)) {
            g_edx=f+23;
            do {
                g_ecx=fc_frame_low8(g_ecx,env_byte(g_edx));
                if (!(uint8_t)g_ecx) break;
                g_ecx&=255;
                for (g_eax=env_byte(g_edx-1);g_eax<=g_ecx;++g_eax) {
                    g_ebx=fc_frame_low8(g_ebx,env_byte(ENV_BYTES+g_eax)|4);
                    env_put8(ENV_BYTES+g_eax,g_ebx);
                }
                g_eax=fc_frame_low8(g_eax,env_byte(g_edx+1));
                g_edx+=2;
            } while ((uint8_t)g_eax);
        }
        for (g_eax=1;g_eax<255;++g_eax) {
            g_ebx=fc_frame_low8(g_ebx,env_byte(ENV_BYTES+g_eax)|8);
            env_put8(ENV_BYTES+g_eax,g_ebx);
        }
        player_sub(g_eax,255);
        env_put(ENV_PAGE,g_ebp);
        ENV_CALL(f,0x47dba2,FC_ENTRY(fc_guest_pagelocale),g_ebp);
        env_put(ENV_LOCALE,g_eax);
    } else {
        env_put(ENV_PAGE,0);
        env_put(ENV_LOCALE,0);
    }
    player_test(g_edx=0);
    env_zero_ranges();
    ENV_CALL(f,0x47dbd3,FC_ENTRY(fc_guest_crtunlock),25);
}
static void env_configure_single(uint32_t f) {
    env_call(f,0x47dbed,FC_ENTRY(fc_guest_resetpage),NULL,0);
    ENV_CALL(f,0x47dbf4,FC_ENTRY(fc_guest_crtunlock),25);
}

void fc_guest_setcodepage(void) {
    uint32_t sp=g_esp,f=env_save4(sp-20);
    uint32_t result=0;
    player_sub(sp,20);
    ENV_CALL(f,0x47dab9,FC_ENTRY(fc_guest_crtlock),25);
    g_eax=MEM32(sp+4);
    ENV_CALL(f,0x47dac6,FC_ENTRY(fc_guest_resolvepage),g_eax);
    g_ebp=g_eax;
    g_eax=env_word(ENV_PAGE);
    player_sub(g_ebp,g_eax);
    MEM32(sp+4)=g_ebp;
    if (g_ebp==g_eax) {
        ENV_CALL(f,0x47dadf,FC_ENTRY(fc_guest_crtunlock),25);
    } else {
        g_esi=0;
        if (!g_ebp) {
            player_sub(g_ebp,0);
            env_configure_single(f);
        } else {
            for (g_edx=0,g_eax=ENV_PROFILES;g_edx<5;++g_edx,g_eax+=48) {
                if (env_word(g_eax)==g_ebp) break;
            }
            if (g_edx<5) {
                env_configure_profile(f,g_edx);
            } else {
                player_sub(g_eax,ENV_PROFILES+240);
                g_ecx=sp-20;
                ENV_SERVICE(f,0x47db1b,ENV_GET_INFO,g_ebp,g_ecx);
                if (g_eax==1) {
                    env_configure_system(f);
                } else {
                    uint32_t implicit=env_word(ENV_DEFAULT);
                    player_sub(implicit,0);
                    if (implicit) env_configure_single(f);
                    else {
                        ENV_CALL(f,0x47dc08,FC_ENTRY(fc_guest_crtunlock),25);
                        result=UINT32_MAX;
                    }
                }
            }
        }
    }
    g_eax=result;
    env_restore4(f);
    player_add(sp-20,20);
    g_esp=sp+4;
}

void fc_guest_resolvepage(void) {
    g_eax=MEM32(g_esp+4);
    env_put(ENV_DEFAULT,0);
    if (g_eax==(uint32_t)-2 || g_eax==(uint32_t)-3) {
        int oem=g_eax==(uint32_t)-2;
        player_sub(g_eax,g_eax);
        env_put(ENV_DEFAULT,1);
        env_page_tail(oem?0x47dced:0x47dd02,oem?ENV_GET_OEM:ENV_GET_ACP);
        return;
    }
    player_sub(g_eax,(uint32_t)-4);
    if (g_eax==(uint32_t)-4) {
        g_eax=env_word(ENV_HOSTPAGE);
        env_put(ENV_DEFAULT,1);
    }
    g_esp+=4;
}

static void env_locale_return(unsigned selector) {
    g_eax=env_locale_result(selector);
    if (!g_eax) player_test(0);
    g_esp+=4;
}
/* Preserve the language slot in ECX for the four supported multibyte
   pages. Other pages inside this range select the neutral locale. */
static unsigned env_page_slot(uint32_t page) {
    switch (page) {
    case 932: return 0; /* Japanese */
    case 936: return 1; /* Simplified Chinese */
    case 949: return 2; /* Korean */
    case 950: return 3; /* Traditional Chinese */
    default:  return 4;
    }
}
void fc_guest_pagelocale(void) {
    uint32_t page=MEM32(g_esp+4),index=page-932;
    if (index>18) {
        env_locale_return(4);
        return;
    }
    player_test(0);
    g_ecx=env_page_slot(page);
    env_locale_return(g_ecx);
}
void fc_guest_resume_pagelocale_0(void) { env_locale_return(0); }
void fc_guest_resume_pagelocale_1(void) { env_locale_return(1); }
void fc_guest_resume_pagelocale_2(void) { env_locale_return(2); }
void fc_guest_resume_pagelocale_3(void) { env_locale_return(3); }
void fc_guest_resume_pagelocale_4(void) { env_locale_return(4); }

void fc_guest_resetpage(void) {
    MEM32(g_esp-4)=g_edi;
    env_clear_bytes();
    player_test(0);
    g_edi=MEM32(g_esp-4);
    env_put(ENV_PAGE,0);
    env_put(ENV_LOCALE,0);
    env_zero_ranges();
    g_esp+=4;
}

void fc_guest_initpage(void) {
    ENV_CALL(g_esp,0x47ddb2,FC_ENTRY(fc_guest_setcodepage),(uint32_t)-3);
    g_esp+=4;
}
