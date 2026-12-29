use super::*;
const COLS: usize = 4;
const TILES: usize = 2 * COLS;
const N: usize = TILES + WEDGES;
const BASE: u32 = 0x20000;

fn setup(scale: f32) -> (Mesh, Vec<Face>) {
    let mut mesh = Mesh {
        vertices: vec![Vertex::default(); N * 6],
        draws: Vec::new(),
        order: vec![0; N],
    };
    let mut faces = Vec::new();
    for i in 0..N {
        mesh.draws.push(Draw {
            first: 6 * i as u32,
            glow_packet: BASE + packet::BYTES * i as u32,
            count: if i < TILES { 6 } else { 3 },
            ..Draw::default()
        });
        let v = &mut mesh.vertices[6 * i..];
        if i < TILES {
            mesh.order[if i < COLS { i } else { i + WEDGES }] = i as u16;
            let col = (i % COLS) as i32;
            let line = (i / COLS) as i32;
            let points = core::array::from_fn(|j| {
                let x = col + i32::from(j >= 2);
                let z = line + i32::from(j == 0 || j == 3);
                v[if j == 3 { 5 } else { j }].xy = [
                    scale * (500 + 200 * x) as f32,
                    scale * (750 + 150 * z + 2 * x) as f32,
                ];
                Corner {
                    x: x * 8192,
                    y: 0,
                    z: z * 8192,
                    depth: 10800 - 400 * z - 10 * x,
                }
            });
            v[3] = v[0];
            v[4] = v[2];
            faces.push(Face { count: 4, points });
        } else {
            mesh.order[i - COLS] = i as u16;
            v[0].xy = [900. * scale, 720. * scale];
            v[0].rgb = [1., 0., 0.];
            for j in 0..2 {
                let a = ((i - TILES + j) % WEDGES) as f32 * core::f32::consts::TAU / WEDGES as f32;
                v[j + 1].xy = [
                    (900. + (a.cos() * 300.).round()) * scale,
                    (720. + (a.sin() * 300.).round()) * scale,
                ];
            }
        }
    }
    (mesh, faces)
}
#[test]
fn continuous_terrain_crossing_uses_actual_draw_order_at_both_scales() {
    for scale in [0.5625, 1.125] {
        let (mut mesh, faces) = setup(scale);
        let terrain = Some(Terrain {
            base: BASE,
            faces: &faces,
        });
        let order = core::mem::take(&mut mesh.order);
        assert_eq!(glows(terrain, &mut mesh, 1.), 0);
        mesh.order = order;
        assert_eq!(glows(terrain, &mut mesh, scale), 1);
        let mut below = false;
        for (i, d) in mesh.draws.iter().enumerate() {
            for (j, v) in mesh.vertices[d.range()].iter().enumerate() {
                let [a, b, c, z] = v.shadow.surface;
                if i < TILES {
                    assert_eq!(z, 0.);
                    continue;
                }
                assert_eq!([b, c, z], [0., 0., -1.]);
                let expected = (904. * scale + 0.01 * (v.xy[0] - 900. * scale) - v.xy[1])
                    / (45. * scale * 1.0001f32.sqrt());
                assert!((a - expected).abs() < 0.001);
                if j == 0 {
                    assert!(a > 1.);
                }
                below |= a < 0.;
            }
        }
        assert!(below);
    }
}
#[test]
fn ambiguous_crossings_and_broken_fans_preserve_vertices() {
    for case in 0..17 {
        let (mut mesh, mut faces) = setup(1.);
        let fan = &mut mesh.vertices[6 * TILES..];
        let mut terrain = true;
        match case {
            0 => terrain = false,
            1 => {
                mesh.draws.pop();
                mesh.order.retain(|&id| usize::from(id) < mesh.draws.len());
            }
            2 => mesh.draws[COLS + 1].glow_packet = 0,
            3 => mesh.draws[COLS].glow_packet = 0,
            4 => faces[1].points[0].depth -= 1,
            5 => faces[1].points[0].y = 256,
            6 => faces[1].points[0].x += 1,
            7 => faces[1].points[2].depth = 0,
            8 => faces[1].count = 3,
            9 => {
                for q in &mut mesh.vertices[..6 * TILES] {
                    if q.xy == [900., 904.] {
                        q.xy[1] += 8.;
                    }
                }
            }
            10 => mesh.draws[TILES + 4].shade = 1,
            11 => mesh.draws[TILES + 4].glow_packet += 1,
            12 => fan[2].xy[0] += 1.,
            13 => fan[6].rgb[2] = 1.,
            14 => fan[2].shadow.ids[0] = 255,
            15 => fan[6].shadow.ids[0] = 1,
            _ => fan[1].shadow.surface[3] = 1.,
        }
        let old = mesh.vertices.clone();
        let pass = terrain.then_some(Terrain {
            base: BASE,
            faces: &faces,
        });
        assert_eq!(glows(pass, &mut mesh, 1.), 0, "case {case}");
        for (v, w) in old.iter().zip(mesh.vertices) {
            assert_eq!(v.shadow.surface, w.shadow.surface);
            assert_eq!(v.shadow.ids, w.shadow.ids);
        }
    }
}
