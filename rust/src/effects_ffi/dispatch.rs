//! An effect and its attachment have different handlers. Only the
//! generator prepares the owner before processing its message.
use super::{Host, Message, common, prepare, world};
use crate::{
    actors_ffi::fragments, effects::ribbon::Trail, records::Records, sprites_ffi,
    weapons::area::ribbon::Kind,
};

pub(crate) enum Target {
    Ring,
    Cloud,
    Sprite,
    Fragment,
    Glow,
    Strand,
    Ribbon,
    Point,
    Chain,
}

pub(crate) fn route(
    handler: u32,
    message: Message,
    call: impl FnOnce(Target, Message) -> u32,
) -> u32 {
    let target = match handler {
        1 => Target::Ring,
        2 => Target::Cloud,
        3 => Target::Sprite,
        4 => Target::Fragment,
        5 => Target::Glow,
        6 => Target::Strand,
        7 => Target::Ribbon,
        8 => Target::Point,
        9 => Target::Chain,
        _ => return 0,
    };
    call(target, message)
}

impl Target {
    // The caller holds any optional placement through the synchronous
    // fragment launch. No other handler follows the borrowed pointer.
    #[inline(always)]
    pub(crate) unsafe fn deliver(self, r: Records<'_>, message: Message) -> u32 {
        if !matches!(self, Self::Point | Self::Chain) {
            prepare(r, message);
        }
        let Message { owner, method, .. } = message;
        let reply = match self {
            Self::Ring => world(r).ring_method(owner, method),
            Self::Cloud => world(r).cloud_method(owner, method),
            Self::Sprite => return sprites_ffi::message(r, message),
            // SAFETY: the placement is borrowed for this call only.
            Self::Fragment => return unsafe { fragments::message(r, message) },
            Self::Glow => world(r).glow_method(owner, method),
            Self::Strand => world(r).strand_method(owner, method),
            Self::Ribbon => Trail::at(r, owner).message(&Host(r), method),
            Self::Point => return message.attachment(r, Kind::Point),
            Self::Chain => return message.attachment(r, Kind::Chain),
        };
        reply.unwrap_or_else(|| common(r, message))
    }
}

#[cfg(not(feature = "module-tests"))]
pub(crate) unsafe fn dispatch(r: Records<'_>, handler: u32, message: Message) -> u32 {
    // SAFETY: the current request or notification owns the placement.
    route(handler, message, |target, message| unsafe {
        target.deliver(r, message)
    })
}
