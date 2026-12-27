#ifndef FC_TRAIL_LAYOUT_H
#define FC_TRAIL_LAYOUT_H

/* Ribbons and thick strands share these projection lists. A clipped
   vertex keeps the offsets from the preceding pass. */
enum {
    PC_TRAIL_CLIP=0x50e080, PC_TRAIL_Y=0x50e0c0,
    PC_TRAIL_POINTS=0x50e120, PC_TRAIL_X=0x50e280
};
#endif
