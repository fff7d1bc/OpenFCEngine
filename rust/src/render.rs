//! Shared calculations for on-screen models, effects and views.
#![forbid(unsafe_code)]
pub mod atlas;
pub mod bitmap;
pub mod camera;
pub mod classic;
pub mod decoder;
pub mod display;
pub mod effects;
pub mod glow;
pub mod gpu;
pub mod history;
pub mod line;
pub mod material;
#[cfg(not(feature = "module-tests"))]
pub mod mode;
pub mod model;
pub mod output;
pub mod overlay;
pub mod packet;
pub mod packets;
pub mod placement;
pub mod player;
#[cfg(not(feature = "module-tests"))]
pub mod presentation;
pub mod projection;
pub mod screen;
pub mod shadow;
pub mod software;
pub mod surface;
pub mod terrain;
pub mod video;
mod viewport;
pub mod wide;

// The software palette and packet format still drive the original draw
// list, including HD capture. These describe that list, never the host GPU.
pub(crate) const INKS: u32 = 0x48b2b0;
pub(crate) const RGB565: u32 = 0x511ee0;
pub(crate) const RENDERER: u32 = 0x511f90;
