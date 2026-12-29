#ifndef FC_TRANSFORM_LAYOUT_H
#define FC_TRANSFORM_LAYOUT_H

/* Shared by the startup calculations and the live transform readers. */
enum {
    PC_LAMP_DIRECTION=0x48b7a8, /* three scaled words */
    PC_QUARTER_WAVE=0x48b8c8,   /* 1025 halfwords */
    PC_BEARING_KNOTS=0x48c110
};

/* Startup supplies one live transform. Actors and effects can copy just
   the nine basis words, leaving their position alone. Cameras and model
   parts also copy the three translation words. All offsets are bytes. */
enum {
    PC_MODEL_IDENTITY=0x48c158,
    PC_BASIS_WORDS=9, PC_BASIS_BYTES=4*PC_BASIS_WORDS,
    PC_MATRIX_X=PC_BASIS_BYTES, PC_MATRIX_Y=40, PC_MATRIX_Z=44, PC_MATRIX_BYTES=48
};
#endif
