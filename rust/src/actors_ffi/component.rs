//! Construction can synchronously re-enter the same handler with a
//! retargeted order or loader request. Borrow the original only until
//! construction returns. All later events use the live actor record.
use super::{Actor, Call, Host, Initializer, Records, construct, enter};
use crate::{
    actors::{
        capture, class, component,
        factory::{Child, Link, Seed, Services},
        messages::Method,
        wreckage,
    },
    geometry::Vec3,
    weapons_ffi::Services as Weapons,
};

struct Build<'a>(Records<'a>, Call<'a>);

impl component::Assembly for Build<'_> {
    fn common(&self) {
        self.1.common(self.0);
    }
    fn references(&self) -> u32 {
        self.1.references(self.0)
    }
    fn base(&self, link: Link) -> u32 {
        Host.spawn(self.0, Seed::default(), Child::Linked(link))
    }
    fn second(&self) -> u32 {
        construct(self.0, &Initializer(self.1.second()))
    }
    fn ranked(&self, point: Vec3, rank: i32) -> i32 {
        Host.ranked(self.0, point, rank)
    }
    fn clip(&self, header: u32, track: u32) {
        Host.clip(self.0, header, track)
    }
}

pub(super) fn handle(r: Records<'_>, message: Call) -> u32 {
    let actor = || Actor::at(message.actor).expect("component");
    match message.kind() {
        Method::Size => return component::BYTES,
        Method::Init => {
            component::assemble(r, actor(), message.definition(r), &Build(r, message));
            return 0;
        }
        Method::Death => component::mark(r, actor()),
        Method::Release => component::release(r, actor()),
        Method::Tick => {
            component::update(
                r,
                actor(),
                message.argument,
                &Weapons::<{ cfg!(feature = "module-tests") }>,
                &wreckage::CURRENT,
            );
            return 0;
        }
        Method::Packet | Method::Contact | Method::Impact => {
            message.common(r);
            component::mirror(r, actor());
            return 0;
        }
        Method::Query => {
            if actor().class(r) == class::CAPTURE
                && let Some(contact) = Actor::at(message.argument)
            {
                capture::touch(r, actor(), contact, |program, number| {
                    crate::scripts_ffi::run(r, program, 0, number.into(), message.actor);
                });
            }
            // The capture script may have changed either link.
            return component::accepts(r, actor(), message.argument).into();
        }
        _ => {}
    }
    message.common(r)
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(super) extern "C" fn fc_aiming_component_method(message: Call) -> u32 {
    // SAFETY: initialization requests and the actor remain live for this call.
    unsafe { enter(|r| handle(r, message)) }
}
