use super::*;
use alloc::vec;

fn at(tick: u32) -> Point {
    Point {
        tick,
        elapsed: tick as u64 * 8,
    }
}
fn view(revision: u64, ink: &[u8]) -> View<'_> {
    let image = Image {
        info: Texture {
            slot: 5,
            format: 7,
            rows: 1,
            revision,
            ..Texture::default()
        },
        indices: ink,
        palette: &[17; 256],
    };
    View {
        info: Camera {
            texture_count: 1,
            ..Camera::default()
        },
        vertices: &[],
        draws: &[],
        order: &[],
        casters: &[],
        lamps: &[],
        walls: &[],
        images: vec![image],
    }
}
fn balanced(h: &Frames) {
    assert!(h.bytes() <= h.limit);
    assert_eq!(h.allocated, h.rows.iter().map(Frame::bytes).sum());
    for (slot, last) in h.last.iter().enumerate() {
        if last.tick != 0 {
            assert!(h.latest(slot).unwrap().ink.is_some());
        }
    }
}
#[test]
fn the_two_halves_can_replace_the_same_slot_independently() {
    let mut h = Frames::new(1024 * 1024).unwrap();
    let ink = vec![3; INDICES];
    let other = vec![22; INDICES];
    let add = |h: &mut Frames, tick, rev| {
        h.push(
            at(tick),
            tick - 1,
            Capture::Hd(&[view(rev, &ink), view(1, &other)]),
        )
    };
    add(&mut h, 1, 1).unwrap();
    let addr = h.rows[0].views[0].textures[0].indices;
    let left = h.rows[0].views[1].textures[0].indices;
    assert_ne!(addr, left);
    assert_ne!(addr, ink.as_ptr());
    for tick in 2..400 {
        add(&mut h, tick, 1).unwrap();
        assert_eq!(h.rows.back().unwrap().views[0].textures[0].indices, addr);
        balanced(&h);
    }
    assert!(h.find(23).is_none());
    assert_eq!(h.next(24).unwrap().point(), at(25));
    add(&mut h, 400, 2).unwrap();
    assert_ne!(h.rows.back().unwrap().views[0].textures[0].indices, addr);
    assert_eq!(h.rows.back().unwrap().views[1].textures[0].indices, left);
    assert!(add(&mut h, 401, 1).is_none());
    assert_eq!(h.rows.back().unwrap().picture.tick, 400);
    balanced(&h);
}
#[test]
fn history_reserves_space_for_pixels_after_a_run_of_tiny_pictures() {
    let rgb = vec![42; ORIGINAL_BYTES];
    let mut h = Frames::new(ORIGINAL_BYTES + size_of::<Frames>() + size_of::<Frame>()).unwrap();
    for tick in 1..50 {
        let mut v = view(1, &[]);
        v.images.clear();
        v.info.texture_count = 0;
        h.push(at(tick), tick - 1, Capture::Hd(&[v])).unwrap();
    }
    assert_eq!(h.rows.len(), 49);
    h.push(at(50), 49, Capture::Original(&rgb)).unwrap();
    assert_eq!(h.rows.len(), 1);
    assert_eq!(h.repeat(at(50)), Some(true));
    assert_ne!(h.find(50).unwrap().classic, rgb.as_ptr());
    assert!(h.push(at(51), 50, Capture::Original(&rgb[1..])).is_none());
    assert_eq!(h.bytes(), h.limit);
    balanced(&h);
}
#[test]
fn reject_duplicate_slots_before_moving_a_previous_revision() {
    let ink = vec![0; INDICES];
    let mut h = Frames::new(1024 * 1024).unwrap();
    h.push(at(1), 0, Capture::Hd(&[view(1, &ink)])).unwrap();
    let mut v = view(1, &ink);
    v.images.extend(view(2, &ink).images);
    assert!(h.push(at(2), 1, Capture::Hd(&[v])).is_none());
    assert_eq!(h.latest(5).unwrap().revision, 1);
    balanced(&h);
}
