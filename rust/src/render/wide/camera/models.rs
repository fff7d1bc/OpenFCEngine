//! Draw once for the game. A second projection reuses the original pose
//! whenever all mask bytes were captured. Only a rejected sphere needs
//! a fresh pose, and the caller always receives the game's visibility.
use super::{
    BASE, BYTES, CURSOR, Camera, Columns, Display, INSTANCE, MASKS, MAX_SPLICES, ORIGINAL_LIMIT,
    STRIDE, VERTICES, WORLD_END, WORLD_START,
    depth::{self, Deck, Role, Tags},
    mesh::{self, INSTANCE_BYTES, Mesh},
    restore::Pass,
    room,
};
use crate::{
    actors::Actor,
    contacts::{ORIGIN, Shape},
    mission::level::{MODEL_CLIP, MODEL_POINTS},
    records::Records,
    render::{
        model,
        packet::{self, Packet},
        packets, projection,
        wide::Target,
    },
};
use core::{cell::Cell, ops::Range};

/// Only the live flags next to this shape identify an actor. A local
/// copy of the same word is also used by particles and menu previews.
#[derive(Clone, Copy)]
pub enum Attributes {
    Live(u32),
    Local(u32),
}
impl Attributes {
    fn value(self, r: Records<'_>) -> u32 {
        match self {
            Self::Live(key) => r.u32(key),
            Self::Local(flags) => flags,
        }
    }
    fn world(self) -> bool {
        matches!(self,Self::Live(key) if (WORLD_START..WORLD_END).contains(&key))
    }
    fn owner(self, shape: Shape) -> Option<Actor> {
        let Self::Live(key) = self else { return None };
        let actor = Actor::at(key.checked_sub(36)?)?;
        (actor.shape().key() == shape.key()).then_some(actor)
    }
}

struct Projection<'a, D> {
    display: &'a D,
    target: Target,
    columns: Option<&'a Columns>,
    failed: Cell<bool>,
}
impl<D: Display> model::Display for Projection<'_, D> {
    fn horizontal(&self, r: Records<'_>, side: i32) -> i32 {
        self.target
            .horizontal(side, projection::center(r))
            .unwrap_or_else(|| {
                self.failed.set(true);
                side
            })
    }
    fn project(&self, r: Records<'_>, points: u32, masks: u32, count: u32) {
        let capture = self
            .columns
            .map(|c| (c, masks.wrapping_sub(r.u32(MODEL_CLIP)), self.target.margin));
        self.display.project(
            r,
            points,
            masks,
            count,
            self.target.projection_margin(),
            capture,
        );
    }
}

struct Output<'a> {
    records: Records<'a>,
    tags: &'a mut Tags,
    id: u32,
    unit: bool,
    private: bool,
    failed: bool,
}
impl packets::Output for Output<'_> {
    fn room(&mut self, r: Records<'_>) -> bool {
        if self.private && !room(r, 1) {
            self.failed = true;
        }
        !self.failed
    }
    fn fan_room(&mut self, cap: u32) -> bool {
        if self.private && (!matches!(cap, 4 | 8 | 12 | 16 | 20) || !room(self.records, cap)) {
            self.failed = true;
        }
        !self.failed
    }
    fn face(&mut self, packet: Packet, depths: [i32; 4], bias: i32) {
        self.tags
            .face(self.private, self.id, self.unit, packet, depths, bias);
    }
}

#[derive(Clone, Copy)]
struct Draw {
    shape: Shape,
    attributes: Attributes,
    groups: u32,
    id: u32,
    unit: bool,
}
impl Draw {
    fn project(
        self,
        r: Records<'_>,
        view: &Projection<'_, impl Display>,
        output: &mut Output<'_>,
    ) -> bool {
        let visible = model::prepare(r, view, self.shape, || self.attributes.value(r) & 32 != 0);
        output.failed |= view.failed.get();
        if visible {
            self.submit(r, output);
        }
        visible
    }
    fn submit(self, r: Records<'_>, output: &mut Output<'_>) {
        let tinted = self.attributes.value(r) & (1 << 25) != 0;
        packets::submit(r, output, self.shape, self.groups, tinted, None);
    }
    fn pass(self, r: Records<'_>, info: Mesh, projected: bool) -> Pass {
        if self.attributes.world() || !mesh::stable(r, self.shape, info, projected) {
            Pass::Region
        } else if projected {
            Pass::Packets
        } else if info.articulated {
            Pass::Parts
        } else {
            Pass::Rigid
        }
    }
}

fn same_face(r: Records<'_>, a: u32, b: u32, corners: u32) -> bool {
    r.u32(a) == r.u32(b)
        && (0..corners).all(|i| r.u32(a + packet::XY + 4 * i) == r.u32(b + packet::XY + 4 * i))
}

impl Camera {
    /// Preserve the original stream as an ordered subsequence. Some
    /// strips were already outside the old width. Match before testing
    /// X and never accept just the first layer of a reflected surface.
    fn reflections(&self, r: Records<'_>, old: Range<u32>, new: Range<u32>) -> bool {
        if !old.is_empty() && !self.check.valid(r, old.start, old.end - old.start) {
            return false;
        }
        let width = 2 * projection::center(r);
        let command = |p| r.u8(p + packet::COMMAND);
        let layer = |p| command(p) & 0xf0 == 0x80;
        let mut next = old.start;
        let mut p = new.start;
        while p < new.end {
            let corners = u32::from(command(p) & 7);
            if !matches!(corners, 3 | 4) {
                return false;
            }
            let pair = layer(p);
            let span = if pair { 2 * STRIDE } else { STRIDE };
            if pair
                && (new.end - p < span
                    || layer(p + STRIDE)
                    || u32::from(command(p + STRIDE) & 7) != corners
                    || !same_face(r, p, p + STRIDE, corners))
            {
                return false;
            }
            let mut matched = 0;
            while matched < span
                && matched < old.end - next
                && command(next + matched) == command(p + matched)
                && same_face(r, next + matched, p + matched, corners)
            {
                matched += STRIDE;
            }
            if matched == span {
                r.copy(next, p, span as usize);
                next += span;
            } else {
                let x = |i| i32::from(r.u16(p + packet::XY + 4 * i) as i16);
                if matched != 0
                    || !((0..corners).all(|i| x(i) < 0) || (0..corners).all(|i| x(i) >= width))
                {
                    return false;
                }
                if pair {
                    r.set_u8(p + packet::BLEND, 1);
                }
            }
            p += span;
        }
        next == old.end
    }

    fn deck(&self, r: Records<'_>, actor: Actor, draw: Draw) -> Option<Deck> {
        let role = depth::role(r, actor, &self.check)?;
        let info = self
            .check
            .mesh(r, draw.shape, draw.attributes.value(r), self.used)?;
        let vertices = info.vertices;
        if !info.plain() || (matches!(role, Role::Sign) && !depth::sign(r, draw.shape, vertices)) {
            return None;
        }
        Some(Deck {
            role,
            vertices,
            height: r.u32(draw.shape.key() + ORIGIN + 4) as i32,
        })
    }

    fn auxiliary(
        &mut self,
        r: Records<'_>,
        display: &impl Display,
        draw: Draw,
        info: Mesh,
        projected: bool,
    ) -> Option<Range<u32>> {
        let saved = self.snapshot.save(r, draw.pass(r, info, projected));
        r.copy(draw.shape.key(), INSTANCE, INSTANCE_BYTES as usize);
        let copy = Draw {
            shape: Shape::at(INSTANCE),
            attributes: Attributes::Local(draw.attributes.value(r)),
            ..draw
        };
        let first = BASE + self.used * STRIDE;
        let packets = saved
            .draw(display, self.margin, || {
                if info.reflected {
                    r.clear(first, (STRIDE * info.capacity) as usize);
                }
                r.set_u32(CURSOR, first);
                r.set_u32(MODEL_CLIP, MASKS);
                let mut output = Output {
                    records: r,
                    tags: &mut self.tags,
                    id: draw.id,
                    unit: draw.unit,
                    private: true,
                    failed: false,
                };
                if projected {
                    for i in 0..info.vertices {
                        r.set_u8(MASKS + i, self.columns.clip[i as usize].get());
                    }
                    copy.submit(r, &mut output);
                } else {
                    r.set_u32(MODEL_POINTS, VERTICES);
                    let view = Projection {
                        display,
                        target: Target {
                            first: BASE,
                            margin: self.margin,
                            ..Target::default()
                        },
                        columns: None,
                        failed: Cell::new(false),
                    };
                    copy.project(r, &view, &mut output);
                }
                let end = r.u32(CURSOR);
                let valid = !output.failed
                    && (first..=BASE + BYTES).contains(&end)
                    && (end - first).is_multiple_of(STRIDE);
                valid.then_some(first..end)
            })
            .flatten();
        #[cfg(feature = "module-tests")]
        self.snapshot.model(packets.as_ref());
        packets
    }

    fn replace(
        &mut self,
        r: Records<'_>,
        display: &impl Display,
        draw: Draw,
        source: Range<u32>,
        visible: bool,
        deck: Option<Deck>,
    ) -> Option<()> {
        if source.start < self.changes[0].end
            || source.end < source.start
            || !(source.start - self.original).is_multiple_of(STRIDE)
            || !(source.end - source.start).is_multiple_of(STRIDE)
            || source.end - self.original > ORIGINAL_LIMIT * STRIDE
            || self.len == MAX_SPLICES
        {
            return None;
        }
        let info = if let Some(tag) = deck {
            Mesh {
                vertices: tag.vertices,
                capacity: 0,
                articulated: false,
                effects: false,
                reflected: false,
            }
        } else {
            self.check
                .mesh(r, draw.shape, draw.attributes.value(r), self.used)?
        };
        let vertices = info.vertices;
        let projected = visible && self.columns.captured.get() == vertices;
        if projected {
            let codes = r.u32(MODEL_CLIP);
            if !self.check.valid(r, codes, vertices)
                || !self.check.valid(r, r.u32(MODEL_POINTS), 8 * vertices)
            {
                return None;
            }
            if (0..vertices).all(|i| r.u8(codes + i) == self.columns.clip[i as usize].get()) {
                return Some(());
            }
        } else if visible && !info.plain() {
            let codes = r.u32(MODEL_CLIP);
            if !self.check.valid(r, codes, vertices) {
                return None;
            }
            if (0..vertices).all(|i| r.u8(codes + i) & 0x41 != 0) {
                return Some(());
            }
        }

        let original = (source.end - source.start) / STRIDE;
        let Some(span) = self.auxiliary(r, display, draw, info, projected) else {
            self.tags.truncate(self.used);
            return None;
        };
        let count = (span.end - span.start) / STRIDE;
        if count == 0
            || (!info.plain() && count <= original)
            || (info.reflected
                && (count > info.capacity || !self.reflections(r, source.clone(), span.clone())))
        {
            self.tags.truncate(self.used);
            return Some(());
        }
        if let Some(deck) = deck {
            let points = if projected {
                r.u32(MODEL_POINTS)
            } else {
                VERTICES
            };
            self.tags.expanded.tag(r, &self.check, span, points, deck);
        }
        let stats = &mut self.counts;
        stats.articulated = stats.articulated.wrapping_add(info.articulated.into());
        stats.with_effects = stats.with_effects.wrapping_add(info.effects.into());
        if !info.plain() {
            stats.extra_packets = stats.extra_packets.wrapping_add(count - original);
        }
        stats.models = stats.models.wrapping_add(1);
        stats.model_packets = stats.model_packets.wrapping_add(count);
        self.append(source, count);
        Some(())
    }

    fn identify(
        &mut self,
        r: Records<'_>,
        shape: Shape,
        attributes: Attributes,
        groups: u32,
    ) -> (Draw, Option<Actor>) {
        self.model_id = self.model_id.wrapping_add(1);
        let owner = attributes
            .owner(shape)
            .filter(|a| self.tags.active() && self.check.valid(r, a.key(), 40 + INSTANCE_BYTES));
        let draw = Draw {
            shape,
            attributes,
            groups,
            id: self.model_id,
            unit: owner.is_some_and(|a| depth::unit(a, r)),
        };
        (draw, owner)
    }

    /// The ordinary actor pass produced no packets for this model.
    /// Insert only the private projection and leave its cursor untouched.
    pub(super) fn additional_model(
        &mut self,
        r: Records<'_>,
        display: &impl Display,
        shape: Shape,
        attributes: Attributes,
        groups: u8,
    ) {
        if r.u32(shape.key()) == 0 || attributes.value(r) & 32 != 0 {
            return;
        }
        let (draw, owner) = self.identify(r, shape, attributes, groups.into());
        let deck = owner.and_then(|actor| self.deck(r, actor, draw));
        let cursor = r.u32(CURSOR);
        if self
            .replace(r, display, draw, cursor..cursor, false, deck)
            .is_none()
        {
            self.counts.model_skips = self.counts.model_skips.wrapping_add(1);
        }
    }

    pub fn model(
        &mut self,
        r: Records<'_>,
        display: &impl Display,
        shape: Shape,
        attributes: Attributes,
        groups: u32,
    ) -> bool {
        let begin = r.u32(CURSOR);
        let (draw, owner) = self.identify(r, shape, attributes, groups);
        self.columns.captured.set(0);
        let view = Projection {
            display,
            target: Target {
                margin: self.margin,
                ..Target::default()
            },
            columns: (self.margin != 0).then_some(&self.columns),
            failed: Cell::new(false),
        };
        let mut output = Output {
            records: r,
            tags: &mut self.tags,
            id: draw.id,
            unit: draw.unit,
            private: false,
            failed: false,
        };
        let visible = draw.project(r, &view, &mut output);
        let end = r.u32(CURSOR);
        let deck = owner.and_then(|actor| self.deck(r, actor, draw));
        if let Some(deck) = deck {
            self.tags
                .original
                .tag(r, &self.check, begin..end, r.u32(MODEL_POINTS), deck);
        }
        // Policy is fixed for this synchronous camera draw. Its final
        // width is checked again before the merged list is published.
        if self.margin != 0 && self.attempts < 128 {
            self.attempts += 1;
            if self
                .replace(r, display, draw, begin..end, visible, deck)
                .is_none()
            {
                self.counts.model_skips = self.counts.model_skips.wrapping_add(1);
            }
        }
        visible
    }
}
