//! The C example asks for a real material decision. The portrait fixture
//! supplies an independent image owner without opening a stream device.
use crate::{records::enter, render::software};

#[unsafe(no_mangle)]
extern "C" fn fc_test_draw_packets(head: u32, image: u32, width: u32, height: u32) {
    // SAFETY: the test owns the full packet list and display until return.
    unsafe {
        enter(|r| {
            software::viewport(r, width, height);
            software::draw(r, head, image).expect("fixture display");
        })
    }
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_draw_mode(style: u8, format: u8, blend: u8) -> i32 {
    software::mode(style, format, blend)
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_raster_top(a: i32, b: i32, c: i32) -> u32 {
    software::top_index([a, b, c]) as u32
}

/// Independent reference for old precision controls. Narrow the
/// significand but retain the binary64 exponent, since physical f32
/// storage would underflow valid samples from the rational fixture.
#[unsafe(no_mangle)]
extern "C" fn fc_test_raster_precision(value: f64, control: u16) -> f64 {
    if control & 0x300 != 0 || !value.is_normal() {
        return value;
    }
    const STEP: u64 = 1 << 29;
    let bits = value.to_bits();
    let tail = bits & (STEP - 1);
    let keep = bits - tail;
    let round = match (control >> 10) & 3 {
        0 => tail > STEP / 2 || tail == STEP / 2 && keep & STEP != 0,
        1 => tail != 0 && value.is_sign_negative(),
        2 => tail != 0 && value.is_sign_positive(),
        _ => false,
    };
    f64::from_bits(if round { keep + STEP } else { keep })
}
