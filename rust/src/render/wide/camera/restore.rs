//! Only one auxiliary producer runs at a time. Its table, basis,
//! projected points, masks, copied instance and packets are private.
//! Restore everything else it could have changed, even on a refusal.
use super::Display;
#[cfg(feature = "module-tests")]
use super::{WORLD_END, WORLD_START};
use crate::{
    mission::level::{MODEL_CLIP, MODEL_POINTS},
    records::Records,
    render::{
        model::{BASE_LIGHT, LIGHT, MATRIX_BYTES, NORMAL_DATA, TRANSFORMS, VERTEX_BASE},
        packet::CURSOR,
        packets::reflection::REFLECTION,
        terrain::material::UV_SCRATCH,
    },
    terrain::{
        level::POINTS,
        lighting::{BRIGHTNESS, CURRENT, SCROLL},
    },
};

const DATA: u32 = 0x486000;
const REGION_BYTES: usize = 0x8e000;
const _: () = {
    assert!(BASE_LIGHT - TRANSFORMS == 8 * MATRIX_BYTES);
    assert!(MODEL_POINTS - NORMAL_DATA == 256 * 8);
};

#[derive(Clone, Copy)]
pub(super) enum Pass {
    Region,
    Terrain,
    Packets,
    Rigid,
    Parts,
    Glow,
}

impl Pass {
    /// Save and restore visit the same fields in the same order.
    fn fields(self, mut field: impl FnMut(u32, usize)) {
        if matches!(self, Self::Region) {
            field(DATA, REGION_BYTES);
            return;
        }
        field(CURSOR, 4);
        match self {
            Self::Region | Self::Glow => {}
            Self::Terrain => {
                field(POINTS, 4);
                field(CURRENT, 1);
                field(BRIGHTNESS, 256);
                field(SCROLL, 2);
                field(UV_SCRATCH, 8);
            }
            Self::Packets => {
                field(MODEL_CLIP, 4);
                // Reusing the pose still lets a material choose a reflection.
                field(REFLECTION, 1);
            }
            Self::Rigid | Self::Parts => {
                field(MODEL_CLIP, 4);
                field(MODEL_POINTS, (LIGHT - MODEL_POINTS + 12) as usize);
                if matches!(self, Self::Parts) {
                    field(VERTEX_BASE, (BASE_LIGHT - VERTEX_BASE) as usize);
                    field(NORMAL_DATA, (MODEL_POINTS - NORMAL_DATA) as usize);
                } else {
                    field(
                        VERTEX_BASE,
                        (TRANSFORMS - VERTEX_BASE + MATRIX_BYTES) as usize,
                    );
                }
            }
        }
    }
}

#[cfg(feature = "module-tests")]
const WORLD_BYTES: usize = (WORLD_END - WORLD_START) as usize;

pub(super) struct Snapshot {
    data: [u8; REGION_BYTES],
    #[cfg(feature = "module-tests")]
    audit: Audit,
}

/// Keep the selected fields and their record view together until the
/// private draw ends. Scratch setup runs before observers see the pass.
#[must_use]
pub(super) struct Saved<'a, 'r> {
    snapshot: &'a mut Snapshot,
    records: Records<'r>,
    pass: Pass,
}
impl Drop for Saved<'_, '_> {
    fn drop(&mut self) {
        self.snapshot.restore(self.records, self.pass);
    }
}
impl Saved<'_, '_> {
    pub fn draw<T>(
        self,
        display: &impl Display,
        margin: u32,
        draw: impl FnOnce() -> T,
    ) -> Option<T> {
        display.begin(margin);
        let output = draw();
        // Even a refused or empty draw restores the camera before the
        // observer checks the pass. A late refusal discards the output.
        drop(self);
        display.finish().then_some(output)
    }
}

#[cfg(feature = "module-tests")]
struct Audit {
    before: [u8; WORLD_BYTES],
    after: [u8; WORLD_BYTES],
    restored: [u32; 6],
    empty: u32,
    rejected: u32,
    pub full: bool,
    enabled: bool,
}
impl Snapshot {
    pub const EMPTY: Self = Self {
        data: [0; REGION_BYTES],
        #[cfg(feature = "module-tests")]
        audit: Audit {
            before: [0; WORLD_BYTES],
            after: [0; WORLD_BYTES],
            restored: [0; 6],
            empty: 0,
            rejected: 0,
            full: false,
            enabled: false,
        },
    };
    #[cfg(feature = "module-tests")]
    pub fn configure(&mut self, full: bool) {
        self.audit.enabled = true;
        self.audit.full = full;
    }
    pub fn save<'r>(&mut self, r: Records<'r>, pass: Pass) -> Saved<'_, 'r> {
        #[cfg(feature = "module-tests")]
        let pass = {
            if self.audit.enabled {
                r.read_bytes(WORLD_START, &mut self.audit.before);
            }
            if self.audit.full && !matches!(pass, Pass::Glow) {
                Pass::Region
            } else {
                pass
            }
        };
        let mut offset = 0;
        pass.fields(|key, len| {
            r.read_bytes(key, &mut self.data[offset..offset + len]);
            offset += len;
        });
        Saved {
            snapshot: self,
            records: r,
            pass,
        }
    }
    fn restore(&mut self, r: Records<'_>, pass: Pass) {
        let mut offset = 0;
        pass.fields(|key, len| {
            r.write_bytes(key, &self.data[offset..offset + len]);
            offset += len;
        });
        #[cfg(feature = "module-tests")]
        if self.audit.enabled {
            // Independent of the transfer list. Include both ends outside
            // the broad fallback region, as well as the arena pointers.
            let audit = &mut self.audit;
            r.read_bytes(WORLD_START, &mut audit.after);
            if audit.before != audit.after {
                let i = audit
                    .before
                    .iter()
                    .zip(&audit.after)
                    .position(|(a, b)| a != b)
                    .unwrap();
                crate::log!(
                    "wide pass={} changed world {:08x} from {:02x} to {:02x}",
                    pass as u8,
                    WORLD_START + i as u32,
                    audit.before[i],
                    audit.after[i]
                );
                panic!("wide restore");
            }
            audit.restored[pass as usize] += 1;
        }
    }
    #[cfg(feature = "module-tests")]
    pub fn model(&mut self, packets: Option<&core::ops::Range<u32>>) {
        match packets {
            None => self.audit.rejected += 1,
            Some(span) if span.is_empty() => self.audit.empty += 1,
            Some(_) => {}
        }
    }
    #[cfg(feature = "module-tests")]
    pub fn report(&mut self) {
        if !self.audit.enabled {
            return;
        }
        let [region, terrain, packets, rigid, parts, glow] = self.audit.restored;
        crate::log!(
            "wide restore terrain={terrain} packets={packets} rigid={rigid} parts={parts} glow={glow} region={region} empty={} rejected={}",
            self.audit.empty,
            self.audit.rejected
        );
        self.audit.restored = [0; 6];
        self.audit.empty = 0;
        self.audit.rejected = 0;
    }
}
