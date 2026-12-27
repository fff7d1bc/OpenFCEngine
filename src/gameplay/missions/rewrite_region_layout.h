/* PC class 95 regions. Byte offsets are relative to the live record
   unless otherwise noted. Its link and script are 32-bit record keys. */
#ifndef FC_REWRITE_REGION_LAYOUT_H
#define FC_REWRITE_REGION_LAYOUT_H
enum {
    PC_REGION_HEAD=0x4a05ac,
    PC_REGION_X=0, PC_REGION_Y=2, PC_REGION_Z=4,           /* i16 */
    PC_REGION_ID=8,                                       /* u32 */
    PC_REGION_HALF_X=12, PC_REGION_HALF_Y=14, PC_REGION_HALF_Z=16,
    PC_REGION_FILTER=18,                                  /* i16 */
    PC_REGION_FLAGS=20, PC_REGION_PENDING=21,             /* u8 */
    PC_REGION_DELAY=22,                                   /* u16 */
    PC_REGION_SCRIPT=24, PC_REGION_ACTOR=28, PC_REGION_ACTOR_ID=32,
    PC_REGION_NEXT=36, PC_REGION_BYTES=40
};

/* The first script is on the descriptor. The remaining fields start
   four bytes before the tACT payload returned by the resource lookup.
   The authored lengths run Z, X, Y. Terrain supplies the live center Y. */
enum {
    PC_REGION_DESCRIPTOR_SCRIPT=36,
    PC_REGION_DATA_ID=0, PC_REGION_DATA_X=8, PC_REGION_DATA_Z=16,
    PC_REGION_LENGTH_Z=20, PC_REGION_LENGTH_X=22, PC_REGION_LENGTH_Y=24,
    PC_REGION_LAYER=26, PC_REGION_DATA_FLAGS=27, PC_REGION_DATA_FILTER=28
};
enum { PC_REGION_PLAYER_BLOCK=64 }; /* u32 on the player's private record */
#endif
