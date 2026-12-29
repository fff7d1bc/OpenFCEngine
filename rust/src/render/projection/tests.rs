use super::*;
use crate::records::fixture;

#[test]
fn the_near_plane_is_open_and_side_planes_include_both_edges() {
    fixture(0x510000, 65536, |r| {
        for (kind, z, radius) in [
            (Frustum::PackedCenter, 256, 0),
            (Frustum::PackedVolume, 64, 5),
            (Frustum::WorldVolume, 1535, 1),
        ] {
            assert_eq!(clip(r, [0, 0, z], radius, kind, |_| panic!()), Clip::Near);
            assert_eq!(clip(r, [0, 0, z + 1], radius, kind, |x| x), Clip::Inside);
        }
        let packed = |x, y| clip(r, [x, y, 4096], 0, Frustum::PackedVolume, |side| side);
        for sign in [-1, 1] {
            r.set_u8(SPLIT, 0);
            assert_eq!(packed(sign * 1280, sign * 960), Clip::Inside);
            assert_eq!(packed(sign * 1281, 0), Clip::Outside);
            assert_eq!(packed(0, sign * 961), Clip::Outside);
            r.set_u8(SPLIT, 1);
            assert_eq!(packed(sign * 640, sign * 960), Clip::Inside);
            assert_eq!(packed(sign * 641, 0), Clip::Outside);
        }
    });
}

#[test]
fn billboards_keep_signed_sizes_and_use_the_closer_plane() {
    fixture(0x510000, 65536, |r| {
        assert_eq!(quad(r, [1, 2, 64], [3, 4]), None);
        assert_eq!(
            quad(r, [1, 2, 128], [-3, 4]),
            Some([[1312, 896], [-96, 128]])
        );
        r.set_u8(SPLIT, 1);
        assert_eq!(
            quad(r, [-1, -2, 4096], [3, -4]),
            Some([[639, 962], [3, -4]])
        );
    });
}

#[test]
fn the_wide_view_clips_before_screen_values_wrap() {
    struct Batch(u32);
    impl Points for Batch {
        fn position(&self, index: u32) -> Vec3 {
            [[-1281, 5, 4096], [16159, 0, 1030], [99, 98, 1029]][index as usize]
        }
        fn set_xy(&mut self, index: u32, screen: [i16; 2]) {
            assert_eq!(screen, [[-1, 955], [3, 960]][index as usize]);
            self.0 += 1;
        }
        fn margin(&self) -> u32 {
            0
        }
        fn begin_columns(&mut self, count: u32) -> Option<u32> {
            assert_eq!((self.0, count), (1, 3));
            Some(160)
        }
        fn set_mask(&mut self, index: u32, game: u8, display: Option<u8>) {
            assert_eq!(
                (game, display.unwrap()),
                [(0x80, 0xc0), (0x80, 0x80), (1, 1)][index as usize]
            );
        }
    }
    fixture(0x510000, 65536, |r| {
        let mut batch = Batch(0);
        project(r, &mut batch, u32::MAX);
        project(r, &mut batch, 3);
        assert_eq!(batch.0, 2);
    });
}
