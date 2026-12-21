/* PC integer and string formatter.
 * Its only remaining callers pass fixed format strings. Match the bytes
 * in writable PC memory, including the terminator, at each entry. */
#ifndef FC_REWRITE_FORMATTER_H
#define FC_REWRITE_FORMATTER_H

static int fc_format_is(uint32_t address,const char *expected) {
    for (;;) {
        unsigned char ch=(unsigned char)*expected++;
        if (MEM8(address)!=ch) return 0;
        if (!ch) return 1;
        ++address;
    }
}

#include "native_initial_labels.h"

static int fc_format_allowed(uint32_t address,int console) {
    if (console)
        return address==0x48c8f8 && fc_format_is(address,FC_GEOMETRY_CONSOLE);
    switch (address) {
    case 0x4866f4: return fc_format_is(address,"  %s");
    case 0x487420: return fc_format_is(address,"%02d");
    case 0x487428: return fc_format_is(address,"%ld");
    case 0x48742c: return fc_format_is(address,"%02ld:%02ld");
    case 0x4875cc: return fc_format_is(address,"%s\\");
    case 0x4875d0: return fc_format_is(address,"%s\\%s");
    case 0x4875d8: return fc_format_is(address,"%s\\%s%s");
    case 0x488c40: return fc_format_is(address,FC_MENU_CONNECTION);
    case 0x48b758: return fc_format_is(address,"%s: %c");
    case 0x48b760: return fc_format_is(address,"%s: %s");
    case 0x48b890: return fc_format_is(address,"L%02d");
    case 0x48b898: return fc_format_is(address,"%02ld/%02ld");
    case 0x48b8a4: return fc_format_is(address,"%03ld");
    case 0x48c8c4: return fc_format_is(address,FC_GEOMETRY_TITLE);
    default: return 0;
    }
}

#endif
