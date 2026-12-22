#ifndef FC_REWRITE_MISSIONLIFE_FRAME_H
#define FC_REWRITE_MISSIONLIFE_FRAME_H
#include "gameplay/player/rewrite_player_frame.h"
#include "rewrite_missionlife.h"
#include "native_missionlife.h"
#include "platform/rewrite_desktop.h"

static inline void ms_compare_byte(uint32_t a,uint32_t b) {
    player_flags(FK_NARROW(FK_CMP,24),a<<24,b<<24,(uint8_t)a<(uint8_t)b);
}
static inline void ms_test_byte(uint32_t a,uint32_t b) {
    player_flags(FK_NARROW(FK_TEST,24),a<<24,b<<24,0);
}
static inline void ms_test_al(void) {
    ms_test_byte(g_eax,g_eax);
}
static inline uint32_t ms_word(uint32_t p) {
    uint32_t value=MEM32(p);
    return value;
}
static inline uint32_t ms_byte(uint32_t p) {
    uint32_t value=MEM8(p);
    return value;
}
static inline uint32_t ms_i8(uint32_t p) {
    return (uint32_t)(int8_t)ms_byte(p);
}
static inline void ms_put(uint32_t p,uint32_t value) {
    MEM32(p)=value;
}
static inline void ms_half(uint32_t p,uint32_t value) {
    MEM16(p)=(uint16_t)value;
}
static inline void ms_store_byte(uint32_t p,uint32_t value) {
    MEM8(p)=(uint8_t)value;
}
static inline void ms_boundary(uint32_t site,unsigned after) {
    (void)site;
    (void)after;
}
static inline void ms_arguments(uint32_t base,const uint32_t *args,unsigned n) {
    g_esp=base-4*n;
    for (unsigned i=n;i;i--) MEM32(g_esp+4*(i-1))=args[i-1];
}
static inline void ms_drop(unsigned words) {
    player_add(g_esp,4*words);
    g_esp+=4*words;
}
static inline void ms_invoke(uint32_t site,void (*child)(void)) {
    uint32_t parent=g_cur_func;
    ms_boundary(site,0);
    g_esp-=4;
    MEM32(g_esp)=RECOMP_RETADDR;
    child();
    g_cur_func=parent;
    ms_boundary(site,1);
}
static inline void ms_call(uint32_t base,uint32_t site,void (*child)(void),
                           const uint32_t *args,unsigned n,unsigned drop) {
    ms_arguments(base,args,n);
    ms_invoke(site,child);
    if (drop) ms_drop(drop);
}
static inline void ms_inc(uint32_t addr) {
    uint32_t before=ms_word(addr);
    player_flags(FK_INC,before,1,g_flag_cf);
    ms_put(addr,before+1);
}
/* Both tables are immutable in the executable. The live observer checks
   the actual operand at each computed branch, including duplicate slots. */
static inline void ms_selector(uint32_t base,uint32_t slot) {
    (void)base;
    (void)slot;
}
#define MS_CALL(frame,site,child,...) do { \
    const uint32_t arguments[]={__VA_ARGS__}; \
    const unsigned count=sizeof arguments/sizeof *arguments; \
    ms_call(frame,site,child,arguments,count,count); \
} while(0)
/* Some callbacks leave the argument block in place until the next
   field read or an independently reachable continuation. */
#define MS_PENDING(frame,site,child,...) do { \
    const uint32_t arguments[]={__VA_ARGS__}; \
    ms_call(frame,site,child,arguments,sizeof arguments/sizeof *arguments,0); \
} while(0)
#define MS_NOARGS(frame,site,child) ms_call(frame,site,child,NULL,0,0)

#endif
