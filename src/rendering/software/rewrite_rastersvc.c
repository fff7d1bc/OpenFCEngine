/* Primary software scan converters. Setup has already selected a palette,
   texture and output format. Each incoming label starts with the original
   guest stack and live registers at that point. */
#include "rewrite_rastersvc_frame.h"
#include "rewrite_raster_layout.h"

enum {
    RASTER_CLIP=0x48c980, RASTER_LEFT=0x48c9b0, RASTER_RIGHT=0x48cc80,
    RASTER_BASE=0x511dc4, RASTER_PITCH=0x511f98, RASTER_ROW_Y=0x48ccb4,
    RASTER_GRADIENT=0x48ccb8, RASTER_SPAN_LIGHT=0x48ccd0, RASTER_ROW_LIGHT=0x48cce0,
    RASTER_MULTIPLY=0x48da20
};
typedef enum {
    RASTER_BEGIN,RASTER_ROW,RASTER_SPAN,RASTER_READ_TEXEL,RASTER_MIX,
    RASTER_NEXT_PIXEL,RASTER_CLOSE_ROW,RASTER_FINISH,RASTER_LEFT_DONE,
    RASTER_RIGHT_TEST,RASTER_PACK_COLOR,RASTER_GREEN_GAIN
} RasterPoint;

/* Addresses here are guest data locations and observable discard/return
   identities. No instruction stream or trampoline is created. */
typedef struct {
    unsigned mode;
    uint32_t uv_step,texture,low,high,shade_step,bank_step,lut[3];
    uint32_t discard[10],right_return,normal_return;
} RasterStyle;

static inline int raster_textured(const RasterStyle *s) { return s->mode>=3; }
static inline int raster_rgb(const RasterStyle *s) { return s->mode<=1||s->mode>=12; }
static inline int raster_shaded(const RasterStyle *s) { return s->mode>=8&&s->mode<=11; }

static void raster_gradients(const RasterStyle *s) {
    if (s->mode==14) return;
    if (!raster_textured(s)) {
        uint32_t green=raster_word(RASTER_GRADIENT+16);
        uint32_t blue=raster_word(RASTER_GRADIENT+20);
        g_ebp=raster_word(RASTER_GRADIENT+12)<<16;
        raster_put(s->shade_step,fc_raster_pair(blue,green));
        raster_put(s->bank_step,g_ebp);
        return;
    }
    uint32_t du=raster_word(RASTER_GRADIENT);
    uint32_t dv=raster_word(RASTER_GRADIENT+4);
    uint32_t uv_step=fc_raster_uv(du,dv);
    if (raster_rgb(s)) {
        uint32_t red=raster_word(RASTER_GRADIENT+12);
        raster_put(s->uv_step,uv_step);
        uint32_t green=raster_word(RASTER_GRADIENT+16);
        uint32_t blue=raster_word(RASTER_GRADIENT+20);
        raster_put(s->shade_step,fc_raster_pair(red,green));
        raster_put(s->bank_step,blue<<16);
    } else if (raster_shaded(s)) {
        uint32_t delta=raster_word(RASTER_GRADIENT+8);
        raster_put(s->uv_step,uv_step);
        uint32_t bank=s->mode<10?raster_word(RASTER_GRADIENT+8):delta;
        raster_put(s->shade_step,delta<<22);
        raster_store(s->bank_step,bank>>10,1);
    } else raster_put(s->uv_step,uv_step);
}

static void raster_copy_rgb(uint32_t src,uint32_t dst) {
    uint32_t red=raster_word(src);
    g_ecx=raster_word(src+4);
    raster_put(dst,red);
    g_eax=raster_word(src+8);
    raster_put(dst+4,g_ecx);
    raster_put(dst+8,g_eax);
}
static void raster_left_attributes(const RasterStyle *s) {
    if (raster_textured(s)) {
        g_esi=raster_word(g_ebx+FC_EDGE_U);
        g_ebp=raster_word(g_ebx+FC_EDGE_V);
    }
    if (raster_shaded(s)) {
        g_eax=raster_word(g_ebx+FC_EDGE_LEVEL);
        raster_put(RASTER_ROW_LIGHT,g_eax);
    } else if (raster_rgb(s)) raster_copy_rgb(g_ebx+FC_EDGE_RED,RASTER_ROW_LIGHT+4);
}
static void raster_advance_attributes(const RasterStyle *s) {
    if (raster_textured(s)) {
        g_ebp=raster_pop();
        g_esi=raster_pop();
        g_esi+=raster_word(g_ebx+FC_EDGE_DU);
        g_ecx=raster_word(g_ebx+FC_EDGE_DV);
        g_ebp+=g_ecx;
    }
    if (raster_shaded(s)) {
        uint32_t delta=raster_word(g_ebx+FC_EDGE_DLEVEL);
        g_ecx=raster_word(RASTER_ROW_LIGHT)+delta;
        raster_put(RASTER_ROW_LIGHT,g_ecx);
    } else if (raster_rgb(s)) {
        uint32_t delta=raster_word(g_ebx+FC_EDGE_DRED);
        for (unsigned i=0;i<3;i++) {
            uint32_t target=RASTER_ROW_LIGHT+4+i*4;
            g_ecx=raster_word(target)+delta;
            if (i<2) delta=raster_word(g_ebx+FC_EDGE_DGREEN+i*4);
            raster_put(target,g_ecx);
        }
    }
}

static void raster_interpolate(const RasterStyle *s,int horizontal) {
    uint32_t gradient=horizontal?RASTER_GRADIENT:g_ebx+FC_EDGE_DU;
    if (raster_textured(s)) raster_interpolate_uv(gradient,!horizontal);
    unsigned first=raster_shaded(s)?0:1;
    unsigned end=raster_rgb(s)?4:1;
    for (unsigned k=first;k<end;k++) {
        raster_scale_lane(gradient+8+4*k);
        uint32_t initial=raster_word((horizontal?RASTER_ROW_LIGHT:g_ebx+FC_EDGE_LEVEL)+4*k);
        uint32_t adjustment=raster_slot(g_esp);
        raster_put((horizontal?RASTER_SPAN_LIGHT:RASTER_ROW_LIGHT)+4*k,initial+adjustment);
    }
}
static void raster_replace_right(const RasterStyle *s,unsigned site) {
    raster_edge_start(g_edx+FC_RIGHT_BYTES+FC_EDGE_X);
    raster_swap(2);
    raster_discard(s->discard[site]);
}
static int raster_crop_top(const RasterStyle *s,uint32_t skip) {
    /* The two edge streams have separate segment limits. Crossing one
       segment leaves its stored count unchanged and starts at the next X. */
    g_eax=g_esi=skip;
    uint32_t count=raster_word(g_edx);
    if ((int32_t)count<=(int32_t)skip) {
        g_eax-=raster_word(g_edx);
        raster_replace_right(s,0);
        g_edx+=FC_RIGHT_BYTES;
        count=raster_word(g_edx);
    }
    g_ecx=count-g_eax;
    if ((int32_t)count<=(int32_t)g_eax) {
        raster_compare(count,g_eax);
        return 0;
    }
    raster_put(g_edx,g_ecx);
    raster_push(g_eax);
    raster_load_int(g_esp,raster_slot(g_esp));
    g_eax=raster_pop();
    raster_edge_skip(g_edx);
    count=raster_word(g_ebx);
    if ((int32_t)count<=(int32_t)g_esi) {
        raster_discard(s->discard[1]);
        g_esi-=raster_word(g_ebx);
        g_ebx+=FC_LEFT_BYTES;
        raster_edge_start(g_ebx+FC_EDGE_X);
        count=raster_word(g_ebx);
    }
    g_ecx=count-g_esi;
    if ((int32_t)count<=(int32_t)g_esi) {
        raster_compare(count,g_esi);
        return 0;
    }
    raster_put(g_ebx,g_ecx);
    raster_push(g_esi);
    raster_load_int(g_esp,raster_slot(g_esp));
    raster_fp_dup();
    raster_edge_skip(g_ebx);
    raster_interpolate(s,0);
    raster_discard(s->discard[2]);
    g_eax=raster_pop();
    g_edi=raster_word(RASTER_BASE);
    raster_put(RASTER_ROW_Y,0);
    return 1;
}

static int raster_open_row(const RasterStyle *s) {
    if (raster_textured(s)) { raster_push(g_esi); raster_push(g_ebp); }
    raster_push(g_ebx);
    raster_push(g_edx);
    raster_push(g_edi);
    raster_push(g_eax);
    raster_round(0);
    uint32_t left=raster_slot(g_esp);
    raster_swap(1);
    raster_round(0);
    uint32_t right=raster_slot(g_esp);
    if ((int32_t)right<=(int32_t)raster_word(RASTER_CLIP)) return 0;
    if ((int32_t)right>=(int32_t)raster_word(RASTER_CLIP+8))
        right=raster_word(RASTER_CLIP+8);
    int clipped=(int32_t)left<(int32_t)raster_word(RASTER_CLIP);
    if (clipped) left=raster_word(RASTER_CLIP);
    if ((int32_t)right<=(int32_t)left) return 0;
    g_ecx=right-left;
    g_edi+=2*left;
    if (clipped) {
        /* Sample at left+1 using the unrounded floating edge. */
        raster_push(left+1);
        raster_load_int(g_esp,raster_slot(g_esp));
        raster_fp_result(raster_st(0)-raster_st(2),0);
        raster_interpolate(s,1);
        (void)raster_pop();
        raster_discard(s->discard[3]);
    } else if (raster_shaded(s)) {
        raster_put(RASTER_SPAN_LIGHT,raster_word(RASTER_ROW_LIGHT));
    } else if (raster_rgb(s)) {
        /* Unlike raster_copy_rgb, preserve ECX, the live span length. */
        uint32_t red=raster_word(RASTER_ROW_LIGHT+4);
        uint32_t green=raster_word(RASTER_ROW_LIGHT+8);
        raster_put(RASTER_SPAN_LIGHT+4,red);
        uint32_t blue=raster_word(RASTER_ROW_LIGHT+12);
        raster_put(RASTER_SPAN_LIGHT+8,green);
        raster_put(RASTER_SPAN_LIGHT+12,blue);
    }
    return 1;
}

static void raster_close_row(const RasterStyle *s) {
    g_eax=raster_pop();
    g_edi=raster_pop();
    g_edx=raster_pop();
    g_ebx=raster_pop();
    raster_edge_step(g_edx);
    raster_swap(1);
    raster_edge_step(g_ebx);
    raster_advance_attributes(s);
    g_eax=raster_word(RASTER_ROW_Y)+1;
    raster_put(RASTER_ROW_Y,g_eax);
}

/* Mode eight is indexed by the current palette bank. For a contributing
   texel the unused read of the destination low byte replaces bits 0..7
   of the phase accumulator. That byte survives the subsequent addition. */
static void raster_indexed(const RasterStyle *s) {
    uint32_t uv=fc_raster_uv(g_esi,g_ebp);
    uint32_t phase=raster_word(RASTER_SPAN_LIGHT)<<22;
    uint32_t bank=raster_byte(RASTER_SPAN_LIGHT+1)>>2;
    uint32_t step=raster_literal(s->uv_step);
    for (uint32_t i=0;i<g_ecx;i++) {
        uint32_t dest=g_edi+i*2;
        RASTER_PREVIOUS(dest);
        uint32_t index=fc_raster_index(uv);
        uint32_t texel=raster_byte(raster_literal(s->texture)+index);
        uint32_t palette=(bank<<8)|texel;
        uint32_t carried=phase;
        uint32_t source=0;
        if (texel) {
            carried=(phase&~255u)|raster_byte(dest);
            uint32_t low=raster_byte(raster_literal(s->low)+palette*2);
            raster_store(dest,low,1);
            uint32_t high=raster_byte(raster_literal(s->high)+palette*2);
            raster_store(dest+1,high,1);
            source=low|(high<<8);
        }
        uint32_t amount=raster_literal(s->shade_step),increment=MEM8(s->bank_step);
        FcRasterShade next=fc_raster_shade(carried,bank,amount,increment);
        RASTER_CAPTURE(dest,uv,phase,bank,step,amount,increment,index,texel,palette,
                       source,previous,texel?source:previous,uv+step,next.fraction,next.bank,
                       next.carry,!!texel,s->mode,RASTER_WIDE,0,0,0,0);
        (void)source;
        uv+=step;
        phase=next.fraction;
        bank=next.bank;
    }
}

/* Marker-driven transparency. The low destination byte is fetched even
   for an unmarked color. The high byte is sampled only for a mix. The
   banked version restores its phase between the two byte stores. */
static uint32_t raster_splice(uint32_t dest,uint32_t source,uint32_t low,
                              uint32_t *saved_phase) {
    uint32_t output=source;
    if (fc_raster_mixed(source,RASTER_WIDE)) {
        uint32_t high=raster_byte(dest+1);
        output=fc_raster_half(source,low|(high<<8),RASTER_WIDE);
    }
    raster_store(dest,output,1);
    if (saved_phase) *saved_phase=raster_pop();
    raster_store(dest+1,output>>8,1);
    return output;
}
static void raster_marker(const RasterStyle *s,RasterPoint from) {
    unsigned shaded=s->mode==9;
    uint32_t step=raster_literal(s->uv_step);
    uint32_t amount=shaded?raster_literal(s->shade_step):0;
    uint32_t increment=shaded?MEM8(s->bank_step):0;
    uint32_t uv=g_ebx,end=g_edi,remaining=g_esi,index=g_ecx;
    uint32_t phase=shaded?g_edx:0,bank=shaded?(g_eax>>8)&255u:0;
    if (from==RASTER_SPAN) {
        uv=fc_raster_uv(g_esi,g_ebp);
        end+=2*g_ecx;
        remaining=0-g_ecx;
        index=fc_raster_index(uv);
        if (shaded) {
            phase=raster_word(RASTER_SPAN_LIGHT)<<22;
            bank=raster_byte(RASTER_SPAN_LIGHT+1)>>2;
        }
    } else if (from!=RASTER_READ_TEXEL) {
        /* UV has already advanced at either of these restart points. */
        if (from==RASTER_MIX)
            (void)raster_splice(end+2*remaining,g_ecx&65535u,g_edx&255u,shaded?&phase:NULL);
        FcRasterShade next=fc_raster_shade(phase,bank,amount,increment);
        phase=next.fraction;
        bank=next.bank;
        index=fc_raster_index(uv);
        remaining++;
    }
    for (;remaining;remaining++) {
        uint32_t dest=end+2*remaining;
        RASTER_PREVIOUS(dest);
        uint32_t texel=raster_byte(raster_literal(s->texture)+index);
        uint32_t palette=(bank<<8)|texel;
        uint32_t source=0,output=0;
        if (texel) {
            if (shaded) raster_push(phase);
            uint32_t low=raster_byte(raster_literal(s->low)+2*palette);
            uint32_t old_low=raster_byte(dest);
            uint32_t high=raster_byte(raster_literal(s->high)+2*palette);
            source=low|(high<<8);
            output=raster_splice(dest,source,old_low,shaded?&phase:NULL);
        }
        FcRasterShade next=fc_raster_shade(phase,bank,amount,increment);
        RASTER_CAPTURE(dest,uv,phase,bank,step,amount,increment,index,texel,palette,
                       source,previous,texel?output:previous,uv+step,next.fraction,next.bank,
                       next.carry,!!texel,s->mode,RASTER_WIDE,0,0,0,fc_raster_mixed(source,RASTER_WIDE));
        (void)output;
        phase=next.fraction;
        bank=next.bank;
        uv+=step;
        index=fc_raster_index(uv);
    }
}

/* Four constant-bank modes and two animated ones share the saturation
   rule. Animated add/sub uses the advanced shade for this texel, even
   when a transparent texel suppresses the destination and palette reads. */
static void raster_blend(const RasterStyle *s,RasterPoint from) {
    unsigned shaded=s->mode>=10,lookup=s->lut[0]!=0;
    uint32_t step=raster_literal(s->uv_step);
    uint32_t amount=shaded?raster_literal(s->shade_step):0;
    uint32_t increment=shaded?MEM8(s->bank_step):0;
    uint32_t uv=g_ebx,end=g_edi,remaining=g_esi,index=g_edx;
    uint32_t phase=shaded?g_ebp:0,bank=shaded?(g_eax>>8)&255u:0;
    if (from==RASTER_SPAN) {
        uv=fc_raster_uv(g_esi,g_ebp);
        end+=2*g_ecx;
        remaining=0-g_ecx;
        index=fc_raster_index(uv);
        if (shaded) {
            uint32_t light=raster_word(RASTER_SPAN_LIGHT);
            phase=light<<22;
            bank=(light>>10)&63u;
        }
    } else if (from==RASTER_NEXT_PIXEL) {
        index=fc_raster_index(uv);
        remaining++;
    }
    uint32_t lut[3]={0,0,0};
    if (lookup) for (unsigned i=0;i<3;i++) lut[i]=raster_literal(s->lut[i]);
    for (;remaining;remaining++) {
        uint32_t dest=end+2*remaining;
        RASTER_PREVIOUS(dest);
        uint32_t texel=raster_byte(raster_literal(s->texture)+index);
        FcRasterShade next=fc_raster_shade(phase,bank,amount,increment);
        uint32_t next_uv=uv+step;
        uint32_t palette=(next.bank<<8)|texel;
        uint32_t source=0,output=0;
        if (texel) {
            uint32_t low=raster_byte(raster_literal(s->low)+2*palette);
            if (shaded) raster_push(palette);
            uint32_t high=raster_byte(raster_literal(s->high)+2*palette);
            source=low|(high<<8);
            uint32_t under=raster_byte(dest);
            under|=raster_byte(dest+1)<<8;
            if (shaded) raster_push(next.fraction);
            raster_push(next_uv);
            FcRasterChannels gain=fc_raster_split(source,RASTER_WIDE);
            if (lookup) {
                gain.blue=raster_byte(lut[0]+gain.blue);
                gain.green=raster_byte(lut[1]+gain.green);
                gain.red=raster_byte(lut[2]+gain.red);
            }
            output=fc_raster_combine(under,gain,RASTER_WIDE,s->mode&1);
            next_uv=raster_pop();
            raster_store(dest,output,1);
            raster_store(dest+1,output>>8,1);
            if (shaded) {
                next.fraction=raster_pop();
                next.bank=raster_pop()>>8;
            }
        }
        RASTER_CAPTURE(dest,uv,phase,bank,step,amount,increment,index,texel,palette,
                       source,previous,texel?output:previous,next_uv,next.fraction,next.bank,
                       next.carry,!!texel,s->mode,RASTER_WIDE,
                       lookup?(lut[0]-RASTER_MULTIPLY)/32:0,
                       lookup?(lut[1]-RASTER_MULTIPLY)/32:0,
                       lookup?(lut[2]-RASTER_MULTIPLY)/32:0,!!texel);
        uv=next_uv;
        index=fc_raster_index(uv);
        phase=next.fraction;
        bank=next.bank;
    }
}

/* RGB-lighted palettes use one 64x32 table. An opaque sample replaces
   the low half of the blue accumulator. Green and red really do share
   one 32-bit gradient, including carry from red into green. */
static uint32_t raster_tinted(uint32_t blue_index,uint32_t green_index,
                              uint32_t red_component,uint32_t *rg,
                              unsigned adding,uint32_t under) {
    FcRasterChannels adjusted;
    adjusted.blue=raster_byte(RASTER_MULTIPLY+blue_index);
    uint32_t packed=*rg;
    if (adding) {
        raster_push(packed);
        packed=raster_slot(g_esp);
    }
    adjusted.green=raster_byte(RASTER_MULTIPLY+green_index);
    adjusted.red=raster_byte(RASTER_MULTIPLY+32*((packed>>10)&63u)+red_component);
    if (adding) {
        *rg=raster_pop();
        return fc_raster_combine(under,adjusted,RASTER_WIDE,0);
    }
    adjusted.blue&=31;
    adjusted.green&=31;
    adjusted.red&=31;
    return fc_raster_pack(adjusted,RASTER_WIDE);
}
static void raster_lighting(const RasterStyle *s,RasterPoint from) {
    unsigned adding=s->mode==13;
    uint32_t step=raster_literal(s->uv_step);
    uint32_t rg_step=raster_literal(s->shade_step);
    uint32_t blue_step=raster_literal(s->bank_step);
    uint32_t uv=g_ebx,end=g_edi,remaining=g_ecx,index=g_eax;
    uint32_t rg=g_esi,blue=g_ebp;
    if (from==RASTER_SPAN) {
        uv=fc_raster_uv(g_esi,g_ebp);
        end+=2*g_ecx;
        remaining=0-g_ecx;
        index=fc_raster_index(uv);
        uint32_t green=raster_word(RASTER_SPAN_LIGHT+8);
        rg=fc_raster_pair(raster_word(RASTER_SPAN_LIGHT+4),green);
        blue=raster_word(RASTER_SPAN_LIGHT+12)<<16;
    } else if (from!=RASTER_READ_TEXEL) {
        if (from==RASTER_GREEN_GAIN) {
            /* The palette word was fetched and UV saved before the cut. */
            uint32_t red=fc_raster_split(blue,RASTER_WIDE).red;
            uint32_t output=raster_tinted(g_eax,g_ebx|g_edx,red,&rg,0,0);
            uv=raster_pop();
            raster_store(end+2*remaining,output,2);
        }
        uv+=step;
        rg+=rg_step;
        blue+=blue_step;
        remaining++;
        index=fc_raster_index(uv);
    }
    for (;remaining;remaining++) {
        uint32_t dest=end+2*remaining;
        RASTER_PREVIOUS(dest);
        uint32_t texel=raster_byte(raster_literal(s->texture)+index);
        uint32_t phase=blue,source=0,output=0;
        if (texel) {
            source=raster_half(raster_literal(s->low)+2*texel);
            phase=(phase&0xffff0000u)|source;
            FcRasterChannels color=fc_raster_split(source,RASTER_WIDE);
            uint32_t under=0;
            if (adding) {
                raster_push(remaining);
                under=raster_half(dest);
            }
            raster_push(uv);
            output=raster_tinted(32*(blue>>26)+color.blue,32*(rg>>26)+color.green,
                                 color.red,&rg,adding,under);
            uv=raster_pop();
            if (adding) remaining=raster_pop();
            raster_store(dest,output,2);
        }
        RASTER_CAPTURE(dest,uv,rg,blue,step,rg_step,blue_step,index,texel,texel,
                       source,previous,texel?output:previous,uv+step,rg+rg_step,phase+blue_step,
                       ((rg&65535u)+(rg_step&65535u))>>16,!!texel,s->mode,RASTER_WIDE,
                       blue>>26,rg>>26,(rg>>10)&63u,texel&&adding);
        uv+=step;
        index=fc_raster_index(uv);
        rg+=rg_step;
        blue=phase+blue_step;
    }
}

static void raster_white(void) {
    for (uint32_t i=0;i<g_ecx;i++) {
        uint32_t dest=g_edi+2*i;
        RASTER_PREVIOUS(dest);
        raster_store(dest,65535,2);
        RASTER_CAPTURE(dest,0,0,0,0,0,0,0,0,0,65535,previous,65535,0,0,0,0,1,
                       14,RASTER_WIDE,0,0,0,0);
    }
}

/* Surface-only add and subtract leave the final red lane live in EBP.
   Subtraction also leaves the raw (pre-saturation) green delta in ESI. */
static void raster_flat(const RasterStyle *s,RasterPoint from) {
    unsigned subtract=s->mode==1;
    uint32_t gb_step=raster_literal(s->shade_step);
    uint32_t red_step=raster_literal(s->bank_step);
    uint32_t end=g_edi,remaining,gb,red;
    if (from==RASTER_PACK_COLOR) {
        remaining=g_ecx+1;
        gb=g_ebx|(g_eax&65535u);
        red=g_ebp<<16;
    } else {
        end+=2*g_ecx;
        remaining=0-g_ecx;
        uint32_t green=raster_word(RASTER_SPAN_LIGHT+8);
        gb=fc_raster_pair(raster_word(RASTER_SPAN_LIGHT+12),green);
        red=raster_word(RASTER_SPAN_LIGHT+4)<<16;
    }
#if FC_RASTERSVC_RGB565
    /* In an additive span the red step has no fractional low word. Each
       destination replaces that word without affecting the next gain.
       Leave the last pixel here to produce the exact EBP and stack scratch.
       Keep the scalar path for mid-pixel resumes and short, wrapping or
       aliased spans. */
    if (!subtract && from==RASTER_SPAN && g_ecx>=8 && g_ecx<=UINT32_MAX/2 &&
        !(red_step&65535u) && end>=g_edi && g_esp>=8 &&
        (end<=g_esp-8 || g_edi>=g_esp)) {
        uint32_t n=g_ecx-1;
        fc_raster_add_rgb565((uint8_t *)ADDR(g_edi),n,gb,red,gb_step,red_step);
        remaining+=n;
        gb+=n*gb_step;
        red+=n*red_step;
    }
#endif
    for (;remaining;remaining++) {
        uint32_t dest=end+2*remaining;
        uint32_t previous=raster_half(dest);
        uint32_t packed=(red&0xffff0000u)|previous;
        FcRasterChannels gain={(gb>>10)&63u,gb>>26,red>>26};
        uint32_t output=fc_raster_combine(previous,gain,RASTER_WIDE,subtract);
        raster_push(gb);
        raster_push(subtract?packed:remaining);
        gb=raster_slot(g_esp+4);
        if (subtract) {
            uint32_t old=fc_raster_split(previous,RASTER_WIDE).green;
            g_esi=(old-gain.green)<<(RASTER_WIDE?6:5);
            packed=raster_slot(g_esp);
            g_esp+=8;
        } else {
            remaining=raster_pop();
            g_esp+=4;
        }
        raster_store(dest,output,2);
        RASTER_CAPTURE(dest,0,gb,red,0,gb_step,red_step,0,0,0,0,previous,output,
                       0,gb+gb_step,packed+red_step,((gb&65535u)+(gb_step&65535u))>>16,
                       1,s->mode,RASTER_WIDE,gain.blue,gain.green,gain.red,1);
        gb+=gb_step;
        red=packed+red_step;
    }
    g_ebp=red;
}

static void raster_span(const RasterStyle *s,RasterPoint from) {
    if (s->mode==8) raster_indexed(s);
    else if ((s->mode>=4&&s->mode<=7)||s->mode==10||s->mode==11) raster_blend(s,from);
    else if (s->mode==12||s->mode==13) raster_lighting(s,from);
    else if (s->mode==14) raster_white();
    else if (!raster_textured(s)) raster_flat(s,from);
    else raster_marker(s,from);
}

static void raster_finish(const RasterStyle *s,int short_exit) {
    unsigned pos=short_exit?5u:8u;
    raster_discard(s->discard[pos]);
    raster_discard(s->discard[pos+1]);
    RASTER_RETURN(short_exit?s->right_return:s->normal_return);
    (void)raster_pop();
}

static void raster_draw(const RasterStyle *s,RasterPoint from) {
    uint32_t limit,old,pitch;
    unsigned carry;
    switch (from) {
    case RASTER_BEGIN: break;
    case RASTER_ROW: goto row;
    case RASTER_CLOSE_ROW: goto close_row;
    case RASTER_FINISH: goto finish;
    case RASTER_RIGHT_TEST: goto right_test;
    case RASTER_LEFT_DONE:
        carry=g_flag_cf;
        goto left_done;
    default: goto span;
    }
    raster_gradients(s);
    g_edx=RASTER_RIGHT;
    g_ebx=RASTER_LEFT;
    raster_edge_start(g_edx+FC_EDGE_X);
    raster_edge_start(g_ebx+FC_EDGE_X);
    g_eax=raster_word(RASTER_ROW_Y);
    limit=raster_word(RASTER_CLIP+12);
    if ((int32_t)g_eax>=(int32_t)limit) {
        raster_compare(g_eax,limit);
        goto finish;
    }
    limit=raster_word(RASTER_CLIP+4);
    if ((int32_t)g_eax<(int32_t)limit) {
        if (!raster_crop_top(s,limit-g_eax)) goto finish;
    } else {
        g_eax-=limit;
        raster_left_attributes(s);
    }

row:
    if (!raster_open_row(s)) goto close_row;
    from=RASTER_SPAN;
span:
    raster_span(s,from);
close_row:
    raster_close_row(s);
    limit=raster_word(RASTER_CLIP+12);
    if ((int32_t)g_eax>=(int32_t)limit) {
        raster_compare(g_eax,limit);
        goto finish;
    }
    pitch=raster_word(RASTER_PITCH);
    g_ecx=raster_word(g_ebx)-1;
    carry=g_edi+pitch<g_edi;
    g_edi+=pitch;
    raster_put(g_ebx,g_ecx);
    if (!g_ecx) goto left_done;
    g_eax=raster_word(g_edx)-1;
    raster_put(g_edx,g_eax);
    if (g_eax) goto row;
    raster_replace_right(s,4);
    g_eax=raster_word(g_edx+FC_RIGHT_BYTES);
    g_edx+=FC_RIGHT_BYTES;
    raster_test(g_eax);
right_test:
    if (raster_positive()) goto row;
    raster_finish(s,1);
    return;

left_done:
    old=raster_word(g_edx);
    g_eax=old-1;
    raster_put(g_edx,g_eax);
    if (!g_eax) {
        raster_dec(old,carry);
        goto finish;
    }
    raster_discard(s->discard[7]);
    g_ebx+=FC_LEFT_BYTES;
    raster_edge_start(g_ebx+FC_EDGE_X);
    raster_left_attributes(s);
    g_eax=raster_word(g_ebx);
    raster_test(g_eax);
    if ((int32_t)g_eax>0) goto row;
finish:
    raster_finish(s,0);
}

static const RasterStyle raster_mode0={
    .mode=0,.shade_step=0x45ff88,.bank_step=0x45ff76,
    .discard={0x45fd83,0x45fda1,0x45fdfb,0x45fec5,0x460016,
              0x460026,0x460028,0x460032,0x46005d,0x46005f},
    .right_return=0x46002a,.normal_return=0x460061
};
void fc_guest_rastermode0(void) { raster_draw(&raster_mode0,RASTER_BEGIN); }
void fc_guest_resume_rastermode0_0(void) { raster_draw(&raster_mode0,RASTER_ROW); }
void fc_guest_resume_rastermode0_1(void) { raster_draw(&raster_mode0,RASTER_SPAN); }
void fc_guest_resume_rastermode0_2(void) { raster_draw(&raster_mode0,RASTER_PACK_COLOR); }
void fc_guest_resume_rastermode0_3(void) { raster_draw(&raster_mode0,RASTER_CLOSE_ROW); }
void fc_guest_resume_rastermode0_4(void) { raster_draw(&raster_mode0,RASTER_RIGHT_TEST); }
void fc_guest_resume_rastermode0_5(void) { raster_draw(&raster_mode0,RASTER_LEFT_DONE); }
void fc_guest_resume_rastermode0_6(void) { raster_draw(&raster_mode0,RASTER_FINISH); }

static const RasterStyle raster_mode1={
    .mode=1,.shade_step=0x4605f5,.bank_step=0x460609,
    .discard={0x460407,0x460425,0x46047f,0x460549,0x460680,
              0x460690,0x460692,0x46069c,0x4606c7,0x4606c9},
    .right_return=0x460694,.normal_return=0x4606cb
};
void fc_guest_rastermode1(void) { raster_draw(&raster_mode1,RASTER_BEGIN); }
void fc_guest_resume_rastermode1_0(void) { raster_draw(&raster_mode1,RASTER_ROW); }
void fc_guest_resume_rastermode1_1(void) { raster_draw(&raster_mode1,RASTER_SPAN); }
void fc_guest_resume_rastermode1_2(void) { raster_draw(&raster_mode1,RASTER_CLOSE_ROW); }

static const RasterStyle raster_mode3={
    .mode=3,.uv_step=0x45c002,.texture=0x45bffc,.low=0x45c00d,.high=0x45c017,
    .discard={0x45bede,0x45befc,0x45bf39,0x45bfc0,0x45c0bc,
              0x45c0cc,0x45c0ce,0x45c0d8,0x45c0f0,0x45c0f2},
    .right_return=0x45c0d0,.normal_return=0x45c0f4
};
void fc_guest_rastermode3(void) { raster_draw(&raster_mode3,RASTER_BEGIN); }
void fc_guest_resume_rastermode3_0(void) { raster_draw(&raster_mode3,RASTER_ROW); }
void fc_guest_resume_rastermode3_1(void) { raster_draw(&raster_mode3,RASTER_SPAN); }
void fc_guest_resume_rastermode3_2(void) { raster_draw(&raster_mode3,RASTER_READ_TEXEL); }
void fc_guest_resume_rastermode3_3(void) { raster_draw(&raster_mode3,RASTER_MIX); }
void fc_guest_resume_rastermode3_4(void) { raster_draw(&raster_mode3,RASTER_NEXT_PIXEL); }
void fc_guest_resume_rastermode3_5(void) { raster_draw(&raster_mode3,RASTER_CLOSE_ROW); }
void fc_guest_resume_rastermode3_6(void) { raster_draw(&raster_mode3,RASTER_FINISH); }

static const RasterStyle raster_mode4={
    .mode=4,.uv_step=0x45c4da,.texture=0x45c4d4,.low=0x45c4e5,.high=0x45c4ec,
    .discard={0x45c3a8,0x45c3c6,0x45c403,0x45c48a,0x45c5ad,
              0x45c5bd,0x45c5bf,0x45c5c9,0x45c5e1,0x45c5e3},
    .right_return=0x45c5c1,.normal_return=0x45c5e5
};
void fc_guest_rastermode4(void) { raster_draw(&raster_mode4,RASTER_BEGIN); }
void fc_guest_resume_rastermode4_0(void) { raster_draw(&raster_mode4,RASTER_ROW); }
void fc_guest_resume_rastermode4_1(void) { raster_draw(&raster_mode4,RASTER_SPAN); }
void fc_guest_resume_rastermode4_2(void) { raster_draw(&raster_mode4,RASTER_NEXT_PIXEL); }
void fc_guest_resume_rastermode4_3(void) { raster_draw(&raster_mode4,RASTER_READ_TEXEL); }
void fc_guest_resume_rastermode4_4(void) { raster_draw(&raster_mode4,RASTER_CLOSE_ROW); }

static const RasterStyle raster_mode5={
    .mode=5,.uv_step=0x45c9ec,.texture=0x45c9e6,.low=0x45c9f7,.high=0x45c9fe,
    .discard={0x45c8ba,0x45c8d8,0x45c915,0x45c99c,0x45cab8,
              0x45cac8,0x45caca,0x45cad4,0x45caec,0x45caee},
    .right_return=0x45cacc,.normal_return=0x45caf0
};
void fc_guest_rastermode5(void) { raster_draw(&raster_mode5,RASTER_BEGIN); }
void fc_guest_resume_rastermode5_0(void) { raster_draw(&raster_mode5,RASTER_ROW); }
void fc_guest_resume_rastermode5_1(void) { raster_draw(&raster_mode5,RASTER_SPAN); }
void fc_guest_resume_rastermode5_2(void) { raster_draw(&raster_mode5,RASTER_NEXT_PIXEL); }
void fc_guest_resume_rastermode5_3(void) { raster_draw(&raster_mode5,RASTER_READ_TEXEL); }
void fc_guest_resume_rastermode5_4(void) { raster_draw(&raster_mode5,RASTER_CLOSE_ROW); }

static const RasterStyle raster_mode6={
    .mode=6,.uv_step=0x45cefd,.texture=0x45cef7,.low=0x45cf08,.high=0x45cf0f,
    .lut={0x45cf2d,0x45cf55,0x45cf5b},
    .discard={0x45cdcb,0x45cde9,0x45ce26,0x45cead,0x45cfe2,
              0x45cff2,0x45cff4,0x45cffe,0x45d016,0x45d018},
    .right_return=0x45cff6,.normal_return=0x45d01a
};
void fc_guest_rastermode6(void) { raster_draw(&raster_mode6,RASTER_BEGIN); }
void fc_guest_resume_rastermode6_0(void) { raster_draw(&raster_mode6,RASTER_ROW); }
void fc_guest_resume_rastermode6_1(void) { raster_draw(&raster_mode6,RASTER_SPAN); }
void fc_guest_resume_rastermode6_2(void) { raster_draw(&raster_mode6,RASTER_NEXT_PIXEL); }
void fc_guest_resume_rastermode6_3(void) { raster_draw(&raster_mode6,RASTER_READ_TEXEL); }
void fc_guest_resume_rastermode6_4(void) { raster_draw(&raster_mode6,RASTER_CLOSE_ROW); }

static const RasterStyle raster_mode7={
    .mode=7,.uv_step=0x45d446,.texture=0x45d440,.low=0x45d451,.high=0x45d458,
    .lut={0x45d473,0x45d49b,0x45d4a1},
    .discard={0x45d314,0x45d332,0x45d36f,0x45d3f6,0x45d522,
              0x45d532,0x45d534,0x45d53e,0x45d556,0x45d558},
    .right_return=0x45d536,.normal_return=0x45d55a
};
void fc_guest_rastermode7(void) { raster_draw(&raster_mode7,RASTER_BEGIN); }
void fc_guest_resume_rastermode7_0(void) { raster_draw(&raster_mode7,RASTER_ROW); }
void fc_guest_resume_rastermode7_1(void) { raster_draw(&raster_mode7,RASTER_SPAN); }
void fc_guest_resume_rastermode7_2(void) { raster_draw(&raster_mode7,RASTER_NEXT_PIXEL); }
void fc_guest_resume_rastermode7_3(void) { raster_draw(&raster_mode7,RASTER_READ_TEXEL); }
void fc_guest_resume_rastermode7_4(void) { raster_draw(&raster_mode7,RASTER_CLOSE_ROW); }

static const RasterStyle raster_mode8={
    .mode=8,.uv_step=0x45ea58,.texture=0x45ea5f,.low=0x45ea6f,.high=0x45ea79,
    .shade_step=0x45ea88,.bank_step=0x45ea8e,
    .discard={0x45e8ee,0x45e90c,0x45e95c,0x45ea05,0x45eaee,
              0x45eafe,0x45eb00,0x45eb0a,0x45eb2a,0x45eb2c},
    .right_return=0x45eb02,.normal_return=0x45eb2e
};
void fc_guest_rastermode8(void) { raster_draw(&raster_mode8,RASTER_BEGIN); }

static const RasterStyle raster_mode9={
    .mode=9,.uv_step=0x45efc4,.texture=0x45efbe,.low=0x45efd0,.high=0x45efda,
    .shade_step=0x45f034,.bank_step=0x45f03a,
    .discard={0x45ee52,0x45ee70,0x45eec0,0x45ef69,0x45f09e,
              0x45f0ae,0x45f0b0,0x45f0ba,0x45f0da,0x45f0dc},
    .right_return=0x45f0b2,.normal_return=0x45f0de
};
void fc_guest_rastermode9(void) { raster_draw(&raster_mode9,RASTER_BEGIN); }
void fc_guest_resume_rastermode9_0(void) { raster_draw(&raster_mode9,RASTER_ROW); }
void fc_guest_resume_rastermode9_1(void) { raster_draw(&raster_mode9,RASTER_SPAN); }
void fc_guest_resume_rastermode9_2(void) { raster_draw(&raster_mode9,RASTER_READ_TEXEL); }
void fc_guest_resume_rastermode9_3(void) { raster_draw(&raster_mode9,RASTER_MIX); }
void fc_guest_resume_rastermode9_4(void) { raster_draw(&raster_mode9,RASTER_NEXT_PIXEL); }
void fc_guest_resume_rastermode9_5(void) { raster_draw(&raster_mode9,RASTER_CLOSE_ROW); }
void fc_guest_resume_rastermode9_6(void) { raster_draw(&raster_mode9,RASTER_FINISH); }

static const RasterStyle raster_mode10={
    .mode=10,.uv_step=0x45f5ca,.texture=0x45f5bb,.low=0x45f5d5,.high=0x45f5dd,
    .shade_step=0x45f5c1,.bank_step=0x45f5c7,
    .discard={0x45f43f,0x45f45d,0x45f4ad,0x45f556,0x45f6b0,
              0x45f6c0,0x45f6c2,0x45f6cc,0x45f6ec,0x45f6ee},
    .right_return=0x45f6c4,.normal_return=0x45f6f0
};
void fc_guest_rastermode10(void) { raster_draw(&raster_mode10,RASTER_BEGIN); }
void fc_guest_resume_rastermode10_0(void) { raster_draw(&raster_mode10,RASTER_ROW); }
void fc_guest_resume_rastermode10_1(void) { raster_draw(&raster_mode10,RASTER_SPAN); }
void fc_guest_resume_rastermode10_2(void) { raster_draw(&raster_mode10,RASTER_NEXT_PIXEL); }
void fc_guest_resume_rastermode10_3(void) { raster_draw(&raster_mode10,RASTER_READ_TEXEL); }
void fc_guest_resume_rastermode10_4(void) { raster_draw(&raster_mode10,RASTER_CLOSE_ROW); }

static const RasterStyle raster_mode11={
    .mode=11,.uv_step=0x45fbf8,.texture=0x45fbe9,.low=0x45fc03,.high=0x45fc0b,
    .shade_step=0x45fbef,.bank_step=0x45fbf5,
    .discard={0x45fa6d,0x45fa8b,0x45fadb,0x45fb84,0x45fcd7,
              0x45fce7,0x45fce9,0x45fcf3,0x45fd13,0x45fd15},
    .right_return=0x45fceb,.normal_return=0x45fd17
};
void fc_guest_rastermode11(void) { raster_draw(&raster_mode11,RASTER_BEGIN); }
void fc_guest_resume_rastermode11_0(void) { raster_draw(&raster_mode11,RASTER_ROW); }
void fc_guest_resume_rastermode11_1(void) { raster_draw(&raster_mode11,RASTER_SPAN); }
void fc_guest_resume_rastermode11_2(void) { raster_draw(&raster_mode11,RASTER_NEXT_PIXEL); }
void fc_guest_resume_rastermode11_3(void) { raster_draw(&raster_mode11,RASTER_READ_TEXEL); }
void fc_guest_resume_rastermode11_4(void) { raster_draw(&raster_mode11,RASTER_CLOSE_ROW); }

static const RasterStyle raster_mode12={
    .mode=12,.uv_step=0x45db0e,.texture=0x45da78,.low=0x45da8b,.shade_step=0x45db14,
    .bank_step=0x45db1c,
    .discard={0x45d87b,0x45d899,0x45d90f,0x45da01,0x45dba8,
              0x45dbb8,0x45dbba,0x45dbc4,0x45dbf5,0x45dbf7},
    .right_return=0x45dbbc,.normal_return=0x45dbf9
};
void fc_guest_rastermode12(void) { raster_draw(&raster_mode12,RASTER_BEGIN); }
void fc_guest_resume_rastermode12_0(void) { raster_draw(&raster_mode12,RASTER_ROW); }
void fc_guest_resume_rastermode12_1(void) { raster_draw(&raster_mode12,RASTER_SPAN); }
void fc_guest_resume_rastermode12_2(void) { raster_draw(&raster_mode12,RASTER_READ_TEXEL); }
void fc_guest_resume_rastermode12_3(void) { raster_draw(&raster_mode12,RASTER_GREEN_GAIN); }
void fc_guest_resume_rastermode12_4(void) { raster_draw(&raster_mode12,RASTER_NEXT_PIXEL); }
void fc_guest_resume_rastermode12_5(void) { raster_draw(&raster_mode12,RASTER_CLOSE_ROW); }

static const RasterStyle raster_mode13={
    .mode=13,.uv_step=0x45e350,.texture=0x45e27d,.low=0x45e292,.shade_step=0x45e356,
    .bank_step=0x45e35e,
    .discard={0x45e080,0x45e09e,0x45e114,0x45e206,0x45e3ea,
              0x45e3fa,0x45e3fc,0x45e406,0x45e437,0x45e439},
    .right_return=0x45e3fe,.normal_return=0x45e43b
};
void fc_guest_rastermode13(void) { raster_draw(&raster_mode13,RASTER_BEGIN); }
void fc_guest_resume_rastermode13_0(void) { raster_draw(&raster_mode13,RASTER_ROW); }
void fc_guest_resume_rastermode13_1(void) { raster_draw(&raster_mode13,RASTER_SPAN); }
void fc_guest_resume_rastermode13_2(void) { raster_draw(&raster_mode13,RASTER_CLOSE_ROW); }

static const RasterStyle raster_mode14={
    .mode=14,
    .discard={0x460a49,0x460a67,0x460add,0x460bcf,0x460c86,
              0x460c96,0x460c98,0x460ca2,0x460cd3,0x460cd5},
    .right_return=0x460c9a,.normal_return=0x460cd7
};
void fc_guest_rastermode14(void) { raster_draw(&raster_mode14,RASTER_BEGIN); }
