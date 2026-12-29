use super::*;
use crate::{
    profile::settings::{ACTORS, BARRIERS, DYNAMIC, FIRE, GLOW},
    render::camera::{Camera, Texture, Vertex},
};

fn view<'a>(
    info: &'a Camera,
    vertices: &'a [Vertex],
    draws: &'a [Draw],
    order: &'a [u16],
) -> View<'a> {
    View {
        info,
        vertices,
        draws,
        order,
        textures: &[],
        casters: &[],
        lamps: &[],
        walls: None,
    }
}
fn draw(first: u32, polygon: i32) -> Draw {
    Draw {
        first,
        count: 3,
        polygon,
        alpha: 1.,
        ..Default::default()
    }
}

#[test]
fn seams_meet_across_a_fitted_right_camera() {
    let fit = Presentation {
        width: 1920,
        height: 1080,
        view: 2,
        ..Default::default()
    };
    assert_eq!(fit.viewport(), [960, 0, 960, 1080]);
    assert_eq!(fit.clip(), [1080, 0, 720, 1080]);
    assert_eq!(fit.hud(-2), (true, -120.));
    assert_eq!(fit.hud(-1), (false, 0.));
    let full = Presentation {
        aspect: 1,
        edge_hud: 1,
        ..fit
    };
    assert_eq!(full.hud(1), (false, 120.));
    assert_eq!(full.clip(), fit.viewport());
}
#[test]
fn corrected_order_controls_coverage_and_run_boundaries() {
    let info = Camera::default();
    let mut draws = [draw(0, 1), draw(3, 0), draw(6, 1), draw(9, 0)];
    let f = Presentation {
        antialias: 1,
        ..Default::default()
    };
    let pass = Pass::new(
        view(&info, &[], &draws, &[]),
        f,
        true,
        &mut Stats::default(),
    );
    let prefix = pass.runs(true).next().unwrap();
    assert_eq!(
        (prefix.vertices, prefix.packets, prefix.interleaved),
        (9, 3, 1)
    );
    assert_eq!(pass.runs(false).next().unwrap().draw.first, 9);
    for blend in 1..BLENDS {
        draws[1].blend = blend as _;
        let pass = Pass::new(
            view(&info, &[], &draws, &[2, 0, 1, 3]),
            f,
            true,
            &mut Stats::default(),
        );
        assert_eq!(pass.runs(true).count(), 2);
        assert_eq!(pass.runs(false).count(), 2);
    }
}
#[test]
fn shadow_replacement_separates_adjacent_solid_commands() {
    let info = Camera::default();
    let mut vertices = [Vertex::default(); 9];
    vertices[3].shadow.ids[0] = 255;
    let draws = [draw(0, 1), draw(3, 1), draw(6, 1)];
    let mut v = view(&info, &vertices, &draws, &[]);
    v.casters = &[[0.; 8]];
    let f = Presentation {
        surface_shadows: 1,
        ..Default::default()
    };
    let pass = Pass::new(v, f, false, &mut Stats::default());
    let mut runs = pass.runs(false);
    assert_eq!(runs.next().unwrap().vertices, 3);
    assert_eq!(runs.next().unwrap().draw.first, 6);
    assert!(runs.next().is_none());
    assert_eq!(pass.material().shadows, 1);
    assert_eq!(pass.lighting().casters[0], [0.; 8]);
}
#[test]
fn preview_can_retarget_lighting_and_keep_both_revisions_of_a_split_sheet() {
    let wall = LightWalls::default();
    let info = Camera {
        lit_units: 3,
        lit_terrain: 7,
        lamp_count: 2,
        walls: &wall,
        soft_glows: 4,
        ..Default::default()
    };
    let f = Presentation {
        details: ACTORS | DYNAMIC | GLOW | BARRIERS | FIRE | (2 << 20),
        ..Default::default()
    };
    let mut stats = Stats::default();
    let old = Texture {
        sheet: 2,
        serial: 16,
        in_world: 1,
        ..Default::default()
    };
    let current = [Texture { serial: 17, ..old }];
    let mut v = view(&info, &[], &[], &[]);
    v.textures = &current;
    let pass = Pass::new(v, f, false, &mut stats);
    assert_eq!(pass.material().lights, 7);
    assert_eq!(pass.material().surfaces, 3);
    assert_eq!(f.midtones(), 0.25);
    assert_eq!(
        (stats.lit_faces, stats.soft_glows, stats.light_sources),
        (10, 4, 2)
    );
    assert!(v.distinct(&old));
    assert!(!v.distinct(&current[0]));
    assert!(old.matches(16, 3, 3));
    assert!(!old.matches(17, 3, 3));
    assert!(!old.matches(16, 2, 3));
}

#[test]
#[cfg(not(feature = "module-tests"))]
fn selection_respects_explicit_drivers_and_falls_back_when_missing() {
    use Driver::*;
    for (name, upper, other) in [
        (
            b"metal".as_slice(),
            b"METAL".as_slice(),
            b"vulkan".as_slice(),
        ),
        (b"vulkan", b"VULKAN", b"metal"),
    ] {
        for enabled in [false, true] {
            let available = Some(name);
            for automatic in [b"".as_slice(), b"auto", b"AUTO"] {
                assert_eq!(
                    select(available, automatic, enabled),
                    if enabled { Embedded } else { OpenGl }
                );
                assert_eq!(select(None, automatic, enabled), OpenGl);
            }
            assert_eq!(select(available, name, enabled), Embedded);
            assert_eq!(select(available, upper, enabled), Embedded);
            assert_eq!(select(available, b"opengl", enabled), OpenGl);
            assert_eq!(select(None, b"OpenGL", enabled), OpenGl);
            assert_eq!(select(None, name, enabled), Unavailable);
            assert_eq!(select(available, other, enabled), Unavailable);
            assert_eq!(select(available, b"unknown", enabled), Unavailable);
        }
    }
}
