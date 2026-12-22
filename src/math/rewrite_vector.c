/* Vector calling convention. The table still belongs to original
   initialization. The bit index preserves the 0 -> 0 special case. */
#include "recomp_types.h"
#include "recomp_funcs.h"
#include "native_vector.h"
#include "rewrite_vector.h"

enum { DIST3=0x457b10, DIST2=0x457b50, DOT=0x458430, NORMAL=0x457c20,
       EXPONENT=0x43fda0, INVERSE=0x440010 };
static FcVector vector_at(uint32_t ptr) {
    FcVector v;
    v.x=MEM32(ptr);
    v.y=MEM32(ptr+4);
    v.z=MEM32(ptr+8);
    return v;
}
static void return_add(uint32_t first,uint32_t second) {
    g_eax=first+second;
    g_flag_k=FK_ADD;
    g_flag_a=first;
    g_flag_b=second;
    g_flag_cf=g_eax<first;
    g_esp+=4;
}
static void tested(uint32_t v) {
    g_flag_k=FK_TEST;
    g_flag_a=g_flag_b=v;
    g_flag_cf=0;
}
static void nested(void (*fn)(void), uint32_t arg) {
    uint32_t parent = g_cur_func;
    MEM32(g_esp-4) = arg;
    MEM32(g_esp-8) = RECOMP_RETADDR;
    g_esp -= 8;
    fn();
    g_esp += 4;
    g_cur_func = parent;
}

void fc_guest_distance3(void) {
    FcApproximation d=fc_distance3(vector_at(MEM32(g_esp+4)));
    g_ecx=d.major;
    g_edx=d.minor;
    return_add(d.correction,d.major);
}
void fc_guest_distance2(void) {
    uint32_t p=MEM32(g_esp+4);
    MEM32(g_esp-4)=g_esi;
    MEM32(g_esp-8)=g_edi;
    uint32_t first=MEM32(p);
    uint32_t second=MEM32(p+4);
    FcApproximation d=fc_distance2(first,second);
    g_ecx=d.minor;
    g_edx=d.major;
    return_add(d.correction,d.major);
}
void fc_guest_dot(void) {
    uint32_t p=MEM32(g_esp+4),q=MEM32(g_esp+8);
    MEM32(g_esp-4)=g_ebp;
    MEM32(g_esp-8)=g_ebx;
    MEM32(g_esp-12)=g_esi;
    MEM32(g_esp-16)=g_edi;
    FcVector a,b;
    /* The original uses argument slots as scratch between component reads. */
    b.x=MEM32(q); a.x=MEM32(p);
    MEM32(g_esp+8)=b.x; MEM32(g_esp+4)=a.x;
    a.y=MEM32(p+4); b.y=MEM32(q+4);
    MEM32(g_esp+4)=a.y; MEM32(g_esp+8)=b.y;
    b.z=MEM32(q+8); a.z=MEM32(p+8);
    MEM32(g_esp+8)=b.z; MEM32(g_esp+4)=a.z;
    FcDot d=fc_dot(a,b);
    g_ecx=a.z;
    g_edx=d.product.z&0xffff0000u;
    return_add(d.product.z+d.product.y,d.product.x);
}
void fc_guest_exponent(void) {
    unsigned b=fc_bit_index(MEM32(g_esp+4));
    g_ecx=b&~7u;
    g_edx=b&7u;
    return_add(g_edx,g_ecx);
}
void fc_guest_inverse(void) {
    uint32_t input=MEM32(g_esp+4), saved=g_esi;
    g_esi=input;
    g_esp-=4;
    MEM32(g_esp)=saved;
    tested(input);
    if (input) nested(FC_ENTRY(fc_guest_exponent),input);
    unsigned shift=fc_root_shift(input,input?g_eax:0);
    uint32_t index=fc_shift_signed(input,shift);
    uint16_t packed=MEM16(MEM32(0x4a2b58)+2*index);
    g_esi=saved;
    g_eax=fc_unpack_root(packed,shift);
    g_ecx=shift/2;
    g_edx=shift;
    uint32_t base=fc_unpack_root(packed,0);
    g_flag_cf=g_ecx ? (base>>(g_ecx-1))&1u : 0;
    g_flag_a=recomp_flags_pack(g_ecx ? g_eax : 0,g_flag_cf,0,0);
    g_flag_b=0;
    g_flag_k=FK_EFLAGS;
    g_esp+=8;
}
void fc_guest_normalize(void) {
    uint32_t sp=g_esp, p=MEM32(sp+4);
    MEM32(sp-4)=g_ebp;
    MEM32(sp-24)=g_ebx;
    MEM32(sp-28)=g_esi;
    MEM32(sp-32)=g_edi;
    g_ebp=sp-4;
    g_esp=sp-32;
    FcVector v=vector_at(p);
    MEM32(sp-8)=v.z;
    /* Match the live inputs for the exponent call, including caller scratch. */
    uint32_t x=v.x>>31?0u-v.x:v.x, y=v.y>>31?0u-v.y:v.y, z=v.z>>31?0u-v.z:v.z;
    g_ebx=(y-x)>>31?y-x:0;
    g_edx=z-(y-g_ebx);
    g_ecx=g_edx>>31?g_edx:0;
    g_esi=v.x;
    g_edi=v.y;
    g_flag_k=FK_CMP;
    g_flag_a=z;
    g_flag_b=g_ecx;
    g_flag_cf=z<g_ecx;
    g_eax=fc_largest_component(v);
    nested(FC_ENTRY(fc_guest_exponent),g_eax);
    FcNormalization n=fc_normalize_prepare(v,g_eax);
    MEM32(sp-16)=n.scaled.x;
    MEM32(sp-20)=n.scaled.y;
    MEM32(sp-8)=n.scaled.z;
    g_eax=n.sum;
    g_esi=n.squares.y;
    g_edi=n.scaled.y;
    g_ecx=n.squares.x;
    g_edx=n.squares.z&0xffff0000u;
    tested(n.sum);
    if (n.sum && !(n.sum>>31)) {
        nested(FC_ENTRY(fc_guest_inverse),n.sum);
        MEM32(sp-12)=g_eax;
        FcVector result=fc_normalize_scale(n.scaled,g_eax);
        MEM32(p)=result.x;
        MEM32(p+4)=result.y;
        MEM32(p+8)=result.z;
        g_eax=result.z;
        g_ecx=p;
        g_edx=result.z&0xffff0000u;
        tested(result.z);
    }
    g_ebp=MEM32(sp-4);
    g_ebx=MEM32(sp-24);
    g_esi=MEM32(sp-28);
    g_edi=MEM32(sp-32);
    g_esp=sp+4;
}
