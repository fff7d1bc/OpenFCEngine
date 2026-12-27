/* English release, menu sound resources 154 through 162.
   Only the owner-supplied file contains samples. Verify their combined
   digest before allowing any UI effect to play. */
#ifndef FC_MENU_SOUND_LAYOUT_H
#define FC_MENU_SOUND_LAYOUT_H

#define FC_STARTUP_ID "319164a8b104331e9334e5943bd27bd0a33d7494595b9586d20f819c0a7bf68e"
#define FC_MENU_SHA256 "f696a33885602b79f311604ee25f9f20db865674ec4c11befb2aef6ab4b9fac3"
#define FC_MENU_SOURCE_SIZE 672256

static unsigned char initial_data[19347];
static const struct { unsigned source, offset, size; } data_reads[] = {
    {0x9f314,     0,  669},
    {0x9f5e0,   669, 1751},
    {0x9fce4,  2420,  989},
    {0xa00f0,  3409, 2936},
    {0xa0c94,  6345, 1821},
    {0xa13e0,  8166, 2085},
    {0xa1c34, 10251, 2397},
    {0xa25c0, 12648,  896},
    {0xa296c, 13544, 5803},
};

#endif
