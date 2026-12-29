//! A paired capture shares its timestamp and serial. Labels are portable
//! filename components, including when both views use the same preset.
use crate::panel::Text;
use core::ffi::CStr;

pub const DIRECTORY: &CStr = c"OpenFCEngine-screenshots";

#[derive(Clone, Copy)]
pub struct Label<'a>(&'a str);
impl<'a> Label<'a> {
    pub fn checked(label: &'a CStr) -> Option<Self> {
        let s = label.to_str().ok()?;
        ((1..=32).contains(&s.len())
            && s.bytes()
                .all(|b| b.is_ascii_alphanumeric() || matches!(b, b'-' | b'_')))
        .then_some(Self(s))
    }
}

/// SDL_DateTime in UTC. The final two fields aren't part of the name.
#[derive(Default)]
#[repr(C)]
pub struct DateTime {
    year: i32,
    month: i32,
    day: i32,
    hour: i32,
    minute: i32,
    second: i32,
    nanosecond: i32,
    day_of_week: i32,
    utc_offset: i32,
}

pub struct Name(Text<160>);
impl Name {
    pub fn new(
        time: &DateTime,
        pid: u32,
        id: u32,
        label: Label<'_>,
        first: Option<Label<'_>>,
    ) -> Option<Self> {
        let suffix = if first.is_some_and(|s| s.0.eq_ignore_ascii_case(label.0)) {
            "-2"
        } else {
            ""
        };
        let name = Text::new(format_args!(
            "{}/shot-{:04}{:02}{:02}-{:02}{:02}{:02}-{:03}-{pid}-{id}-{}{suffix}.png",
            DIRECTORY.to_str().unwrap(),
            time.year,
            time.month,
            time.day,
            time.hour,
            time.minute,
            time.second,
            time.nanosecond / 1_000_000,
            label.0
        ));
        // Reject truncation. The basename must fit a 128-byte host buffer.
        let limit = DIRECTORY.to_bytes().len() + 1 + 128;
        (name.as_c_str().to_bytes().len() < limit).then_some(Self(name))
    }
    pub fn relative(&self) -> &str {
        self.0.as_c_str().to_str().unwrap()
    }
    /// Windows resolves a relative path. POSIX uses an open directory.
    pub fn native(&self) -> &CStr {
        let full = self.0.as_c_str();
        #[cfg(windows)]
        {
            full
        }
        #[cfg(not(windows))]
        {
            CStr::from_bytes_with_nul(&full.to_bytes_with_nul()[DIRECTORY.to_bytes().len() + 1..])
                .unwrap()
        }
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn portable_components_only() {
        for value in [
            c"",
            c"../frame",
            c"one.two",
            c"café",
            c"123456789012345678901234567890123",
        ] {
            assert!(Label::checked(value).is_none());
        }
        assert!(Label::checked(c"123456789012345678901234567890-_").is_some());
    }
    #[test]
    fn pair_uses_utc_milliseconds_and_disambiguates_case() {
        let t = DateTime {
            year: 2026,
            month: 12,
            day: 1,
            hour: 3,
            minute: 4,
            second: 60,
            nanosecond: 7_999_999,
            ..Default::default()
        };
        let name = Name::new(
            &t,
            18,
            4,
            Label::checked(c"CUStom").unwrap(),
            Label::checked(c"custom"),
        )
        .unwrap();
        assert_eq!(
            name.relative(),
            "OpenFCEngine-screenshots/shot-20261201-030460-007-18-4-CUStom-2.png"
        );
        assert_eq!(name.native().to_bytes().contains(&b'/'), cfg!(windows));
    }
}
