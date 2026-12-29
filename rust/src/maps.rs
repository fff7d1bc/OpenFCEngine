//! Custom mission inspection and selection.
#![forbid(unsafe_code)]
#[cfg(any(not(feature = "module-tests"), test))]
pub mod chooser;
pub mod inspect;
