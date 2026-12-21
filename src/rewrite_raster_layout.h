/* Software polygon handoff. A packet holds screen coordinates in a
   packed array. The triangle walker instead consumes 32-byte vertices
   with sign-extended X/Y, four unsigned levels and scaled float U/V.
   Preserve the two intervening words when reusing the work area. */
#ifndef FC_REWRITE_RASTER_LAYOUT_H
#define FC_REWRITE_RASTER_LAYOUT_H

enum {
    FC_RASTER_PIXELS=0x48cca4, FC_RASTER_PALETTE=0x48cca8,
    FC_RASTER_VERTICES=0x511d40,
    FC_RASTER_X=0, FC_RASTER_Y=4,
    FC_RASTER_LEVEL=16, FC_RASTER_RED=18, FC_RASTER_GREEN=20, FC_RASTER_BLUE=22,
    FC_RASTER_U=24, FC_RASTER_V=28, FC_RASTER_VERTEX_BYTES=32
};

/* Both edges start with the row count, X and a floating X step.
   The left edge also carries six per-row steps followed by six starts.
   Raster setup fills these words before the span workers consume them. */
enum {
    FC_EDGE_X=4, FC_EDGE_DX=8, FC_RIGHT_BYTES=12,
    FC_EDGE_DU=12, FC_EDGE_DV=16, FC_EDGE_DLEVEL=20,
    FC_EDGE_DRED=24, FC_EDGE_DGREEN=28, FC_EDGE_DBLUE=32,
    FC_EDGE_U=36, FC_EDGE_V=40, FC_EDGE_LEVEL=44,
    FC_EDGE_RED=48, FC_EDGE_GREEN=52, FC_EDGE_BLUE=56, FC_LEFT_BYTES=60
};

#endif
