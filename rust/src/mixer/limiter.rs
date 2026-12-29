//! Delay the audible signal by 64 output frames while leaving source
//! cursors on the device clock. A shared gain preserves stereo direction.
const LOOKAHEAD: usize = 64;

pub struct Limiter {
    delay: [[f32; 2]; LOOKAHEAD],
    gains: [f32; LOOKAHEAD],
    sum: f64,
    gain: f32,
    next: usize,
    active: bool,
}
impl Limiter {
    pub const fn new() -> Self {
        Self {
            delay: [[0.0; 2]; LOOKAHEAD],
            gains: [1.0; LOOKAHEAD],
            sum: LOOKAHEAD as f64,
            gain: 1.0,
            next: 0,
            active: false,
        }
    }
    fn push(&mut self, input: [f32; 2]) -> [f32; 2] {
        let peak = input[0].abs().max(input[1].abs());
        let target = if peak > 0.975 { 0.975 / peak } else { 1.0 };
        // About 6 dB of recovery per 48 ms. The next 64 targets soften
        // the attack before playback reaches a peak.
        self.gain = target.min(self.gain + self.gain / 3072.0);
        let slot = self.next;
        let output = core::mem::replace(&mut self.delay[slot], input);
        self.sum += f64::from(self.gain) - f64::from(self.gains[slot]);
        self.gains[slot] = self.gain;
        self.next = (slot + 1) % LOOKAHEAD;
        let gain = (self.sum / LOOKAHEAD as f64) as f32;
        output.map(|x| x * gain)
    }
    pub fn pack(&mut self, input: &[[f32; 2]], out: &mut [[i16; 2]], active: bool, reset: bool) {
        if active && (reset || !self.active) {
            *self = Self::new();
        }
        self.active = active;
        for (&frame, pcm) in input.iter().zip(out) {
            let frame = if self.active { self.push(frame) } else { frame };
            // Saturating conversion truncates toward zero on both channels.
            *pcm = frame.map(|sample| (sample * 32767.0) as i16);
        }
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn linked_attack_and_reset_discard_the_old_tail() {
        let mut p = Limiter::new();
        for _ in 0..LOOKAHEAD {
            assert_eq!(p.push([0.25, -0.125]), [0.0; 2]);
        }
        let mut last = 1.0;
        for i in 0..LOOKAHEAD {
            let [l, r] = p.push(if i == 0 { [6.0, -1.5] } else { [0.0; 2] });
            assert_eq!(l, -2.0 * r);
            let gain = l * 4.0;
            assert!(gain <= last && last - gain <= 1.0 / LOOKAHEAD as f32);
            last = gain;
        }
        let [l, r] = p.push([0.0; 2]);
        assert!(l > 0.95 && l < 1.0 && l == -4.0 * r);
        p.push([-14.0, 0.0]);
        let mut output = [[0; 2]; LOOKAHEAD];
        p.pack(&[[0.0, -0.2]; LOOKAHEAD], &mut output, true, true);
        assert_eq!(output, [[0; 2]; LOOKAHEAD]);
        assert_eq!(p.push([0.0; 2]), [0.0, -0.2]);
    }
    #[test]
    fn limiting_is_independent_of_device_block_boundaries() {
        let frames = 19500;
        let mut input = vec![[0.0; 2]; frames];
        for (i, frame) in input.iter_mut().enumerate() {
            frame[0] = 0.5
                * match i {
                    0..250 => 0.4,
                    250..1200 => 11.0,
                    1200..2000 => -7.0,
                    _ => 0.235,
                };
            frame[1] = 0.5
                * match i {
                    0..900 => -0.5,
                    900..1600 => 13.0,
                    1600..2080 => -8.0,
                    _ => -0.45,
                };
        }
        let mut original = vec![[0; 2]; frames];
        let mut one = original.clone();
        let mut pieces = original.clone();
        let mut p = Limiter::new();
        p.pack(&input, &mut original, false, false);
        assert_eq!((original[250][0], original[2000][1]), (i16::MAX, i16::MIN));
        p.pack(&input, &mut one, true, false);
        let mut at = 0;
        while at < frames {
            let end = (at + at % 197 + 1).min(frames);
            p.pack(&input[at..end], &mut pieces[at..end], true, at == 0);
            at = end;
        }
        assert_eq!(one, pieces);
        let mut p = Limiter::new();
        for (index, frame) in input.into_iter().enumerate() {
            let out = p.push(frame);
            assert!(out[0].abs() < 1.0 && out[1].abs() < 1.0);
            assert_eq!(out.map(|x| (x * 32767.0) as i16), one[index]);
            if index >= LOOKAHEAD && !(250..=12000).contains(&index) {
                assert_eq!(one[index], original[index - LOOKAHEAD]);
            }
        }
        assert_eq!(p.gain, 1.0);
        assert_eq!(p.sum, LOOKAHEAD as f64);
    }
}
