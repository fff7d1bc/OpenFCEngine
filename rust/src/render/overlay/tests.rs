use super::*;
use crate::{
    camera::VIEW,
    contacts::Shape,
    exclusive::State,
    records::fixture,
    render::{effects::Light, packet::CURSOR},
};

const TABLE: u32 = 0x500000;
const HEIGHT: u32 = 0x501000;
const POINTS: u32 = 0x502000;
const MAP: u32 = 0x504000;
const ACTOR: u32 = 0x505000;
static FRAME: State<Frame> = State::new(Frame::new());
static DEPTH: State<Occlusion> = State::new(Occlusion::new());
static WORK: State<Shadows> = State::new(Shadows::new());

#[test]
fn all_or_nothing_fans_leave_the_fifth_caster_and_moving_supports_on_the_stock_list() {
    fixture(0x480000, 0xa0000, |r| {
        FRAME
            .try_with(|frame| {
                frame.begin(false, true, 0, 0, TABLE);
                frame.section(HEIGHT, POINTS, TABLE + 8);
                let corners = [0, 3, 54, 51].map(|i| {
                    r.set_u16(POINTS + i * 8 + 4, 4096);
                    POINTS + i * 8
                });
                frame.face(r, MAP, corners);
                let (base, faces) = frame.terrain(false, |_| panic!()).unwrap();
                assert_eq!((base, faces.len()), (MAP, 1));
                DEPTH
                    .try_with(|depth| {
                        let sign = (MAP + BYTES, [1, 2, 3, 4], 12, wide::SIGN);
                        assert!(depth.prepare(base, faces, [sign].into_iter()));
                        assert_eq!(depth.tags[0].role, LEDGE);
                        assert_eq!(depth.tags[0].depth, [4096; 4]);
                    })
                    .unwrap();
                let model = Shape::at(ACTOR);
                let points = [
                    [40, 0, 100],
                    [100, 0, 40],
                    [160, 0, 100],
                    [100, 0, 160],
                    [100, 0, 100],
                ];
                for i in 0..6 {
                    r.set_u32(CURSOR, MAP + BYTES * (1 + i * 8));
                    frame.casters.cast(r, model, &points, u32::from(i == 5), 96);
                }
                assert_eq!(frame.casters.len(), 5);
                WORK.try_with(|work| {
                    assert!(frame.close(r, false, work, |_| panic!()));
                    assert_eq!((work.base, work.count, work.receivers), (MAP, 4, 2));
                    {
                        let mut packets = work.packets();
                        assert_eq!(packets.next().flatten().unwrap()[0].ids, [1, 2, 3, 4]);
                        for _ in 0..32 {
                            assert_eq!(packets.next().flatten().unwrap()[0].ids[0], 255);
                        }
                        assert!(packets.next().flatten().is_none());
                    }
                    assert!(!frame.close(r, false, work, |_| panic!()));
                })
                .unwrap();
                assert!(frame.terrain(false, |_| panic!()).is_none());
                frame.begin(false, true, 0, 0, TABLE);
                frame.section(HEIGHT, POINTS, TABLE + 7);
                frame.face(r, MAP, corners);
                assert!(frame.terrain(false, |_| panic!()).is_none());
                r.set_u32(VIEW, ACTOR);
                frame.fire.emit(Light::Beacon, [0; 3], 0, 0x7f00);
                frame.fire.trail(r, ACTOR, [0, 0, 4096], 0x7f00, 0);
                frame.fire.sprite(r, ACTOR, 0, 0);
                assert!(frame.fire.lights(r).is_some());
                assert!(frame.fire.billboards(false, |_| panic!()).is_none());
            })
            .unwrap()
    });
}
