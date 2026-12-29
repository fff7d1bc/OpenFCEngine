//! Run the real encounter logic with synchronous callbacks chosen by the
//! test. The mission tick fixture can still replace the whole stage.
use crate::{
    actors::Actor,
    records::{Records, enter},
    regions,
};

struct Visits {
    draw: extern "C" fn() -> u32,
    contact: extern "C" fn(u32, u32) -> i32,
    release: extern "C" fn(u32),
}

impl regions::Encounters for Visits {
    fn draw(&self) -> u32 {
        (self.draw)()
    }
    fn contact(&self, _: Records<'_>, region: u32, actor: Actor) -> bool {
        (self.contact)(region, actor.key()) != 0
    }
    fn release(&self, region: u32) {
        (self.release)(region)
    }
}

#[unsafe(no_mangle)]
extern "C" fn fc_test_update_regions(
    elapsed: u32,
    draw: extern "C" fn() -> u32,
    contact: extern "C" fn(u32, u32) -> i32,
    release: extern "C" fn(u32),
) {
    // SAFETY: the fixture keeps its records and callbacks active through the update.
    unsafe {
        enter(|r| {
            regions::update(
                r,
                elapsed,
                &Visits {
                    draw,
                    contact,
                    release,
                },
            )
        })
    }
}

#[unsafe(no_mangle)]
extern "C" fn fc_test_region_contact(
    region: u32,
    actor: u32,
    run: extern "C" fn(u32, u32, u32, u32) -> u32,
    retire: extern "C" fn(u32),
) -> i32 {
    // SAFETY: both records are mapped before the fixture requests a visit.
    unsafe {
        enter(|r| {
            regions::contact(
                r,
                region,
                Actor::at(actor).unwrap(),
                |script, number| {
                    run(script, 0, number, 0);
                },
                |actor| retire(actor.key()),
            )
            .into()
        })
    }
}

#[unsafe(no_mangle)]
extern "C" fn real_region_message(id: u32, command: u32, value: u32) {
    // SAFETY: the fixture installs a linked list before issuing commands.
    unsafe { enter(|r| regions::message(r, id, command, value)) }
}
