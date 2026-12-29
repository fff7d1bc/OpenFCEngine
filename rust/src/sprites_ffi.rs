use crate::{
    effects_ffi::{self, Message},
    pool::Route,
    pool_ffi::storage,
    random,
    sprites::owner::{Owner, Services},
};

pub(crate) struct Host;
impl Services for Host {
    fn allocate(&self, bytes: u32) -> u32 {
        storage::allocate(bytes, Route::High)
    }
    fn release(&self, key: u32) {
        storage::release(key);
    }
    fn draw(&self) -> u32 {
        random::secondary()
    }
}

pub(crate) fn message(r: crate::records::Records<'_>, message: Message) -> u32 {
    let effect = Owner::at(r, message.owner);
    match message.method {
        0 => effect.start(&Host).into(),
        1 => 0,
        10 => {
            effect.release(&Host);
            0
        }
        _ => effects_ffi::common(r, message),
    }
}
