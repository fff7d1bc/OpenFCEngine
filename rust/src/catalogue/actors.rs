//! Mission classes (Cact and Csac) in catalog slot order. Factory-only
//! actors such as player proxies and compound parts have no entry here.

use crate::actors::handler;

const ENTRIES: [(u32, u32); 27] = [
    (1, handler::PLAYER),
    (5, handler::ANIMATED),
    (6, handler::AIMING),
    (8, handler::AIMING),
    (9, handler::FLIGHT),
    (10, handler::MOVING_SUPPORT),
    (11, handler::LINKED_MODEL),
    (12, handler::FIXED_SUPPORT),
    (13, handler::CLASS_13),
    (14, handler::TRIGGER),
    (16, handler::PICKUP),
    (20, handler::CARRIER),
    (25, handler::PLATFORM),
    (26, handler::RIG),
    (27, handler::FIELD),
    (28, handler::SQUAD),
    (29, handler::TELEPORT),
    (30, handler::AIMING),
    (31, handler::FORCE),
    (32, handler::SUPPLY_PAD),
    (33, handler::AIMING),
    (34, handler::VIDEO),
    (35, handler::MARKER),
    (36, handler::AIMING),
    (37, handler::STRATEGIST),
    (38, handler::TRIGGER),
    (80, handler::ACTIVATION_CENTER),
];

/// Unknown classes select the empty slot just past the table.
pub fn slot(class: u32) -> u32 {
    ENTRIES
        .binary_search_by_key(&class, |&(id, _)| id)
        .unwrap_or(ENTRIES.len()) as u32
}

pub fn handler(slot: u32) -> u32 {
    ENTRIES.get(slot as usize).map_or(0, |&(_, kind)| kind)
}

pub fn lookup(class: u32) -> u32 {
    handler(slot(class))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn only_authored_classes_select_an_initial_handler() {
        assert!(ENTRIES.windows(2).all(|pair| pair[0].0 < pair[1].0));
        for class in (0..=255).chain([u32::MAX]) {
            let expected = ENTRIES.iter().find(|&&(id, _)| id == class);
            assert_eq!(lookup(class), expected.map_or(0, |&(_, kind)| kind));
        }
        assert_eq!(slot(37), 24);
        assert_eq!(handler(24), handler::STRATEGIST);
        assert_eq!(lookup(8), lookup(36));
        assert_eq!(slot(18), 27);
        assert_eq!(handler(u32::MAX), 0);
    }
}
