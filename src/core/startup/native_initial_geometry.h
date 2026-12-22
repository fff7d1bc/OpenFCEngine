#ifndef FC_NATIVE_INITIAL_GEOMETRY_H
#define FC_NATIVE_INITIAL_GEOMETRY_H

#include <math.h>
#include <stdint.h>
#include <string.h>

#include "native_initial_labels.h"

/* The caller provides a zeroed, little-endian 32-bit address space based at
   0x400000. Use byte addressing even for naturally aligned guest words. */
static inline unsigned char *fc_geo_at(unsigned char *image, unsigned address) {
    return image + (address - 0x400000u);
}
static inline void fc_geo_word(unsigned char *image, unsigned address, uint32_t value) {
    memcpy(fc_geo_at(image, address), &value, sizeof value);
}
static inline void fc_geo_half(unsigned char *image, unsigned address, uint16_t value) {
    memcpy(fc_geo_at(image, address), &value, sizeof value);
}

/* Each bearing chord spans 1/16 of the slope range. Exact atan samples
   would give a worst interpolation error above 0.018 degrees. The PC
   chords stay within 0.01 degrees. The corrections below are measured
   from sub-step heading results in units of 2^-32 turns, before the
   consumer drops eight fractional bits. */
static inline void fc_geo_bearings(unsigned char *image) {
    const double units = 2147483648.0 / 3.14159265358979323846;
    static const struct {
        unsigned rise, run;
        int32_t correction;
    } measured[] = {
        { 1,16, -66790}, { 1, 8, +64582}, { 3,16, -27800},
        { 1, 4, +64315}, { 5,16, +38931}, { 3, 8,+100148},
        { 7,16,+113013}, { 1, 2,+110746}, { 9,16,+109226},
        { 5, 8,+112459}, {11,16,+113777}, { 3, 4,+106415},
        {13,16, +87659}, { 7, 8, +66493}, {15,16,+117673}
    };
    for (unsigned i = 0; i < sizeof measured / sizeof *measured; ++i) {
        double ratio = (double)measured[i].rise / measured[i].run;
        int32_t ideal = (int32_t)(atan(ratio) * units + 0.5);
        unsigned sample = 16 * measured[i].rise / measured[i].run;
        fc_geo_word(image, 0x48c110 + 4 * sample, (uint32_t)(ideal + measured[i].correction));
    }
    fc_geo_word(image, 0x48c150, 1u << 29); /* atan(1) is one eighth of a turn */
}

static inline void fc_geo_math(unsigned char *image) {
    /* World light is the unit vector parallel to (2,4,1), in 16.16. */
    const double unit = 65536.0 / sqrt(21.0);
    fc_geo_word(image, 0x48b7a8, (uint32_t)(2 * unit + 0.5));
    fc_geo_word(image, 0x48b7ac, (uint32_t)(4 * unit + 0.5));
    fc_geo_word(image, 0x48b7b0, (uint32_t)(unit + 0.5));

    /* A turn has 4096 phases. Round to Q15 before the consumer doubles the
       sample. Cosine indexes the same quarter backwards, including phase 0. */
    const double quarter = 1.57079632679489661923;
    for (unsigned phase = 0; phase <= 1024; ++phase) {
        double y = sin(quarter * phase / 1024);
        fc_geo_half(image, 0x48b8c8 + 2 * phase, (uint16_t)(32768 * y + 0.5));
    }

    /* Preserve adjacency. Signed bearing ratios can address the end of the
       wave, these binary fractions and the first words of the transform. */
    for (unsigned bit = 1; bit <= 16; ++bit) {
        uint32_t fraction = (1000000000u + (1u << (bit - 1))) >> bit;
        fc_geo_word(image, 0x48c0cc + 4 * bit, fraction);
    }
    fc_geo_bearings(image);
    *fc_geo_at(image, 0x48c154) = 1; /* legacy texture filter */
    for (unsigned axis = 0; axis < 3; ++axis)
        fc_geo_word(image, 0x48c158 + 16 * axis, 1u << 16); /* 3x3 identity */

    /* Highest set bit for each nonzero byte. The score for zero is zero. */
    unsigned char *magnitude = fc_geo_at(image, 0x48c188);
    for (unsigned n = 2; n < 256; ++n)
        magnitude[n] = (unsigned char)(1 + magnitude[n / 2]);
}

/* A camera record starts with two signed angles in a 4096-unit turn,
   then a base height and XYZ offsets. The first nine base heights get
   recalculated during player reset. Entry 18 is outside that loop. */
static inline void fc_geo_camera(unsigned char *image, unsigned slot, int yaw,
                                 unsigned pitch, int height, int lift, int depth) {
    unsigned record = 0x48c2a8 + 20 * slot;
    fc_geo_half(image, record, (uint16_t)yaw);
    fc_geo_half(image, record + 2, (uint16_t)pitch);
    fc_geo_word(image, record + 4, (uint32_t)height);
    fc_geo_word(image, record + 12, (uint32_t)lift);
    fc_geo_word(image, record + 16, (uint32_t)depth);
}

static inline unsigned fc_geo_choices(unsigned char *image, unsigned slot, unsigned tag,
                                      int first, int second, int third, int fourth) {
    /* The leading tag does not specify the list length. The reader starts
       at byte one and advances through candidates until a negative entry. */
    unsigned address = 0x48c428 + 8 * slot;
    unsigned char *p = fc_geo_at(image, address);
    p[0] = (unsigned char)tag;
    p[1] = (unsigned char)first;
    p[2] = (unsigned char)second;
    p[3] = (unsigned char)third;
    p[4] = (unsigned char)fourth;
    memset(p + 5, 0xff, 3);
    return address;
}

static inline void fc_geo_mode(unsigned char *image, unsigned mode, unsigned list, unsigned flags) {
    unsigned address = 0x48c468 + 8 * mode;
    fc_geo_word(image, address, list);
    fc_geo_word(image, address + 4, flags);
}

static inline void fc_geo_views(unsigned char *image) {
    enum { step = 512, unit = 4096, follow = 330, auto_height = -1 };
    fc_geo_camera(image, 0, 0, follow, auto_height, 4 * unit, 0);
    fc_geo_camera(image, 1, 0, follow + 200, auto_height, 0, 2 * unit);
    fc_geo_camera(image, 2, 0, follow + 600, auto_height, 4 * unit, 2 * unit);
    fc_geo_camera(image, 3, 2 * step, follow, auto_height, 4 * unit, 2 * unit);
    fc_geo_camera(image, 4, 6 * step, follow, auto_height, 4 * unit, 2 * unit);
    fc_geo_camera(image, 5, 0, follow + 100, 0, 5 * unit, 0);
    fc_geo_camera(image, 6, step, follow, auto_height, 4 * unit, 2 * unit);
    fc_geo_camera(image, 7, 7 * step, follow, auto_height, 4 * unit, 2 * unit);
    fc_geo_camera(image, 8, 4 * step, follow, auto_height, 4 * unit, 2 * unit);

    /* Each special group turns by a quarter at a time. The last steep
       view keeps its signed yaw, even though seven steps face the same way. */
    for (unsigned q = 0; q < 4; ++q) {
        int yaw = (int)(1 + 2 * q) * step;
        fc_geo_camera(image, 9 + q, (yaw + 2 * step) % (8 * step), step, 11 * unit, 0, 0);
        fc_geo_camera(image, 13 + q, q == 3 ? -step : yaw, step + step / 2, 9 * unit, 0, 0);
    }
    fc_geo_camera(image, 17, 0, step, 11 * unit, 0, 0);
    fc_geo_camera(image, 18, 0, 255, auto_height, 11 * unit / 2, 0);

    enum { rise = 1, fixed_yaw = 2, probe = 4, region = 8, end = -1 };
    unsigned normal = fc_geo_choices(image, 0, 3, 0, 1, 2, end);
    unsigned high = fc_geo_choices(image, 1, 3, 18, 0, 1, 2);
    fc_geo_choices(image, 2, 3, 2, end, end, end);
    unsigned close = fc_geo_choices(image, 3, 3, 5, 2, end, end);
    unsigned left = fc_geo_choices(image, 4, 4, 6, 5, 2, end);
    unsigned right = fc_geo_choices(image, 5, 4, 7, 5, 2, end);
    unsigned behind = fc_geo_choices(image, 6, 4, 8, 5, 2, end);
    unsigned raised = fc_geo_choices(image, 7, 4, 1, 5, 2, end);
    for (unsigned i = 0; i < 4; ++i)
        fc_geo_mode(image, i, normal, probe | i);
    fc_geo_mode(image, 4, close, probe);
    fc_geo_mode(image, 5, high, region);
    fc_geo_mode(image, 6, high, region | fixed_yaw);
    /* Preserve the additional profiles past the seven ordinary modes. */
    for (unsigned i = 0; i < 2; ++i) {
        unsigned flags = probe | rise | (i ? fixed_yaw : 0);
        fc_geo_mode(image, 7 + i, left, flags);
        fc_geo_mode(image, 9 + i, right, flags);
        fc_geo_mode(image, 11 + i, normal, flags);
    }
    fc_geo_mode(image, 13, behind, probe | rise);
    fc_geo_mode(image, 14, raised, probe | rise);
}

static inline void fc_geo_surface_damage(unsigned char *image) {
    /* Surface tags 6..15 for walking and hovering. -1 is the fatal hit
       sentinel. Zero skips the damage callback. Tags 14 and 15 both chip
       one point. These cells also border the one-based camera policies. */
    for (unsigned hover = 0; hover < 2; ++hover) {
        unsigned char *cost = fc_geo_at(image, 0x48c290 + 10 * hover);
        for (unsigned stronger = 0; stronger < 2; ++stronger) {
            unsigned light = 8u << stronger, heavy = 2 * light;
            cost[stronger] = (unsigned char)heavy;
            cost[2 + stronger] = (unsigned char)(hover ? light : heavy);
            cost[4 + stronger] = (unsigned char)(hover ? light : 0xff);
            cost[6 + stronger] = (unsigned char)(hover ? 0 : light);
            cost[8 + stronger] = 1;
        }
    }
}

static inline void fc_geo_xy(unsigned char *image, unsigned address, int x, int y) {
    fc_geo_half(image, address, (uint16_t)x);
    fc_geo_half(image, address + 2, (uint16_t)y);
}
static inline void fc_geo_color(unsigned char *image, unsigned address,
                                unsigned r, unsigned g, unsigned b) {
    fc_geo_word(image, address, (r << 8) | (g << 16) | (b << 24));
}
static inline void fc_geo_bounds(unsigned char *image, unsigned address,
                                 unsigned left, unsigned top, unsigned right, unsigned bottom) {
    fc_geo_word(image, address, left | (top << 8) | (right << 16) | (bottom << 24));
}
static inline void fc_geo_ribbon(unsigned char *image, unsigned frame, unsigned sheet,
                                 unsigned u, unsigned v, unsigned width, unsigned height) {
    unsigned record = 0x48c568 + 20 * frame;
    fc_geo_word(image, record, sheet);
    fc_geo_word(image, record + 4, u);
    fc_geo_word(image, record + 8, v);
    fc_geo_word(image, record + 12, width);
    fc_geo_word(image, record + 16, height);
}

static inline void fc_geo_effects(unsigned char *image) {
    /* The proxy glows start red. The two sockets share a live tint word. */
    fc_geo_color(image, 0x48c4e0, 127, 0, 0);
    unsigned char *sockets = fc_geo_at(image, 0x48c4e4);
    sockets[0] = 1;
    sockets[1] = 2;

    /* Seven XZ points (signed halfwords, Y and pad zero) for the other
       player's direction arrow. Four shaft corners precede its triangle. */
    enum { half_width = 64, reach = 2 * half_width };
    for (unsigned corner = 0; corner < 4; ++corner) {
        unsigned p = 0x48c4e8 + 8 * corner;
        int x = (corner == 1 || corner == 2) ? half_width : -half_width;
        fc_geo_half(image, p, (uint16_t)x);
        if (corner >= 2) fc_geo_half(image, p + 4, (uint16_t)-reach);
    }
    fc_geo_half(image, 0x48c508, (uint16_t)-reach);
    fc_geo_half(image, 0x48c514, reach);
    fc_geo_half(image, 0x48c518, reach);

    /* The beam has two independent endpoint colours and widths. The draw
       code overwrites its starting UV rectangle with a random flash frame. */
    for (unsigned end = 0; end < 2; ++end) {
        fc_geo_color(image, 0x48c520 + 4 * end, 127, 127, 127);
        fc_geo_word(image, 0x48c528 + 4 * end, 64);
    }
    fc_geo_bounds(image, 0x48c530, 207, 177, 226, 240);
    fc_geo_word(image, 0x48c534, 9); /* texture sheet */
    fc_geo_word(image, 0x48c538, 3); /* beam flags */
    fc_geo_bounds(image, 0x48c540, 215, 22, 227, 52);
    fc_geo_bounds(image, 0x48c544, 229, 22, 240, 52);
    fc_geo_bounds(image, 0x48c548, 242, 22, 254, 52);

    /* Static trail and four equal-width animation frames on the next atlas. */
    fc_geo_ribbon(image, 0, 9, 144, 84, 19, 64);
    for (unsigned frame = 0; frame < 4; ++frame)
        fc_geo_ribbon(image, 1 + frame, 8, 25 * frame, 167, 25, 43);
    fc_geo_color(image, 0x48c854, 255, 8, 8);   /* alternate hit */
    fc_geo_color(image, 0x48c858, 12, 255, 12); /* normal hit */
}

static inline void fc_geo_radar_rect(unsigned char *image, unsigned slot, int x, int y,
                                     int width, int height) {
    unsigned p = 0x48c5e0 + 8 * slot;
    fc_geo_xy(image, p, x, y);
    fc_geo_xy(image, p + 4, width, height);
}
static inline void fc_geo_display(unsigned char *image) {
    enum { full = 300, pixels = 96 };
    fc_geo_word(image, 0x48c550, full);
    fc_geo_word(image, 0x48c554, full);
    fc_geo_word(image, 0x48c558, (pixels << 16) / full);
    fc_geo_word(image, 0x48c55c, full / 3);
    unsigned char *state = fc_geo_at(image, 0x48c560);
    state[0] = 2;  /* above the warning threshold */
    state[2] = 20; /* preserved by health updates */
    state[3] = 14; /* event parameter */

    enum { radius = 30, tip = 6, half = 3 };
    fc_geo_xy(image, 0x48c5d0, radius - tip, -half);
    fc_geo_xy(image, 0x48c5d4, radius, 0);
    fc_geo_xy(image, 0x48c5d8, radius - tip, half);

    /* Flat radar border in half-resolution coordinates. The two vertical
       edges exclude the horizontal edges. The fifth packet fills the centre. */
    enum { edge = 2, side = 2 * (radius - edge), inside = side - 2, last = edge + side - 1 };
    fc_geo_radar_rect(image, 0, edge, edge, side, 1);
    fc_geo_radar_rect(image, 1, edge, last, side, 1);
    fc_geo_radar_rect(image, 2, edge, edge + 1, 1, inside);
    fc_geo_radar_rect(image, 3, last, edge + 1, 1, inside);
    fc_geo_radar_rect(image, 4, edge + 1, edge + 1, inside, inside);
    *fc_geo_at(image, 0x48c838) = 'P'; /* tactical player marker */
}

/* The map stores a mesh number. Every mesh addresses four height samples
   in a 17 x 17 grid with three layers per point. A closing copy of the
   first vertex marks a triangle, even on an edge-on view. */
typedef struct {
    unsigned char *corners;
    unsigned char *classes;
} FcGeoMeshes;
enum FcGeoFace {
    FC_GEO_SUM_LOW, FC_GEO_SUM_HIGH, FC_GEO_Y_HIGH, FC_GEO_X_HIGH, FC_GEO_QUAD,
    FC_GEO_SUM_A, FC_GEO_SUM_B, FC_GEO_DIFF_A, FC_GEO_DIFF_B,
    FC_GEO_X_A, FC_GEO_X_B, FC_GEO_Z_A, FC_GEO_Z_B,
    FC_GEO_SUM_WALL, FC_GEO_DIFF_WALL, FC_GEO_X_WALL, FC_GEO_Z_WALL
};
enum FcGeoPlane { FC_GEO_TOP, FC_GEO_Z, FC_GEO_X, FC_GEO_SUM, FC_GEO_DIFF };
enum FcGeoCorner { FC_GEO_NW, FC_GEO_NE, FC_GEO_SW, FC_GEO_SE };

static inline unsigned fc_geo_corner(unsigned corner, unsigned layer) {
    unsigned x = corner & 1, z = corner >> 1;
    return layer + 3 * (x + 17 * z);
}
static inline void fc_geo_face(FcGeoMeshes *m, unsigned kind, unsigned cut,
                               unsigned a, unsigned b, unsigned c, unsigned d) {
    *m->corners++ = (unsigned char)a;
    *m->corners++ = (unsigned char)b;
    *m->corners++ = (unsigned char)c;
    *m->corners++ = (unsigned char)d;
    *m->classes++ = (unsigned char)((kind << 3) | cut);
}
static inline void fc_geo_tri(FcGeoMeshes *m, unsigned kind, unsigned cut,
                              unsigned a, unsigned b, unsigned c) {
    fc_geo_face(m, kind, cut, a, b, c, a);
}

/* For a split tile, encode both halves in the order used by its mesh IDs.
   Ground pairs differ by one low bit in the shape number. */
static inline void fc_geo_surface(FcGeoMeshes *m, unsigned raised, unsigned first) {
    for (unsigned layer = 0; layer < (raised ? 2u : 3u); ++layer) {
        unsigned v[4];
        for (unsigned i = 0; i < 4; ++i)
            v[i] = fc_geo_corner(i, layer + ((raised >> i) & 1));
        unsigned nw = v[FC_GEO_NW], ne = v[FC_GEO_NE];
        unsigned sw = v[FC_GEO_SW], se = v[FC_GEO_SE];
        if (first == FC_GEO_QUAD) {
            fc_geo_face(m, first, FC_GEO_TOP, nw, ne, se, sw);
            continue;
        }
        for (unsigned half = 0; half < 2; ++half) {
            unsigned kind = first ^ half;
            switch (kind) {
            case FC_GEO_SUM_LOW:  fc_geo_tri(m, kind, FC_GEO_TOP, nw, ne, sw); break;
            case FC_GEO_SUM_HIGH: fc_geo_tri(m, kind, FC_GEO_TOP, ne, se, sw); break;
            case FC_GEO_Y_HIGH:   fc_geo_tri(m, kind, FC_GEO_TOP, nw, se, sw); break;
            case FC_GEO_X_HIGH:   fc_geo_tri(m, kind, FC_GEO_TOP, nw, ne, se); break;
            }
        }
    }
}

/* Side walls cover each adjacent pair of layers. X+Z reverses the winding.
   The map numbers the two possible diagonals in opposite order on Z and X-Z. */
static inline void fc_geo_wall(FcGeoMeshes *m, unsigned plane, unsigned side,
                               unsigned a, unsigned b) {
    unsigned start = plane == FC_GEO_Z || plane == FC_GEO_DIFF;
    for (unsigned diagonal = 0; diagonal < 2; ++diagonal) {
        for (unsigned layer = 0; layer < 2; ++layer) {
            unsigned low_a = fc_geo_corner(a, layer), high_a = low_a + 1;
            unsigned low_b = fc_geo_corner(b, layer), high_b = low_b + 1;
            if (plane == FC_GEO_SUM) {
                if (start == diagonal) {
                    fc_geo_tri(m, side + 1, plane, low_a, low_b, high_b);
                    fc_geo_tri(m, side, plane, low_a, high_b, high_a);
                } else {
                    fc_geo_tri(m, side, plane, low_a, low_b, high_a);
                    fc_geo_tri(m, side + 1, plane, high_a, low_b, high_b);
                }
            } else if (start == diagonal) {
                fc_geo_tri(m, side, plane, low_a, high_a, low_b);
                fc_geo_tri(m, side + 1, plane, high_a, high_b, low_b);
            } else {
                fc_geo_tri(m, side + 1, plane, low_a, high_b, low_b);
                fc_geo_tri(m, side, plane, low_a, high_a, high_b);
            }
        }
    }
}
static inline void fc_geo_boundary(FcGeoMeshes *m, unsigned plane, unsigned kind,
                                   unsigned a, unsigned b, unsigned layer) {
    unsigned low_a = fc_geo_corner(a, layer), low_b = fc_geo_corner(b, layer);
    fc_geo_face(m, kind, plane, low_a, low_a + 1, low_b + 1, low_b);
}
static inline void fc_geo_terrain(unsigned char *image) {
    FcGeoMeshes m = {fc_geo_at(image, 0x48c608), fc_geo_at(image, 0x48c7c8)};
    enum {
        nw = 1 << FC_GEO_NW, ne = 1 << FC_GEO_NE, sw = 1 << FC_GEO_SW, se = 1 << FC_GEO_SE,
        north = nw | ne, south = sw | se, east = ne | se, west = nw | sw, flat = 0
    };
    /* Meshes 0..59 are triangles. The four saddle profiles use diagonal
       pairs of raised corners. Meshes 60..70 span whole tiles. */
    fc_geo_surface(&m, flat, FC_GEO_SUM_HIGH);
    fc_geo_surface(&m, flat, FC_GEO_Y_HIGH);
    fc_geo_surface(&m, north, FC_GEO_Y_HIGH);
    fc_geo_surface(&m, north, FC_GEO_SUM_HIGH);
    fc_geo_surface(&m, south, FC_GEO_X_HIGH);
    fc_geo_surface(&m, south, FC_GEO_SUM_LOW);
    fc_geo_surface(&m, east, FC_GEO_Y_HIGH);
    fc_geo_surface(&m, east, FC_GEO_SUM_LOW);
    fc_geo_surface(&m, west, FC_GEO_SUM_HIGH);
    fc_geo_surface(&m, west, FC_GEO_X_HIGH);
    fc_geo_surface(&m, ne | sw, FC_GEO_SUM_HIGH);
    fc_geo_surface(&m, nw | se, FC_GEO_Y_HIGH);
    fc_geo_surface(&m, nw | se, FC_GEO_SUM_LOW);
    fc_geo_surface(&m, ne | sw, FC_GEO_Y_HIGH);
    fc_geo_surface(&m, north, FC_GEO_QUAD);
    fc_geo_surface(&m, south, FC_GEO_QUAD);
    fc_geo_surface(&m, east, FC_GEO_QUAD);
    fc_geo_surface(&m, west, FC_GEO_QUAD);
    fc_geo_surface(&m, flat, FC_GEO_QUAD);

    /* 32 wall triangles followed by 8 unsplit walls. */
    fc_geo_wall(&m, FC_GEO_X, FC_GEO_X_A, FC_GEO_NW, FC_GEO_SW);
    fc_geo_wall(&m, FC_GEO_Z, FC_GEO_Z_A, FC_GEO_NW, FC_GEO_NE);
    fc_geo_wall(&m, FC_GEO_SUM, FC_GEO_SUM_A, FC_GEO_SW, FC_GEO_NE);
    fc_geo_wall(&m, FC_GEO_DIFF, FC_GEO_DIFF_A, FC_GEO_NW, FC_GEO_SE);
    for (unsigned layer = 0; layer < 2; ++layer)
        fc_geo_boundary(&m, FC_GEO_SUM, FC_GEO_SUM_WALL, FC_GEO_SW, FC_GEO_NE, layer);
    for (unsigned layer = 0; layer < 2; ++layer)
        fc_geo_boundary(&m, FC_GEO_DIFF, FC_GEO_DIFF_WALL, FC_GEO_NW, FC_GEO_SE, layer);
    for (unsigned layer = 0; layer < 2; ++layer) {
        fc_geo_boundary(&m, FC_GEO_X, FC_GEO_X_WALL, FC_GEO_NW, FC_GEO_SW, layer);
        fc_geo_boundary(&m, FC_GEO_Z, FC_GEO_Z_WALL, FC_GEO_NW, FC_GEO_NE, layer);
    }
}
/* Use the PC mode names in the HUD. The fixed slots and lookup order
   are independent of the camera position and movement rules. */
static inline void fc_geo_captions(unsigned char *image) {
#define FC_GEO_TEXT(address, capacity, text) do { \
        _Static_assert(sizeof(text) <= (capacity), "caption exceeds slot"); \
        memcpy(fc_geo_at(image, address), text, sizeof(text)); \
    } while (0)
#define FC_GEO_NOTICE(mode, address, capacity, text) do { \
        fc_geo_word(image, 0x48b7e0 + 4 * (mode), address); \
        FC_GEO_TEXT(address, capacity, text); \
    } while (0)
    FC_GEO_NOTICE(0, 0x48b880, 16, "Standard Camera");
    FC_GEO_NOTICE(1, 0x48b870, 16, "Close-Up Camera");
    FC_GEO_NOTICE(2, 0x48b858, 24, "Standard Side Camera");
    FC_GEO_NOTICE(3, 0x48b840, 24, "Close-Up Side Camera");
    FC_GEO_NOTICE(4, 0x48b834, 12, "Sky Camera");
    FC_GEO_NOTICE(5, 0x48b81c, 24, "Crowd Control Camera");
    FC_GEO_NOTICE(6, 0x48b800, 28, "Crowd Control Side Camera");
    fc_geo_word(image, 0x48b7fc, 0x48b7e0);
    FC_GEO_TEXT(0x48c8c4, 21, FC_GEOMETRY_TITLE);
    FC_GEO_TEXT(0x48c8f8, 35, FC_GEOMETRY_CONSOLE);
    FC_GEO_TEXT(0x48c924, 54, "Insert the Future Cop LAPD CD, then select OK.");
    FC_GEO_TEXT(0x48c95c, 4, "Ace"); /* fallback session name */
#undef FC_GEO_NOTICE
#undef FC_GEO_TEXT
}

/* Device, status and display fields sharing the geometry block. */
static inline void fc_geo_settings(unsigned char *image) {
    *fc_geo_at(image, 0x48b7b4) = 100; /* audio prefix counter */
    memcpy(fc_geo_at(image, 0x48b7b8), "Primary", sizeof "Primary");
    memcpy(fc_geo_at(image, 0x48b7c0), "Direct", sizeof "Direct");
    fc_geo_word(image, 0x48b7c8, 1); /* first voice serial */
    /* Two pairs of feedback signals are suppressed in the other view. */
    for (unsigned channel = 0; channel < 2; ++channel) {
        fc_geo_word(image, 0x48b7d0 + 4 * channel, 7 + channel);
        fc_geo_word(image, 0x48b7d8 + 4 * channel, 13 + channel);
    }

    fc_geo_captions(image);
    memcpy(fc_geo_at(image, 0x48b890), "L%02d", sizeof "L%02d");
    memcpy(fc_geo_at(image, 0x48b898), "%02ld/%02ld", sizeof "%02ld/%02ld");
    memcpy(fc_geo_at(image, 0x48b8a4), "%03ld", sizeof "%03ld");

    fc_geo_word(image, 0x48c83c, 1); /* old driver starts suspended */
    fc_geo_word(image, 0x48c890, UINT32_MAX); /* no display selected */
    fc_geo_word(image, 0x48c894, UINT32_MAX); /* window colour / movie sentinel */
    memcpy(fc_geo_at(image, 0x48c8a0), "Legal_e.bmp", sizeof "Legal_e.bmp");
    memcpy(fc_geo_at(image, 0x48c8ac), "intro.mpg", sizeof "intro.mpg");
    memcpy(fc_geo_at(image, 0x48c8b8), "ea_logo.mpg", sizeof "ea_logo.mpg");
    memcpy(fc_geo_at(image, 0x48c8dc), "%sa.dll", sizeof "%sa.dll");
    memcpy(fc_geo_at(image, 0x48c8e4), "3Dfx", sizeof "3Dfx");
    memcpy(fc_geo_at(image, 0x48c8ec), "credits.mpg", sizeof "credits.mpg");
    memcpy(fc_geo_at(image, 0x48c91c), "slim", sizeof "slim"); /* initial archive */
}

static inline void fc_init_geometry(unsigned char *image) {
    fc_geo_math(image);
    fc_geo_word(image, 0x48c288, 0x89696798u); /* initial random seed */
    fc_geo_surface_damage(image);
    fc_geo_views(image);
    fc_geo_effects(image);
    fc_geo_display(image);
    fc_geo_terrain(image);
    fc_geo_settings(image);
}

#endif
