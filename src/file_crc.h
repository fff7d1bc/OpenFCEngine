#ifndef FC_FILE_CRC_H
#define FC_FILE_CRC_H

#include <stddef.h>
#include <stdint.h>

/* Profiles, replay rows and the cleanup ledger all use CRC-32/ISO-HDLC.
   The caller supplies the exact bytes on disk, including any zeroed
   checksum field. A replay row excludes its prefix and trailing newline. */
static inline uint32_t fc_file_crc32(const void *data,size_t size){
    /* Each entry advances its index four steps with the reflected
       polynomial 0xedb88320. The low nibble goes first. */
    static const uint32_t step[16]={
        0x00000000u,0x1db71064u,0x3b6e20c8u,0x26d930acu,
        0x76dc4190u,0x6b6b51f4u,0x4db26158u,0x5005713cu,
        0xedb88320u,0xf00f9344u,0xd6d6a3e8u,0xcb61b38cu,
        0x9b64c2b0u,0x86d3d2d4u,0xa00ae278u,0xbdbdf21cu
    };
    const unsigned char *p=data;
    uint32_t crc=UINT32_MAX;
    while(size--){
        crc^=*p++;
        crc=(crc>>4)^step[crc&15u];
        crc=(crc>>4)^step[crc&15u];
    }
    return ~crc;
}

#endif
