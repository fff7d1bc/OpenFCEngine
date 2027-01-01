//! Set bits in the shared voice mask mark free slots. The voice returned
//! by audio is a separate, signed identifier stored in the slot.
use super::*;

const FIRST: u32 = 4;
const STRIDE: u32 = 8;
const TIME_LEFT: u32 = 4;
const VOICE_ID: u32 = 6;

fn entry(table: u32, slot: u32) -> u32 {
    table + FIRST + STRIDE * slot
}

pub fn age_voices(r: Records<'_>, host: &impl Services, elapsed: u32) {
    let table = r.u32(AUDIO);
    let mut free = r.u32(table);
    // Decrement even unused entries up to the highest occupied slot.
    for slot in 0..(32 - free.leading_ones()) {
        let at = entry(table, slot);
        let left = r.u16(at + TIME_LEFT).wrapping_sub(elapsed as u16);
        r.set_u16(at + TIME_LEFT, left);
        let bit = 1 << slot;
        if free & bit != 0 || left as i16 >= 0 {
            continue;
        }
        let prop = r.u32(at);
        if host.priority(r.u8(at + VOICE_ID) as i8) != 0 {
            r.set_u16(at + TIME_LEFT, HZ as u16);
            continue;
        }
        // The priority callback can replace the voice ID. Detach the
        // original prop before stopping the voice now in this slot.
        r.set_u8(prop + VOICE_SLOT, u8::MAX);
        host.stop_voice(r.u8(at + VOICE_ID) as i8);
        free |= bit;
    }
    r.set_u32(table, free);
}

impl Prop {
    pub(super) fn silence(self, r: Records<'_>, host: &impl Services, table: u32) {
        let slot = r.u8(self.0 + VOICE_SLOT) as i8;
        if r.u8(self.0 + SOUND) != 0 && slot >= 0 {
            r.set_u32(table, r.u32(table) | 1_u32.wrapping_shl(slot as u32));
            host.stop_voice(r.u8(entry(table, slot as u32) + VOICE_ID) as i8);
        }
    }

    pub(super) fn play(self, r: Records<'_>, host: &impl Services) {
        let sound = r.u8(self.0 + SOUND);
        if sound == 0 {
            return;
        }
        let table = r.u32(AUDIO);
        let slot = r.u8(self.0 + VOICE_SLOT) as i8;
        if slot >= 0 {
            let at = entry(table, slot as u32);
            r.set_u16(at + TIME_LEFT, (3 * HZ) as u16);
            if r.u8(self.0 + TURN) != 0 {
                host.move_voice(r.u8(at + VOICE_ID) as i8, self.shape().center(r));
            }
            return;
        }

        let available = r.u32(table);
        if available == 0 {
            return;
        }
        let owner = 0x4000_0000 | u32::from(r.u16(self.0 + NUMBER));
        let voice = host.start_voice(sound, owner, self.shape().center(r));
        if voice < 0 {
            return;
        }
        let slot = available.trailing_zeros();
        let at = entry(table, slot);
        r.set_u32(table, available & !(1 << slot));
        r.set_u8(self.0 + VOICE_SLOT, slot as u8);
        r.set_u32(at, self.0);
        r.set_u16(at + TIME_LEFT, HZ as u16);
        r.set_u8(at + VOICE_ID, voice as u8);
    }
}
