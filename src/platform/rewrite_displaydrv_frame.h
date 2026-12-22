#ifndef FC_REWRITE_DISPLAYDRV_FRAME_H
#define FC_REWRITE_DISPLAYDRV_FRAME_H
#include "gameplay/player/rewrite_player_frame.h"
#include "rewrite_displaydrv.h"
#include "native_displaydrv.h"
#include "rewrite_display.h"

#ifndef FC_DISPLAYDRV_SELECT
#define FC_DISPLAYDRV_SELECT() fc_select_software_display()
#endif

static inline uint32_t drv_observe(uint32_t address,uint32_t value,unsigned width,unsigned store) {
    (void)address;
    (void)width;
    (void)store;
    return value;
}
static inline uint32_t drv_word(uint32_t address) {
    return drv_observe(address,MEM32(address),4,0);
}
static inline uint32_t drv_byte(uint32_t address) {
    return drv_observe(address,MEM8(address),1,0);
}
static inline void drv_zero(uint32_t address) {
    MEM8(address)=0;
    (void)drv_observe(address,0,1,1);
}
#ifndef DRV_PIXEL
typedef struct __attribute__((packed,may_alias)) { uint16_t pixel; } DrvPixel;
#define DRV_PIXEL(p) (((volatile DrvPixel *)ADDR(p))->pixel)
#endif
static inline void drv_put(uint32_t address,uint32_t value) {
    DRV_PIXEL(address)=(uint16_t)value;
    (void)drv_observe(address,(uint16_t)value,2,1);
}
static inline void drv_copy_tail(uint32_t base) {
    recomp_rep_movs(base-512,base,DRV_BANK_TAIL,4u,1);
}
static inline void drv_test_low(uint32_t value) {
    player_flags(FK_NARROW(FK_TEST,24),value<<24,value<<24,0);
}
static inline void drv_boundary(uint32_t site,unsigned after) {
    (void)site;
    (void)after;
}
static inline void drv_arguments(uint32_t base,const uint32_t *args,unsigned n) {
    g_esp=base-4*n;
    for (unsigned i=n;i;i--) MEM32(g_esp+4*(i-1))=args[i-1];
}
static inline void drv_dispatch(void (*child)(void),uint32_t target) {
    uint32_t parent=g_cur_func;
    g_esp-=4;
    MEM32(g_esp)=RECOMP_RETADDR;
    (void)target;
    child();
    g_cur_func=parent;
}
static inline void drv_call(uint32_t base,uint32_t site,void (*child)(void),
                           const uint32_t *args,unsigned n,unsigned drop) {
    drv_arguments(base,args,n);
    drv_boundary(site,0);
    drv_dispatch(child,0);
    drv_boundary(site,1);
    if (drop) {
        player_add(g_esp,4*drop);
        g_esp+=4*drop;
    }
}
#define DRV_CALL(frame,site,child,...) do { \
    const uint32_t arguments[]={__VA_ARGS__}; \
    const unsigned count=sizeof arguments/sizeof *arguments; \
    drv_call(frame,site,child,arguments,count,count); \
} while(0)
#define DRV_NOARGS(frame,site,child) drv_call(frame,site,child,NULL,0,0)

/* Cached service addresses are actual live registers. Calling through a
   cache never re-reads the IAT. Indirect memory calls read the selected
   slot only after recording the caller's entry snapshot. */
static inline void drv_method(uint32_t site,uint32_t addr,int cached) {
    drv_boundary(site,0);
    uint32_t target=cached?addr:drv_word(addr);
    RECOMP_ICALL_TRACE(target);
    recomp_func_t child=RECOMP_RESOLVE_SITE(target);
    if (child) drv_dispatch(child,target);
    else g_eax=0;
    drv_boundary(site,1);
}
#define DRV_TRANSFER(frame,site,addr,cached,...) do { \
    const uint32_t arguments[]={__VA_ARGS__}; \
    drv_arguments(frame,arguments,sizeof arguments/sizeof *arguments); \
    drv_method(site,addr,cached); \
} while(0)
#define DRV_SLOT(frame,site,addr,...) DRV_TRANSFER(frame,site,addr,0,__VA_ARGS__)
#define DRV_CACHED(frame,site,addr,...) DRV_TRANSFER(frame,site,addr,1,__VA_ARGS__)
#endif
