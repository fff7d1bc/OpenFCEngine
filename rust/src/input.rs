//! A recording carries the same two action words as the live input devices.
//! A pilot uses a different bit layout. Translate only at that boundary,
//! before movement, camera selection and weapon latches consume the word.

pub mod buttons;
pub mod controller;
pub mod desktop;
pub mod device;
pub mod edges;
pub mod inspection;
pub mod keyboard;
mod latch;
pub mod opening;
pub mod scan;
pub mod session;
pub mod window;

pub use buttons::{Actions, published};
pub(crate) use latch::Latch;
