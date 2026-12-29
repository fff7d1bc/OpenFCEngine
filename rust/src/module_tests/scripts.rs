//! Most caller tests only observe program submissions. The script,
//! schedule and objective fixtures also run the real interpreter.
use crate::{
    records::{Records, enter},
    scripts::{self, Recipient},
};

pub(crate) fn run(_: Records<'_>, program: u32, event: u32, initial: u32, owner: u32) -> u32 {
    unsafe extern "C" {
        fn fc_run_expression(program: u32, event: u32, initial: u32, owner: u32) -> u32;
    }
    // SAFETY: the linked caller owns this synchronous test double.
    unsafe { fc_run_expression(program, event, initial, owner) }
}

#[derive(Clone, Copy)]
#[repr(C)]
struct Queries {
    draw: extern "C" fn() -> u32,
    speech: extern "C" fn(u32, u32, i32, i32) -> u32,
    query: extern "C" fn(u32, u32, u32) -> u32,
    send: extern "C" fn(u32, u32, u32, u32),
}

impl scripts::Services for Option<Queries> {
    fn draw(&self) -> u32 {
        (self.expect("unexpected draw").draw)()
    }
    fn speech(&self, key: u32, owner: Option<u32>, priority: bool) -> u32 {
        (self.expect("unexpected speech").speech)(
            key,
            owner.unwrap_or_default(),
            owner.is_some().into(),
            priority.into(),
        )
    }
    fn query(&self, number: u32, owner: u32, field: u32) -> u32 {
        (self.expect("unexpected query").query)(number, owner, field)
    }
    fn send(&self, to: Recipient, command: u32, value: u32) {
        use Recipient::*;
        let (kind, key) = match to {
            Owner(key) => (0, key),
            Number(key) => (1, key),
            Group(key) => (2, key),
            Team(key) => (3, key),
            Graph(key) => (4, key),
            Spawn(key) => (5, key),
            SpawnGroup(key) => (6, key),
            Prop(key) => (7, key),
        };
        (self.expect("unexpected command").send)(kind, key, command, value)
    }
}

#[unsafe(no_mangle)]
unsafe extern "C" fn fc_test_program_run(
    program: u32,
    event: u32,
    initial: u32,
    owner: u32,
    hooks: *const Queries,
) -> u32 {
    // SAFETY: the caller keeps its records and optional table live for
    // this call. Copy the hooks before any synchronous reentry.
    let host = unsafe { hooks.as_ref() }.copied();
    unsafe { enter(|r| scripts::run(r, &host, program, event, initial, owner)) }
}

// SAFETY: these fixtures supply the live schedule and roster.
#[unsafe(no_mangle)]
extern "C" fn fc_test_rule_uses(row: u32, command: u32, uses: u32) {
    unsafe { enter(|r| crate::schedule::set_uses(r, row, command, uses)) }
}

#[unsafe(no_mangle)]
extern "C" fn fc_test_attribute(number: u32, owner: u32, field: u32) -> u32 {
    unsafe { enter(|r| crate::actors_ffi::attribute(r, number, owner, field)) }
}
