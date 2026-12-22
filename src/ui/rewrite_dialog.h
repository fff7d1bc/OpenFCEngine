/* Check the guest resource and procedure together before forwarding any
 * callback. The IDs for Preferences, profile, legacy controls and networking
 * are handled by the host. Pause is the sole guest dialog. */
#ifndef FC_REWRITE_DIALOG_H
#define FC_REWRITE_DIALOG_H

static int fc_dialog_pair(unsigned resource,unsigned procedure) {
    switch (resource) {
        case 101: return procedure==0x402030;
        case 113: return procedure==0x402bb0;
        case 152: return procedure==0x402930;
        case 163: return procedure==0x403a50;
        case 165: return procedure==0x403670;
        case 166: return procedure==0x4040e0;
        case 167: return procedure==0x404910;
        case 168: return procedure==0x404210;
        default:  return 0;
    }
}

#endif
