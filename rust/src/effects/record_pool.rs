//! Fixed-size effect records share one link between the free and active
//! lists. A returned node immediately becomes the next available one.
use crate::records::Records;
const ACTIVE: u32 = 4;
const FREE: u32 = 8;

#[derive(Clone, Copy)]
pub struct RecordPool(pub u32);

impl RecordPool {
    pub fn create(
        self,
        r: Records<'_>,
        stride: u32,
        count: u32,
        allocate: impl FnOnce(u32) -> u32,
    ) -> bool {
        let Some(bytes) = stride.checked_mul(count) else {
            return false;
        };
        if stride < 4 || count == 0 {
            return false;
        }
        let first = allocate(bytes);
        r.set_u32(self.0, first);
        if first == 0 {
            return false;
        }
        // The size check above also bounds count - 1 to a signed word.
        let mut node = first;
        for _ in 1..count {
            let next = node.wrapping_add(stride);
            r.set_u32(node, next);
            node = next;
        }
        r.set_u32(node, 0);
        r.set_u32(self.0 + FREE, first);
        r.set_u32(self.0 + ACTIVE, 0);
        true
    }

    pub fn release(self, r: Records<'_>, free: impl FnOnce(u32)) {
        let first = r.u32(self.0);
        if first != 0 {
            free(first);
            r.set_u32(self.0, 0);
            // A failed allocation on the next visit leaves both heads untouched.
            r.set_u32(self.0 + ACTIVE, 0);
            r.set_u32(self.0 + FREE, 0);
        }
    }

    pub fn take(self, r: Records<'_>) -> u32 {
        let node = r.u32(self.0 + FREE);
        if node != 0 {
            r.set_u32(self.0 + FREE, r.u32(node));
            r.set_u32(node, r.u32(self.0 + ACTIVE));
            r.set_u32(self.0 + ACTIVE, node);
        }
        node
    }

    pub fn give_back(self, r: Records<'_>, previous: u32, node: u32) {
        let link = if previous == 0 {
            self.0 + ACTIVE
        } else {
            previous
        };
        r.set_u32(link, r.u32(node));
        r.set_u32(node, r.u32(self.0 + FREE));
        r.set_u32(self.0 + FREE, node);
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;
    const POOL: RecordPool = RecordPool(0x10000);
    const FIRST: u32 = POOL.0 + 12;

    #[test]
    fn invalid_layout_preserves_the_header_and_failed_allocation_only_clears_storage() {
        fixture(POOL.0, 32, |r| {
            for i in [0, 4, 8] {
                r.set_u32(POOL.0 + i, 123);
            }
            for (stride, count) in [
                (0, 1),
                (3, 1),
                (48, 0),
                (48, 0x7fff_ffff),
                (4, 0x4000_0000),
                (4, u32::MAX),
            ] {
                assert!(!POOL.create(r, stride, count, |_| panic!("invalid allocation")));
                assert_eq!(r.u32(POOL.0), 123);
            }
            assert!(!POOL.create(r, 4, 0x3fff_ffff, |bytes| {
                assert_eq!(bytes, 0xffff_fffc);
                0
            }));
            assert_eq!([0, 4, 8].map(|i| r.u32(POOL.0 + i)), [0, 123, 123]);
        });
    }

    #[test]
    fn failed_recreation_cannot_reuse_records_from_the_previous_visit() {
        fixture(POOL.0, 256, |r| {
            assert!(POOL.create(r, 48, 2, |_| FIRST));
            assert_eq!(POOL.take(r), FIRST);
            POOL.release(r, |key| {
                assert_eq!(key, FIRST);
                assert_eq!(r.u32(POOL.0 + ACTIVE), FIRST);
                assert_eq!(r.u32(POOL.0 + FREE), FIRST + 48);
            });

            assert!(!POOL.create(r, 48, 2, |_| 0));
            assert_eq!(POOL.take(r), 0);
            assert_eq!(r.u32(POOL.0 + ACTIVE), 0);

            let next = FIRST + 96;
            assert!(POOL.create(r, 48, 2, |_| next));
            assert_eq!(POOL.take(r), next);
            assert_eq!(POOL.take(r), next + 48);
            assert_eq!(POOL.take(r), 0);
        });
    }

    #[test]
    fn release_is_idempotent_and_reuse_relinks_both_lists() {
        fixture(POOL.0, 4096, |r| {
            for count in [1, 2, 40] {
                assert!(POOL.create(r, 48, count, |bytes| {
                    assert_eq!(bytes, count * 48);
                    FIRST
                }));
                for i in 0..count {
                    assert_eq!(POOL.take(r), FIRST + i * 48);
                }
                assert_eq!(POOL.take(r), 0);
                let before = if count > 1 { FIRST + 48 } else { 0 };
                POOL.give_back(r, before, FIRST);
                assert_eq!(POOL.take(r), FIRST);
                assert_eq!(
                    r.u32(FIRST),
                    if count > 1 {
                        FIRST + 48 * (count - 1)
                    } else {
                        0
                    }
                );
                POOL.release(r, |key| assert_eq!(key, FIRST));
                POOL.release(r, |_| panic!("already released"));
            }
        });
    }
}
