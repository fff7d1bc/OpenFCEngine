"""Build the small command target behind the engine's own pause panel."""
import struct

DIALOG_RVA = 0x11a000


def pause_template():
    # Minimal type 5 / id 166 dialog, used only to receive WM_COMMAND.
    # No player-visible text. fc_leave_mission draws and handles the panel.
    dialog = bytearray(struct.pack('<IIH4h3H', 0x80000000, 0, 4, 0,0,360,28, 0,0,0))
    for k in range(4):
        dialog.extend(bytes(-len(dialog) % 4))
        dialog.extend(struct.pack('<II4h5H', 0x50010000, 0, 6+88*k,7,82,14,
                                  0x471+k, 0xffff,0x80,0,0))
    data = b''.join(struct.pack('<14xHII', 1, tag, node)
                    for tag,node in ((5,0x80000018),(166,0x80000030),(1033,72)))
    return data + struct.pack('<4I', DIALOG_RVA+88,len(dialog),0,0) + dialog
