//! Typed profile values. The format is older than several current choices.
//! Decode old layouts here, leaving the installed record untouched until Save.
use super::{
    Error, Result,
    record::{Kind, Record},
};

const UNUSED: u8 = u8::MAX;
const ACTIONS: u8 = 10;
const OLD_TILT: usize = 9;
const STICK_OFF: u8 = 4;
const CLASSIC: u8 = 0;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[repr(C)]
#[derive(Default)]
pub struct Pad {
    pub binding: [u8; 12],
    pub deadzone: u8,
    pub left: u8,
    pub right: u8,
}
impl Pad {
    /// Button presets keep the draft stick assignments and dead zone.
    /// Both place Map on a deliberate right-stick click.
    pub const PRESETS: [Self; 2] = [
        Self {
            binding: [0, 1, 2, 9, 4, 5, 6, 7, 8, UNUSED, UNUSED, 3],
            ..Self::LEGACY
        },
        Self {
            binding: [2, 6, 7, 1, 0, 9, 4, 5, 8, UNUSED, UNUSED, 3],
            ..Self::LEGACY
        },
    ];
    const LEGACY: Self = Self {
        binding: [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, UNUSED, UNUSED],
        deadzone: 25,
        left: CLASSIC,
        right: STICK_OFF,
    };
    pub fn unbound(self) -> Option<u16> {
        if !(10..=40).contains(&self.deadzone)
            || !self.deadzone.is_multiple_of(5)
            || self.left > STICK_OFF
            || self.right > STICK_OFF
            || self.right != STICK_OFF && self.binding[OLD_TILT] != UNUSED
        {
            return None;
        }
        let mut missing = (1u16 << ACTIONS) - 1;
        for action in self.binding {
            if action == UNUSED {
                continue;
            }
            if action >= ACTIONS || missing & (1 << action) == 0 {
                return None;
            }
            missing &= !(1 << action);
        }
        Some(missing)
    }

    fn encode(self, direct: i32) -> Result<Payload> {
        if !matches!(direct, 0 | 1) {
            return Err(Error::Invalid);
        }
        let missing = self.unbound().ok_or(Error::Invalid)?;
        let mut bytes = [0; 18];
        bytes[0] = direct as u8;
        bytes[1] = self.deadzone;
        bytes[2..14].copy_from_slice(&self.binding);
        bytes[14..16].copy_from_slice(&missing.to_le_bytes());
        bytes[16] = self.left;
        bytes[17] = self.right;
        // The layout is as short as its oldest compatible reader expects.
        let n = if self.left != CLASSIC || self.right != STICK_OFF {
            18
        } else if missing != 0 {
            16
        } else if self.binding[10..] == [UNUSED; 2] {
            12
        } else {
            14
        };
        Ok(Payload::new(Kind::Controller, &bytes[..n]))
    }

    fn decode(bytes: &[u8]) -> Result<Value> {
        if !matches!(bytes.len(), 1 | 12 | 14 | 16 | 18) || bytes[0] > 1 {
            return Err(Error::Unsupported);
        }
        let mut pad = Self::LEGACY;
        if bytes.len() > 1 {
            pad.deadzone = bytes[1];
            let end = bytes.len().min(14);
            pad.binding[..end - 2].copy_from_slice(&bytes[2..end]);
        }
        if bytes.len() == 18 {
            pad.left = bytes[16];
            pad.right = bytes[17];
        }
        let mask = if bytes.len() >= 16 {
            u16::from_le_bytes([bytes[14], bytes[15]])
        } else {
            0
        };
        if pad.unbound() != Some(mask) || (mask == 0 && bytes.len() == 16) {
            return Err(Error::Unsupported);
        }
        Ok(Value::Controller(bytes[0] as i32, pad))
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[repr(C)]
#[derive(Default)]
pub struct Camera {
    pub start: u8,
    pub cycle: u8,
    pub mission: u8,
    pub last: u8,
}
impl Camera {
    pub const ORIGINAL: Self = Self {
        start: 0,
        cycle: 127,
        mission: 1,
        last: 0,
    };
    pub fn valid(self) -> bool {
        self.start <= 7 && matches!(self.cycle, 1..=127) && self.mission <= 1 && self.last < 7
    }
}

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
#[repr(C)]
pub struct Window {
    pub x: i32,
    pub y: i32,
    pub width: i32,
    pub height: i32,
    pub requested_w: i32,
    pub requested_h: i32,
}
impl Window {
    pub fn valid(self) -> bool {
        (-131072..=131072).contains(&self.x)
            && (-131072..=131072).contains(&self.y)
            && (320..=32768).contains(&self.width)
            && (240..=32768).contains(&self.height)
            && (640..=3840).contains(&self.requested_w)
            && (480..=2160).contains(&self.requested_h)
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Value {
    Display(i32, i32, i32),
    Audio(i32, i32),
    Recording(i32),
    Scene(i32, i32),
    Presentation(i32, i32),
    Window(Window),
    Controller(i32, Pad),
    Upscaling(i32),
    Details(i32),
    Mix(i32, i32),
    Visuals(i32),
    Camera([Camera; 2]),
}
pub struct Payload {
    pub kind: Kind,
    bytes: [u8; 24],
    size: usize,
}
impl Payload {
    fn new(kind: Kind, data: &[u8]) -> Self {
        let mut bytes = [0; 24];
        bytes[..data.len()].copy_from_slice(data);
        Self {
            kind,
            bytes,
            size: data.len(),
        }
    }
    pub fn record(&self, time: u64) -> Record {
        Record::encode(self.kind, 0, time, &self.bytes[..self.size])
    }
}
// Profile storage and the camera preview share these presentation bits.
pub(crate) const HUD: i32 = 1 << 1;
pub(crate) const SHADOW: i32 = 1 << 2;
pub(crate) const SMOOTH: i32 = 1 << 3;
pub(crate) const AA: i32 = 1 << 4;
pub(crate) const GLOW: i32 = 1 << 10;
const OLD_BYPASS: i32 = 1 << 11;
pub(crate) const DYNAMIC: i32 = 1 << 12;
pub(crate) const LIGHTS: i32 = GLOW | DYNAMIC;
const WATER: i32 = 1 << 16;
pub(crate) const ACTORS: i32 = 1 << 13;
pub(crate) const BARRIERS: i32 = 1 << 14;
pub(crate) const FIRE: i32 = 1 << 15;
pub(crate) const SURFACES: i32 = ACTORS | BARRIERS | FIRE;
pub(crate) const FLASH: i32 = 1 << 18;
pub(crate) const BRIGHTNESS: i32 = 15 << 20;
pub(crate) const MATERIALS: i32 = LIGHTS | SURFACES | BRIGHTNESS;

/// Direct colour is a diagnostic control outside the saved user modes.
pub(crate) fn user_texture(mode: i32) -> bool {
    matches!(mode, 0 | 2..=4)
}

impl Value {
    pub fn encode(self) -> Result<Payload> {
        use Value::*;
        let payload = match self {
            Display(mode @ 0..=2, scale @ 0..=4, bars @ 0..=1) => {
                Payload::new(Kind::Display, &[mode as u8, scale as u8, bars as u8])
            }
            Audio(fx @ 0..=127, music @ 0..=127) => {
                Payload::new(Kind::Audio, &[fx as u8, music as u8])
            }
            Recording(mode @ 0..=2) => Payload::new(Kind::Recording, &[mode as u8]),
            Scene(height @ 0..=3, aspect @ 0..=2) => {
                Payload::new(Kind::Scene, &[height as u8, aspect as u8])
            }
            Presentation(look @ 0..=31, pad @ 0..=1) => {
                Payload::new(Kind::Presentation, &[look as u8, pad as u8])
            }
            Mix(speech @ 0..=200, limiter @ 0..=1) => {
                Payload::new(Kind::Mix, &[speech as u8, limiter as u8])
            }
            Upscaling(mode) if user_texture(mode) => Payload::new(Kind::Upscaling, &[mode as u8]),
            Details(bits) if bits & !LIGHTS == 0 => {
                Payload::new(Kind::Details, &[(bits >> 5) as u8])
            }
            Visuals(bits)
                if bits & !(SURFACES | FLASH | BRIGHTNESS) == 0
                    && (bits & BRIGHTNESS) >> 20 <= 8 =>
            {
                Payload::new(Kind::Visuals, &bits.to_le_bytes())
            }
            Controller(method, layout) => return layout.encode(method),
            Camera(both) if both.iter().all(|c| c.valid()) => {
                let mut out = [0; 8];
                for (bytes, c) in out.as_chunks_mut::<4>().0.iter_mut().zip(both) {
                    bytes.copy_from_slice(&[c.start, c.cycle, c.mission, c.last]);
                }
                Payload::new(Kind::Camera, &out)
            }
            Window(rect) if rect.valid() => {
                let mut out = [0; 24];
                let coords = [
                    rect.x,
                    rect.y,
                    rect.width,
                    rect.height,
                    rect.requested_w,
                    rect.requested_h,
                ];
                for (bytes, i) in out.as_chunks_mut::<4>().0.iter_mut().zip(coords) {
                    bytes.copy_from_slice(&i.to_le_bytes());
                }
                Payload::new(Kind::Window, &out)
            }
            _ => return Err(Error::Invalid),
        };
        Ok(payload)
    }

    pub fn decode(kind: Kind, record: &Record) -> Result<Self> {
        let (_, b) = record.decode(kind, 0)?;
        let v = |index: usize| i32::from(b[index]);
        let word = |i: usize| i32::from_le_bytes(b[4 * i..4 * i + 4].try_into().unwrap());
        let value = match kind {
            Kind::Display => Self::Display(v(0), v(1), v(2)),
            Kind::Audio => Self::Audio(v(0), v(1)),
            Kind::Recording => Self::Recording(v(0)),
            Kind::Scene => Self::Scene(v(0), v(1)),
            Kind::Presentation => Self::Presentation(v(0), v(1)),
            Kind::Mix => Self::Mix(v(0), v(1)),
            // A retired trial used 5 for a variant of the 4x mode.
            Kind::Upscaling => Self::Upscaling(if v(0) == 5 { 3 } else { v(0) }),
            Kind::Details => {
                let flags = v(0) << 5;
                // Older profiles used the lower bits for experimental
                // effects and a bypass bit for a nonempty group.
                let lights = if flags & DYNAMIC != 0 {
                    flags
                } else if flags == OLD_BYPASS {
                    return Err(Error::Unsupported);
                } else if flags & OLD_BYPASS != 0 {
                    0
                } else {
                    flags & GLOW
                };
                Self::Details(lights)
            }
            Kind::Visuals => Self::Visuals(word(0) & !WATER),
            Kind::Controller => return Pad::decode(b),
            Kind::Camera => Self::Camera(core::array::from_fn(|i| Camera {
                start: b[i * 4],
                cycle: b[i * 4 + 1],
                mission: b[i * 4 + 2],
                last: b[i * 4 + 3],
            })),
            Kind::Window => Self::Window(Window {
                x: word(0),
                y: word(1),
                width: word(2),
                height: word(3),
                requested_w: word(4),
                requested_h: word(5),
            }),
            Kind::Progress => return Err(Error::Invalid),
        };
        // Apply exactly the same bounds to loaded and newly chosen values.
        value.encode().map_err(|_| Error::Unsupported)?;
        Ok(value)
    }
}
