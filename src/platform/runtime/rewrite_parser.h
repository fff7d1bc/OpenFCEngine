/* PC startup and HUD formatter. Both public wrappers check the exact
 * address, bytes and terminator with fc_format_allowed before entering.
 * The only console format is a literal. All conversions target memory. */
#ifndef FC_REWRITE_PARSER_H
#define FC_REWRITE_PARSER_H

#include "recomp_funcs.h"

/* Retain the buffered device writer. Preserve the address of the byte on
 * the guest stack, which is also passed down to the unbuffered write. */
static int fc_parser_overflow(uint32_t stream,uint8_t byte) {
    const uint32_t sp=g_esp,caller=g_cur_func;
    g_esp=sp-0x278;
    MEM32(g_esp)=RECOMP_RETADDR;
    MEM32(g_esp+4)=byte;
    MEM32(g_esp+8)=stream;
    g_eax=byte;
    g_ecx=g_edx=stream;
    g_flag_k=FK_DEC;
    g_flag_a=MEM32(stream+4)+1;
    g_flag_b=1;
    g_flag_cf=0;
    FC_ENTRY(fc_guest_streamput)();
    g_cur_func=caller;
    g_esp=sp;
    return g_eax!=UINT32_MAX;
}

static int fc_parser_byte(uint32_t stream,uint8_t byte) {
    uint32_t left=MEM32(stream+4)-1;
    MEM32(stream+4)=left;
    if (left>>31) return fc_parser_overflow(stream,byte);
    MEM8(MEM32(stream))=byte;
    g_ecx=stream;
    g_edx=MEM32(stream)+1;
    MEM32(stream)=g_edx;
    return 1;
}

/* Several PC routines reuse unwritten stack fields. In particular the
 * axis-only tile crossing test can inherit the HUD formatter's state
 * at sp-0x228 as a comparison threshold on its next call.
 * Keep the formatter's saved registers, field state and last writer frame
 * in guest memory. Only touch bytes the corresponding operation wrote. */
static void fc_parser_field(uint32_t sp,uint32_t source,uint32_t n,
                            unsigned flags,unsigned width,unsigned sign) {
    const uint32_t stream=MEM32(sp+4);
    MEM32(sp-0x218)=0;
    MEM32(sp-0x220)=7;
    MEM32(sp-0x228)=0;
    MEM32(sp-0x230)=0;
    MEM32(sp-0x234)=width;
    MEM32(sp-0x238)=sign;
    MEM32(sp-0x244)=(flags&0x40)?0u-n:UINT32_MAX;
    MEM32(sp-0x248)=source;
    MEM32(sp-0x24c)=flags;

    MEM32(sp-0x260)=sp-0x240;
    MEM32(sp-0x264)=stream;
    MEM32(sp-0x268)=n;
    MEM32(sp-0x26c)=source;
    MEM32(sp-0x270)=RECOMP_RETADDR;
    MEM32(sp-0x274)=flags;
    MEM32(sp-0x278)=n;
    MEM32(sp-0x27c)=stream;
    MEM32(sp-0x280)=width-n-sign;
}

/* The only device format has literal bytes. The buffer formats never fill
 * their synthetic FILE within the size of the PC address space. */
static int fc_parser_literal(uint32_t sp,uint32_t stream,uint8_t ch,uint32_t next) {
    MEM32(sp-0x220)=0;
    MEM32(sp-0x230)=0;
    MEM32(sp-0x260)=sp-0x240;
    MEM32(sp-0x264)=stream;
    MEM32(sp-0x268)=ch;
    MEM32(sp-0x26c)=RECOMP_RETADDR;
    if ((int32_t)(MEM32(stream+4)-1)>=0) return fc_parser_byte(stream,ch);

    /* A device refill saves the four live parser registers too. */
    g_ebx=(g_ebx&~255u)|ch;
    g_ebp=0;
    g_esi=MEM32(sp-0x234);
    g_edi=next;
    return fc_parser_byte(stream,ch);
}

static void fc_crt_format(void) {
    const uint32_t sp=g_esp,stream=MEM32(sp+4),count_slot=sp-0x240;
    uint32_t fmt=MEM32(sp+8),args=MEM32(sp+12),count=0;
    MEM32(sp-0x250)=g_ebx;
    MEM32(sp-0x254)=g_ebp;
    MEM32(sp-0x258)=g_esi;
    MEM32(sp-0x25c)=g_edi;
    for (;;) {
        uint8_t ch=MEM8(fmt++);
        MEM8(sp-0x21c)=ch;
        if (!ch) break;
        if (count==UINT32_MAX) {
            /* The old loop consumed one more format byte on write failure. */
            g_ecx=g_edx=0;
            break;
        }
        if (ch!='%') {
            if (fc_parser_literal(sp,stream,ch,fmt)) ++count;
            else { count=UINT32_MAX; g_ecx=count_slot; }
            continue;
        }

        unsigned width=0,flags=0,sign=0;
        if (MEM8(fmt)=='0') {
            ++fmt;
            width=MEM8(fmt++)-'0';
            if (width!=2 && width!=3) { count=UINT32_MAX; break; }
            flags|=8;
        }
        if (MEM8(fmt)=='l') { ++fmt; flags|=16; }
        ch=MEM8(fmt++);
        uint32_t value=MEM32(args);
        args+=4;

        uint32_t source=value,n=0;
        if (ch=='s') {
            if (!source) source=MEM32(0x495688);
            /* Measure first so overlapping input keeps its original length. */
            while (n<0x7fffffffu && MEM8(source+n)) ++n;
        } else if (ch=='c') {
            source=sp-0x200;
            MEM8(source)=(uint8_t)value;
            n=1;
        } else if (ch=='d') {
            sign=value>>31;
            flags|=0x40|(sign<<8);
            MEM32(sp-0x204)=0;
            MEM32(sp-0x22c)=10;
            if (sign) MEM8(sp-0x23a)='-';
            /* Keep just the magnitude in the parser's digit buffer. The
             * sign and leading zeroes are separate writes in the PC CRT. */
            uint32_t v=sign?0u-value:value;
            source=sp;
            do {
                --source;
                MEM8(source)=(uint8_t)('0'+v%10u);
                v/=10u;
            } while (v);
            n=sp-source;
        } else { count=UINT32_MAX; break; }

        fc_parser_field(sp,source,n,flags,width,sign);
        if (sign) { fc_parser_byte(stream,'-'); ++count; }
        for (unsigned j=n+sign;j<width;++j) { fc_parser_byte(stream,'0'); ++count; }
        /* Empty strings leave the address of the count in both registers. */
        g_ecx=g_edx=count_slot;
        for (uint32_t i=0;i<n;++i) {
            uint8_t byte=MEM8(source+i);
            if (!fc_parser_byte(stream,byte)) { count=UINT32_MAX; break; }
            ++count;
            g_ecx=0;
            if (i==n-1) {
                MEM32(sp-0x284)=count_slot;
                MEM32(sp-0x288)=stream;
                MEM32(sp-0x28c)=(uint32_t)(int8_t)byte;
                MEM32(sp-0x290)=RECOMP_RETADDR;
            }
        }
    }

    MEM32(sp+8)=fmt;
    MEM32(sp+12)=args;
    MEM32(count_slot)=count;
    g_ebx=MEM32(sp-0x250);
    g_ebp=MEM32(sp-0x254);
    g_esi=MEM32(sp-0x258);
    g_edi=MEM32(sp-0x25c);
    g_eax=count;
    g_flag_k=FK_ADD;
    g_flag_a=sp-0x24c;
    g_flag_b=0x24c;
    g_flag_cf=(sp<0x24c);
    g_esp=sp+4;
}
#endif
