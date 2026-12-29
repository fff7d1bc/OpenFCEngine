use super::{PAGE, World};

#[test]
fn world_creation_and_reset_are_deterministic() {
    let mut page = [0; PAGE];
    let mut first = [0; PAGE];
    World::new(&mut first).initialize();
    assert!(first.iter().any(|&v| v != 0));
    // Individual tables can be rebuilt in place without invalidating labels.
    for _ in 0..2 {
        World::new(&mut page).initialize();
        assert_eq!(page[..], first[..]);
    }
}

#[test]
fn mesh_ids_cover_every_corner_and_both_wall_diagonals() {
    let mut page = [0xff; PAGE];
    World::new(&mut page).terrain();
    let corners = &page[0xc608..];
    let classes = &page[0xc7c8..];
    for id in 0..111 {
        let v = &corners[id * 4..id * 4 + 4];
        assert!(v.iter().all(|index| matches!(*index,0..=5|51..=56)));
        assert_eq!(v[0] == v[3], id < 60 || (71..103).contains(&id));
        assert_eq!(classes[id] & 7 == 0, id < 71);
    }
    assert_eq!(corners[111 * 4], 0xff);
    assert_eq!(classes[111], 0xff);
}

#[test]
fn camera_admission_keeps_tags_separate_from_list_length() {
    let mut page = [0; PAGE];
    World::new(&mut page).views();
    assert_eq!(&page[0xc428..0xc430], &[3, 0, 1, 2, 255, 255, 255, 255]);
    assert_eq!(&page[0xc430..0xc438], &[3, 18, 0, 1, 2, 255, 255, 255]);
    assert_eq!(&page[0xc438..0xc440], &[3, 2, 255, 255, 255, 255, 255, 255]);
}
