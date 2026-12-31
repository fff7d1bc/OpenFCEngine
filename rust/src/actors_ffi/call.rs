//! Actor messages are synchronous. A forwarded message can outlive neither
//! its payload nor the current release pass. A queued command stores keys only.
use crate::{
    actors::{
        Actor,
        active::{Event, Limits},
        factory::{Child, Seed, Setup},
        handler,
        messages::Method,
    },
    damage::Packet,
    weapons::area::Impact,
};
use core::cell::Cell;

#[cfg(feature = "module-tests")]
mod module_tests;
#[cfg(feature = "module-tests")]
pub(crate) use module_tests::Request;
#[cfg(feature = "module-tests")]
use module_tests::Storage;

fn target(child: Child) -> u32 {
    match child {
        Child::Linked(_) => handler::LINKED_MODEL,
        Child::Part(_) => handler::COMPOUND_PART,
        Child::Proxy(_) => handler::PLAYER_PROXY,
        Child::Remains(_) => handler::REMAINS,
    }
}

/// A runtime child has exactly one handler. Derive it from the value
/// instead of storing a second tag that can disagree during forwarding.
#[cfg(not(feature = "module-tests"))]
pub(crate) struct Request {
    pub(super) seed: Seed,
    child: Child,
}

#[cfg(not(feature = "module-tests"))]
impl Request {
    pub(super) fn child(seed: Seed, child: Child) -> Self {
        Self { seed, child }
    }
    pub(super) fn handler(&self) -> u32 {
        target(self.child)
    }
    pub(super) fn selected(&self, expected: u32) -> Option<Child> {
        (self.handler() == expected).then_some(self.child)
    }
}

#[cfg(not(feature = "module-tests"))]
type Storage<'a> = Payload<'a>;

/// A loaded definition and a runtime child are two distinct forms of
/// initialization. A scheduled order uses just its key in argument.
#[derive(Clone, Copy)]
enum Payload<'a> {
    Empty,
    Setup(&'a Setup),
    Child(&'a Request),
    Packet(&'a Packet),
    Impact(&'a Impact),
    Tick(&'a Cell<Limits>),
}

#[derive(Clone, Copy)]
#[cfg_attr(feature = "module-tests", repr(C))]
pub(crate) struct Call<'a> {
    method: u32,
    pub(super) actor: u32,
    pub(super) argument: u32,
    pub(super) extra: u32,
    data: Storage<'a>,
}

impl<'a> Call<'a> {
    fn new(method: u32, actor: u32, argument: u32, extra: u32) -> Self {
        Self::borrow(method, actor, argument, extra, Payload::Empty)
    }

    fn borrow(method: u32, actor: u32, argument: u32, extra: u32, data: Payload<'a>) -> Self {
        #[cfg(feature = "module-tests")]
        let data = Storage::from(data);
        Self {
            method,
            actor,
            argument,
            extra,
            data,
        }
    }

    // Size and order requests can be built before allocation. The scheduler
    // binds the actor when it delivers the initialization message.
    pub(super) fn size() -> Self {
        Self::new(1, 0, 0, 0)
    }

    pub(super) fn init(order: u32) -> Self {
        Self::new(2, 0, order, 0)
    }

    pub(super) fn draw(actor: Actor) -> Self {
        Self::new(3, actor.key(), 0, 0)
    }

    pub(super) fn release(actor: Actor) -> Self {
        Self::new(5, actor.key(), 0, 0)
    }

    pub(super) fn query(actor: Actor, other: Actor, extra: u32) -> Self {
        Self::new(10, actor.key(), other.key(), extra)
    }

    pub(super) fn contact(actor: Actor, other: Actor, extra: u32) -> Self {
        Self::new(11, actor.key(), other.key(), extra)
    }

    pub(super) fn read(actor: Actor, field: u32) -> Self {
        Self::new(12, actor.key(), field, 0)
    }

    pub(super) fn heading(actor: Actor) -> Self {
        Self::new(15, actor.key(), 0, 0)
    }

    pub(super) fn color(actor: Actor) -> Self {
        Self::new(16, actor.key(), 0, 0)
    }

    pub(super) fn load(setup: &'a Setup) -> Self {
        Self::borrow(2, 0, 0, 0, Payload::Setup(setup))
    }

    pub(super) fn child(actor: Actor, request: &'a Request) -> Self {
        Self::borrow(2, actor.key(), 0, 0, Payload::Child(request))
    }

    pub(super) fn damage(actor: Actor, packet: &'a Packet) -> Self {
        Self::borrow(9, actor.key(), 0, 0, Payload::Packet(packet))
    }

    pub(super) fn hit(actor: Actor, impact: &'a Impact) -> Self {
        Self::borrow(14, actor.key(), 0, 0, Payload::Impact(impact))
    }

    /// Forwarding may revisit the same pass during a callback. Share the
    /// cell, and copy a value only when a receiver actually reads it.
    pub(super) fn event(actor: Actor, event: Event, limits: Option<&'a mut Limits>) -> Self {
        let data = match limits {
            Some(pair) if Method::from(event.method) == Method::Tick => {
                Payload::Tick(Cell::from_mut(pair))
            }
            _ => Payload::Empty,
        };
        Self::borrow(event.method, actor.key(), event.argument, event.extra, data)
    }

    pub(super) fn for_actor(self, actor: u32) -> Self {
        Self { actor, ..self }
    }

    /// Forward the exact selector, including unrecognized words and both
    /// idle selectors. Only the receiver interprets its meaning.
    pub(super) fn selector(self) -> u32 {
        self.method
    }

    pub(super) fn kind(self) -> Method {
        self.selector().into()
    }

    /// Check the method before consulting even a fixture pointer. A tick
    /// without limits and an initializer without a request are both valid.
    fn payload(&self, expected: Method) -> Payload<'_> {
        if self.kind() != expected {
            return Payload::Empty;
        }
        #[cfg(feature = "module-tests")]
        return self.data.borrow(expected);
        #[cfg(not(feature = "module-tests"))]
        self.data
    }

    pub(super) fn request(&self) -> Option<&Request> {
        match self.payload(Method::Init) {
            Payload::Child(request) => Some(request),
            _ => None,
        }
    }

    pub(super) fn setup_record(self) -> Option<Setup> {
        match self.payload(Method::Init) {
            Payload::Setup(setup) => Some(*setup),
            _ => None,
        }
    }

    /// A second component reuses the loaded definition or the live order
    /// key. It never inherits a runtime child or the first actor's key.
    pub(super) fn second(self) -> Self {
        if matches!(self.payload(Method::Init), Payload::Setup(_)) {
            return Self {
                actor: 0,
                argument: 0,
                extra: 0,
                ..self
            };
        }
        Self::init(self.argument)
    }

    pub(super) fn packet(&self) -> Option<Packet> {
        match self.payload(Method::Packet) {
            Payload::Packet(packet) => Some(*packet),
            _ => None,
        }
    }

    /// Damage runs a script between the ordinary and player passes.
    /// Keep the call, never a borrow of a C packet, across that script.
    pub(super) fn packet_reader(&self) -> Option<impl Fn() -> Packet + '_> {
        let Payload::Packet(_) = self.payload(Method::Packet) else {
            return None;
        };
        Some(|| self.packet().expect("packet address fixed for delivery"))
    }

    pub(super) fn impact(&self) -> Option<Impact> {
        match self.payload(Method::Impact) {
            Payload::Impact(impact) => Some(*impact),
            _ => None,
        }
    }

    pub(super) fn limits(&self) -> Option<&Cell<Limits>> {
        match self.payload(Method::Tick) {
            Payload::Tick(limits) => Some(limits),
            _ => None,
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::actors::{factory::Wreck, patrol::Order};

    fn actor(key: u32) -> Actor {
        Actor::at(key).unwrap()
    }

    #[test]
    fn outgoing_methods_keep_their_full_arguments() {
        let a = actor(0x10);
        let b = actor(0x20);
        let extra = 0xff00_0001;
        for (call, kind, key, argument, value) in [
            (Call::size(), Method::Size, 0, 0, 0),
            (Call::init(extra), Method::Init, 0, extra, 0),
            (Call::draw(a), Method::Draw, a.key(), 0, 0),
            (Call::release(a), Method::Release, a.key(), 0, 0),
            (
                Call::query(a, b, extra),
                Method::Query,
                a.key(),
                b.key(),
                extra,
            ),
            (
                Call::contact(a, b, extra),
                Method::Contact,
                a.key(),
                b.key(),
                extra,
            ),
            (Call::read(a, extra), Method::Read, a.key(), extra, 0),
            (Call::heading(a), Method::Heading, a.key(), 0, 0),
            (Call::color(a), Method::Color, a.key(), 0, 0),
        ] {
            assert_eq!(
                (call.kind(), call.actor, call.argument, call.extra),
                (kind, key, argument, value)
            );
        }
    }

    #[test]
    fn loaded_definition_is_reused_but_runtime_child_is_not() {
        let setup = Setup {
            handler: handler::LINKED_MODEL,
            references: 0x12,
            definition: 0x44,
            hooks: 0x60,
        };
        let call = Call::load(&setup).for_actor(7);
        let second = call.second();
        assert_eq!((second.actor, second.argument, second.extra), (0, 0, 0));
        assert_eq!(second.setup_record().unwrap().hooks, 0x60);
        assert!(second.request().is_none());
        let order = Call::new(2, 7, 0x1234, 7).second();
        assert_eq!((order.actor, order.argument, order.extra), (0, 0x1234, 0));
        assert!(order.setup_record().is_none());

        let wreck = Child::Remains(Wreck {
            model: 31,
            pose: 0x88,
        });
        let request = Request::child(Seed::default(), wreck);
        let call = Call::child(actor(7), &request);
        let current = call.request().unwrap();
        assert!(core::ptr::eq(current, &request));
        assert_eq!(current.seed.number, 0);
        assert!(matches!(
            current.selected(handler::REMAINS),
            Some(Child::Remains(Wreck { pose: 0x88, .. }))
        ));
        assert!(current.selected(handler::COMPOUND_PART).is_none());
        assert!(call.second().request().is_none());
    }

    #[test]
    fn forwarding_preserves_the_hit_kind_and_the_recipient_is_local() {
        let unknown = Call::new(0x80000007, 4, 0, 0).for_actor(9);
        assert_eq!(unknown.kind(), Method::Unknown);
        assert_eq!(unknown.selector(), 0x80000007);
        let packet = Packet {
            id: 2,
            source: 8,
            amount: 12,
            flags: 1,
        };
        let original = Call::damage(actor(4), &packet);
        let forwarded = original.for_actor(9);
        assert_eq!((original.actor, forwarded.actor), (4, 9));
        assert_eq!(forwarded.packet_reader().unwrap()().source, 8);
        assert!(forwarded.impact().is_none() && forwarded.limits().is_none());

        let impact = Impact {
            id: 7,
            source: 5,
            amount: 11,
            kind: 2,
        };
        let call = Call::hit(actor(2), &impact);
        assert_eq!(call.for_actor(3).impact().unwrap().amount, 11);
        assert!(call.packet_reader().is_none());
        assert!(Call::new(9, 4, 0, 0).packet_reader().is_none());
        assert!(Call::new(14, 4, 0, 0).impact().is_none());
    }

    #[test]
    fn a_forwarded_tick_updates_the_original_release_pass() {
        let mut pass = Limits::default();
        let original = Call::event(actor(1), Event::tick(3), Some(&mut pass));
        let next = original.for_actor(2);
        next.limits().unwrap().set(Limits::vehicle(0));
        assert_eq!(original.limits().unwrap().get(), Limits::vehicle(0));
        let mut limits = original.limits().unwrap().get();
        limits.patrol(Order::Resume);
        original.limits().unwrap().set(limits);
        assert_eq!(next.limits().unwrap().get(), limits);
        assert_eq!(pass, limits);
        assert!(
            Call::event(actor(1), Event::tick(3), None)
                .limits()
                .is_none()
        );
    }
}
