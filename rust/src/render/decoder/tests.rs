use super::*;
struct Sample([u8; 224]);
const HEAD: u32 = 0x100;
impl Source for Sample {
    fn read<const N: usize>(&self, address: u32) -> Option<[u8; N]> {
        let start = address.checked_sub(HEAD)? as usize;
        self.0.get(start..start + N)?.try_into().ok()
    }
    fn page(
        &self,
        indices: (u32, usize),
        _: (u32, usize),
    ) -> core::result::Result<(&[u8], &[u8]), u32> {
        Err(indices.0)
    }
    fn originals(&self) -> bool {
        false
    }
    fn original(&self, _: u32, _: u32, _: &[u8], _: &[u8], _: u64, _: &mut [u16]) -> u64 {
        unreachable!()
    }
    fn hud_side(&self, _: u32) -> i32 {
        0
    }
    fn shadow(&self, _: u32, _: usize) -> Option<&[overlay::Vertex]> {
        None
    }
}
fn input(view: i32) -> Frame<'static> {
    Frame {
        display: Presentation {
            width: 1280,
            height: 960,
            view,
            ..Presentation::default()
        },
        source_width: 640,
        source_height: 480,
        serial: 12,
        head: HEAD,
        world_begin: 0,
        world_end: 0,
        radio_image: 0,
        casters: Some(&[]),
        terrain: None,
        occlusion: None,
        lights: None,
        fire: None,
        impacts: None,
    }
}
#[test]
fn pending_camera_survives_only_its_matching_right() {
    let mut source = Sample([0; 224]);
    source.0[4] = 1;
    let mut scene = Scene::new(2048).unwrap();
    let mut stats = Stats::default();
    assert_eq!(
        scene
            .decode(Some((&source, input(LEFT))), &mut stats)
            .unwrap(),
        FrameResult::Buffered
    );
    let first = scene.camera(LEFT).unwrap().vertices;
    assert!(scene.camera(RIGHT).is_none());
    assert_eq!(
        scene
            .decode(Some((&source, input(RIGHT))), &mut stats)
            .unwrap(),
        FrameResult::Complete
    );
    assert_eq!(scene.camera(LEFT).unwrap().vertices, first);
    assert_ne!(scene.camera(RIGHT).unwrap().vertices, first);
    assert!(
        scene
            .decode(Some((&source, input(RIGHT))), &mut stats)
            .is_err()
    );
    assert!(scene.camera(LEFT).is_none());
    let mut stale = input(RIGHT);
    stale.serial += 1;
    let mut resized = input(RIGHT);
    resized.display.width -= 2;
    for other in [stale, resized] {
        scene
            .decode(Some((&source, input(LEFT))), &mut stats)
            .unwrap();
        let mut stats = Stats::default();
        assert!(scene.decode(Some((&source, other)), &mut stats).is_err());
        assert!(stats.reason.0.starts_with(b"mismatched camera pair\0"));
        assert!(scene.camera(LEFT).is_none());
        let mut stats = Stats::default();
        assert!(
            scene
                .decode(Some((&source, input(RIGHT))), &mut stats)
                .is_err()
        );
        assert!(stats.reason.0.starts_with(b"missing first camera\0"));
    }
    scene.reset();
    assert!(scene.camera(0).is_none());
}
#[test]
fn split_prefix_and_filtered_unaligned_cycle() {
    let mut src = Sample([0; 224]);
    for (offset, cmd, xy) in [(0, 0, 0), (57, 8, 480 << 16 | 320u32), (114, 16, 320)] {
        src.0[offset..offset + 4].copy_from_slice(&(HEAD + offset as u32 + 57).to_le_bytes());
        src.0[offset + 4] = cmd;
        src.0[offset + 40..offset + 44].copy_from_slice(&xy.to_le_bytes());
    }
    assert_eq!(split_head(&src, HEAD, RIGHT), Some(HEAD + 171));
    assert_eq!(split_head(&src, HEAD, LEFT), None);
    src.0[114..118].copy_from_slice(&(HEAD + 57).to_le_bytes());
    let mut f = input(0);
    f.world_end = HEAD;
    let mut stats = Stats::default();
    assert!(
        Scene::new(2048)
            .unwrap()
            .decode(Some((&src, f)), &mut stats)
            .is_err()
    );
    assert_eq!(stats.skipped, 2);
    assert_eq!(stats.refused_address, HEAD + 57);
    assert!(stats.reason.0.starts_with(b"linked traversal cycle\0"));
}
#[test]
fn held_flash_extends_to_each_local_edge() {
    let from = input(LEFT).display;
    let to = from
        .preview(settings::HUD | settings::AA | settings::FIRE, 3)
        .resized(1920, 1080);
    assert_eq!(to.details, settings::FIRE);
    assert_eq!(to.edge_hud, settings::HUD);
    let original = [0., 640.].map(|x| Vertex {
        xy: [x, 960.],
        ..Vertex::default()
    });
    let mut out = [Vertex::default(); 2];
    let d = Draw {
        count: 2,
        full_view: 1,
        ..Draw::default()
    };
    to.reframe(from, &[d], &original, &mut out);
    assert_eq!(out.map(|v| v.xy), [[0., 1080.], [960., 1080.]]);
}

#[test]
fn moving_the_scene_keeps_uniform_addresses_stable() {
    let mut source = Sample([0; 224]);
    source.0[4] = 1;
    let mut scene = Scene::new(2048).unwrap();
    scene
        .decode(Some((&source, input(0))), &mut Stats::default())
        .unwrap();
    let moved = Box::new(scene);
    let view = moved.camera(0).unwrap();
    assert_eq!(view.casters, moved.main[0].casters.as_ptr());
    assert_eq!(view.lamps, moved.main[0].lighting.lamps.as_ptr());
}
