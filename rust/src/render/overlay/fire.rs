//! Only admitted additive billboards can be flames. Associate them with
//! a live owner after the camera has visited every sprite and trail tip.
use super::{CELL, LightPass, Records, Vec3, lights::Queue};
use crate::{
    effects::{
        self, Bucket,
        ribbon::{self, Trail, leaf},
    },
    render::{
        effects::Light,
        packet::{BYTES, CURSOR},
    },
    sprites,
};

const LIMIT: usize = 64;
const CAPACITY: usize = 384;
const WRECK: u8 = 117;

#[derive(Clone, Copy)]
#[repr(C)]
pub(in crate::render) struct Billboard {
    pub(in crate::render) packet: u32,
    pub(in crate::render) tip: u32,
    pub(in crate::render) center: Vec3,
    pub(in crate::render) radius: i32,
}
impl Billboard {
    const EMPTY: Self = Self {
        packet: 0,
        tip: 0,
        center: [0; 3],
        radius: 0,
    };
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct FirePass {
    pub count: u32,
    pub(in crate::render) sprites: [Billboard; LIMIT],
}
impl FirePass {
    const EMPTY: Self = Self {
        count: 0,
        sprites: [Billboard::EMPTY; LIMIT],
    };
}

#[derive(Clone, Copy)]
struct Visible {
    node: u32,
    colour: u32,
    item: Billboard,
}
pub struct Fire {
    lights: Queue,
    count: usize,
    visible: [Visible; CAPACITY],
    tips: [(u32, u32); LIMIT],
    tip_count: usize,
    pass: FirePass,
    expanded: FirePass,
}

fn profile(r: Records<'_>, owner: u32) -> Option<(bool, u8)> {
    let definition = r.u32(owner + effects::DEFINITION);
    if definition == 0 {
        return None;
    }
    Some((
        r.u8(owner + effects::MODE) & effects::BANK != 0,
        r.u8(definition + 20),
    ))
}

fn flame_leaves(bank: bool, id: u8, stopped: bool) -> bool {
    if bank {
        matches!(id, 40 | 45)
    } else {
        id == WRECK && stopped
    }
}
fn plume(tip: i32, y: i32) -> i32 {
    (y.saturating_sub(tip)).clamp(0, CELL / 8)
}

impl Fire {
    pub(super) const fn new() -> Self {
        Self {
            lights: Queue::new(),
            count: 0,
            visible: [Visible {
                node: 0,
                colour: 0,
                item: Billboard::EMPTY,
            }; CAPACITY],
            tips: [(0, 0); LIMIT],
            tip_count: 0,
            pass: FirePass::EMPTY,
            expanded: FirePass::EMPTY,
        }
    }
    pub(super) fn clear(&mut self) {
        self.lights.clear();
        self.count = 0;
        self.tip_count = 0;
        self.pass.count = 0;
    }

    pub fn emit(&mut self, kind: Light, position: Vec3, extent: i32, colour: u32) {
        self.lights.emit(kind, position, extent, colour);
    }

    pub fn trail(&mut self, r: Records<'_>, owner: u32, tip: Vec3, colour: u32, first: u32) {
        let trail = Trail::at(r, owner);
        if trail.local() {
            return;
        }
        let mut rise = 0;
        if profile(r, owner) == Some((false, WRECK)) {
            let mut item = trail.head();
            // The second half of a split tip can be rejected, rewinding
            // the cursor. Only a complete pair shares the leaf's fade.
            if first != 0
                && item != 0
                && trail.has(ribbon::SPRITES)
                && trail.has(ribbon::SPLIT)
                && r.u32(CURSOR).wrapping_sub(first) == 2 * BYTES
                && self.tip_count < LIMIT
            {
                self.tips[self.tip_count] = (r.u32(item + sprites::trail::SPRITE), first);
                self.tip_count += 1;
            }
            while item != 0 && r.u8(item + leaf::STATUS) & 1 == 0 {
                let height = r.u32(item + leaf::POSITION + 4) as i32;
                rise = rise.max(plume(tip[1], height));
                if rise == CELL / 8 {
                    break;
                }
                item = r.u32(item);
            }
        }
        self.emit(Light::Trail, tip, rise, colour);
    }

    pub fn sprite(&mut self, r: Records<'_>, node: u32, row: u32, column: u32) {
        if self.count == CAPACITY {
            return;
        }
        let Some((colour, center, radius)) = sprites::draw::flame(r, node, row, column) else {
            return;
        };
        let packet = r.u32(CURSOR).saturating_sub(BYTES);
        self.visible[self.count] = Visible {
            node,
            colour,
            item: Billboard {
                packet,
                tip: 0,
                center,
                radius,
            },
        };
        self.count += 1;
    }

    fn flame(&mut self, node: u32, kind: Light, emit: bool) {
        if node == 0 {
            return;
        }
        let Some(&Visible {
            colour, mut item, ..
        }) = self.visible[..self.count].iter().find(|v| v.node == node)
        else {
            return;
        };
        if emit {
            self.emit(kind, item.center, item.radius, colour);
        }
        if item.packet != 0 && item.radius > 0 && self.pass.count < LIMIT as u32 {
            if let Some((_, tip)) = self.tips[..self.tip_count]
                .iter()
                .rfind(|(leaf, _)| *leaf == node)
            {
                item.tip = *tip;
            }
            self.pass.sprites[self.pass.count as usize] = item;
            self.pass.count += 1;
        }
    }

    fn owners(&mut self, r: Records<'_>) {
        let mut owner = Bucket::Sprite.first(r);
        while owner != 0 {
            if r.u8(owner + effects::FLAGS) & effects::DEFER == 0
                && matches!(profile(r, owner), Some((false, 191 | 192)))
            {
                self.flame(r.u32(owner + effects::AUXILIARY), Light::Burn, true);
            }
            owner = r.u32(owner);
        }
        let mut owner = Bucket::Ribbon.first(r);
        while owner != 0 {
            let trail = Trail::at(r, owner);
            if r.u8(owner + effects::FLAGS) & effects::DEFER == 0
                && trail.has(ribbon::SPRITES)
                && !trail.local()
                && let Some((bank, id)) = profile(r, owner)
            {
                // Jets follow all leaves. A live wreck already has its
                // tip light but still supplies the fade of each sprite.
                let emit = flame_leaves(bank, id, trail.has(ribbon::NO_EMISSION));
                if emit || (!bank && id == WRECK) {
                    let mut item = trail.head();
                    while item != 0 {
                        self.flame(r.u32(item + sprites::trail::SPRITE), Light::Flame, emit);
                        item = r.u32(item);
                    }
                }
            }
            owner = r.u32(owner);
        }
    }

    pub fn lights(&mut self, r: Records<'_>) -> Option<&LightPass> {
        self.lights.pulses();
        if self.count != 0 {
            self.owners(r);
            self.count = 0;
        }
        self.lights.finish(r)
    }

    pub fn billboards(
        &mut self,
        expanded: bool,
        mut address: impl FnMut(u32) -> u32,
    ) -> Option<&FirePass> {
        if self.pass.count == 0 {
            return None;
        }
        if !expanded {
            return Some(&self.pass);
        }
        self.expanded.count = self.pass.count;
        for (target, &source) in self
            .expanded
            .sprites
            .iter_mut()
            .zip(&self.pass.sprites[..self.pass.count as usize])
        {
            *target = source;
            target.packet = address(source.packet);
            if source.tip != 0 {
                target.tip = address(source.tip);
            }
        }
        Some(&self.expanded)
    }
}

#[test]
fn the_bank_and_emission_state_both_select_live_flames() {
    for id in 0..=u8::MAX {
        for stopped in [false, true] {
            assert_eq!(flame_leaves(false, id, stopped), id == 117 && stopped);
            assert_eq!(flame_leaves(true, id, stopped), id == 40 || id == 45);
        }
    }
    assert_eq!(plume(i32::MAX, i32::MIN), 0);
    assert_eq!(plume(i32::MIN, i32::MAX), 1024);
    let mut rise = 0;
    for (height, expected) in [
        (-802, 0),
        (-1, 800),
        (-2, 800),
        (0, 801),
        (222, 1023),
        (223, 1024),
    ] {
        rise = rise.max(plume(-801, height));
        assert_eq!(rise, expected);
    }
}
