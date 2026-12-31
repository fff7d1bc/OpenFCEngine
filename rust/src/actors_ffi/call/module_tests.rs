//! The standalone C callers pass a nullable payload and a separate
//! descriptor. Keep both pointer identities when forwarding a message.
use super::{
    Call, Cell, Child, Impact, Limits, Method, Packet, Payload, Seed, Setup, handler, target,
};
use crate::actors::{
    Actor,
    factory::{Link, Part, Wreck},
};
use core::mem::{align_of, offset_of, size_of};
use core::{marker::PhantomData, ptr};

#[repr(C)]
#[derive(Clone, Copy)]
union Input {
    child: *const Request,
    packet: *const Packet,
    impact: *const Impact,
    limits: *const Cell<Limits>,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub(super) struct Storage<'a> {
    payload: Input,
    setup: *const Setup,
    live: PhantomData<&'a Cell<Limits>>,
}

const _: () = {
    assert!(size_of::<Call>() == 32 && align_of::<Call>() == 8);
    assert!(offset_of!(Call, method) == 0 && offset_of!(Call, actor) == 4);
    assert!(offset_of!(Call, argument) == 8 && offset_of!(Call, extra) == 12);
    assert!(offset_of!(Call, data) == 16);

    assert!(size_of::<Storage>() == 16 && offset_of!(Storage, setup) == 8);

    assert!(size_of::<Impact>() == 12 && align_of::<Impact>() == 4);
    assert!(offset_of!(Impact, id) == 0 && offset_of!(Impact, source) == 4);
    assert!(offset_of!(Impact, amount) == 8 && offset_of!(Impact, kind) == 10);

    assert!(size_of::<Packet>() == 12 && align_of::<Packet>() == 4);
    assert!(offset_of!(Packet, id) == 0 && offset_of!(Packet, source) == 4);
    assert!(offset_of!(Packet, amount) == 8 && offset_of!(Packet, flags) == 10);
};

impl<'a> From<Payload<'a>> for Storage<'a> {
    fn from(value: Payload<'a>) -> Self {
        let mut data = Self {
            payload: Input { child: ptr::null() },
            setup: ptr::null(),
            live: PhantomData,
        };
        match value {
            Payload::Empty => (),
            Payload::Setup(setup) => data.setup = setup,
            Payload::Child(child) => data.payload.child = child,
            Payload::Packet(packet) => data.payload.packet = packet,
            Payload::Impact(impact) => data.payload.impact = impact,
            Payload::Tick(limits) => data.payload.limits = limits,
        }
        data
    }
}

impl Storage<'_> {
    pub(super) fn borrow(&self, method: Method) -> Payload<'_> {
        // SAFETY: C supplies an aligned live object for this method or
        // null. Borrow it only for the current read. In particular no
        // packet reference survives a callback that can rewrite its source.
        // Tick limits are writable, and Cell shares their representation.
        unsafe {
            match method {
                Method::Init if !self.setup.is_null() => Some(Payload::Setup(&*self.setup)),
                Method::Init => self.payload.child.as_ref().map(Payload::Child),
                Method::Tick => self.payload.limits.as_ref().map(Payload::Tick),
                Method::Packet => self.payload.packet.as_ref().map(Payload::Packet),
                Method::Impact => self.payload.impact.as_ref().map(Payload::Impact),
                _ => None,
            }
            .unwrap_or(Payload::Empty)
        }
    }
}

impl<'a> Call<'a> {
    /// SAFETY: the C request must stay live and tagged until the
    /// synchronous construction returns.
    pub(in crate::actors_ffi) unsafe fn from_local(request: *const Request) -> Self {
        Self {
            method: 2,
            actor: 0,
            argument: 0,
            extra: 0,
            data: Storage {
                payload: Input { child: request },
                setup: ptr::null(),
                live: PhantomData,
            },
        }
    }
}

#[derive(Clone, Copy)]
#[repr(C)]
union ChildData {
    owner: u32,
    part: Part,
    link: Link,
    wreck: Wreck,
    reserved: [u64; 2],
}

#[repr(C)]
pub(crate) struct Request {
    handler: u32,
    pub(in crate::actors_ffi) seed: Seed,
    payload: ChildData,
}

const _: () = {
    assert!(size_of::<Setup>() == 16 && offset_of!(Setup, definition) == 8);
    assert!(size_of::<Seed>() == 32 && offset_of!(Seed, number) == 16);
    assert!(offset_of!(Seed, kind) == 22 && offset_of!(Seed, channel) == 28);
    assert!(size_of::<Part>() == 16 && offset_of!(Part, heading) == 12);
    assert!(size_of::<Request>() == 56 && align_of::<Request>() == 8);
    assert!(offset_of!(Request, seed) == 4 && offset_of!(Request, payload) == 40);
};

impl Request {
    pub(crate) fn projectile(handler: u32, seed: Seed) -> Self {
        Self {
            handler,
            seed,
            payload: ChildData { reserved: [0; 2] },
        }
    }

    pub(in crate::actors_ffi) fn child(seed: Seed, child: Child) -> Self {
        let payload = match child {
            Child::Linked(link) => ChildData { link },
            Child::Proxy(owner) => ChildData { owner: owner.key() },
            Child::Part(part) => ChildData { part },
            Child::Remains(wreck) => ChildData { wreck },
        };
        Self {
            handler: target(child),
            seed,
            payload,
        }
    }
    pub(in crate::actors_ffi) fn handler(&self) -> u32 {
        self.handler
    }
    pub(in crate::actors_ffi) fn selected(&self, expected: u32) -> Option<Child> {
        if self.handler != expected {
            return None;
        }
        // SAFETY: C initializes only the member identified by the request
        // tag. Check the recipient before reading even one member.
        unsafe {
            match expected {
                handler::LINKED_MODEL => Some(Child::Linked(self.payload.link)),
                handler::PLAYER_PROXY => Actor::at(self.payload.owner).map(Child::Proxy),
                handler::COMPOUND_PART => Some(Child::Part(self.payload.part)),
                handler::REMAINS => Some(Child::Remains(self.payload.wreck)),
                _ => None,
            }
        }
    }
}
