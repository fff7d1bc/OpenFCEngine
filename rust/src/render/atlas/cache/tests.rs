use super::*;
use crate::render::atlas::ROW;

#[derive(Default)]
struct File {
    existing: bool,
    opens: usize,
    closes: usize,
    commits: usize,
    pixels: Vec<u16>,
}
impl Store for File {
    fn open(&mut self) -> Option<Opened> {
        self.opens += 1;
        Some(if self.existing {
            Opened::Existing(16)
        } else {
            Opened::Created
        })
    }
    fn close(&mut self) {
        self.closes += 1;
    }
    fn tag(&mut self) -> Option<[u8; 16]> {
        Some(*b"some other file!")
    }
    fn load(&mut self, _: &mut Index) -> bool {
        panic!("read past a foreign tag")
    }
    fn save(&mut self, _: &Index, truncate: bool) -> bool {
        assert_eq!(truncate, self.commits == 0);
        self.commits += 1;
        true
    }
    fn read(&mut self, offset: u32, pixels: &mut [u16]) -> bool {
        assert_eq!(offset, size_of::<Index>() as u32);
        pixels.copy_from_slice(&self.pixels);
        true
    }
    fn write(&mut self, offset: u32, pixels: &[u16]) -> bool {
        assert_eq!(offset as usize, size_of::<Index>() + self.pixels.len() * 2);
        self.pixels = pixels.to_vec();
        true
    }
    fn digest(&mut self, _: &Identity, _: i32, _: Art<'_>) -> Option<Key> {
        Some([13; 32])
    }
}

const PAGE: Art<'static> = Art {
    source: &[0x5abc; PIXELS],
    indices: &[0; PIXELS],
    neutral: &[0; ROW],
};
const BUILD: Identity = [b'a'; 64];

#[test]
fn corruption_regenerates_only_the_missing_page() {
    let (mut file, mut cache) = (File::default(), Cache::new());
    let mut out = vec![0; 4 * PIXELS];
    cache.begin(&mut file, Some(&BUILD));
    assert!(!cache.enlarge(&mut file, &mut out, PAGE, 1));
    assert_eq!(file.opens, 0);
    assert!(!cache.enlarge(&mut file, &mut out, PAGE, 2));
    assert_eq!(file.commits, 2);
    out.fill(0);
    assert!(cache.enlarge(&mut file, &mut out, PAGE, 2));
    assert!(out.iter().all(|&p| p == 0x5abc));
    file.pixels[311] = 0;
    assert!(!cache.enlarge(&mut file, &mut out, PAGE, 2));
    assert_eq!(out[311], 0x5abc);
    assert_eq!(
        cache.begin(&mut file, None),
        Stats {
            hits: 1,
            generated: 2,
            stored: 2,
            rejected: 1,
            unavailable: false
        }
    );
    assert_eq!((file.opens, file.closes, file.commits), (1, 1, 3));
}

#[test]
fn malformed_identity_and_foreign_files_never_replace_local_data() {
    let mut file = File {
        existing: true,
        ..File::default()
    };
    let mut cache = Cache::new();
    let mut out = vec![0; 4 * PIXELS];
    for id in [None, Some(&BUILD[..63]), Some(&[b'F'; 64][..])] {
        cache.begin(&mut file, id);
        assert!(!cache.enlarge(&mut file, &mut out, PAGE, 2));
    }
    assert_eq!(file.opens, 0);
    cache.begin(&mut file, Some(&BUILD));
    for _ in 0..2 {
        assert!(!cache.enlarge(&mut file, &mut out, PAGE, 2));
    }
    let stats = cache.begin(&mut file, None);
    assert!(stats.unavailable);
    assert_eq!(stats.generated, 2);
    assert_eq!((file.opens, file.closes, file.commits), (1, 1, 0));
    assert_eq!(out[24], 0x5abc);
}

#[test]
fn wrap_discards_every_intersecting_square_and_preserves_neighbours() {
    let mut index = Index::EMPTY;
    index.next = (BLOCKS - 4) as u32;
    assert_eq!(index.reserve(4), BLOCKS - 4);
    index.next += 1;
    assert_eq!(index.reserve(4), 0);
    let large = Entry {
        blocks: 4,
        ..Entry::EMPTY
    };
    for i in [0, 2, 6] {
        index.entries[i] = large;
    }
    index.entries[1].blocks = u32::MAX;
    index.publish(2, large);
    assert_eq!(index.next, 6);
    assert_eq!(
        index.entries[..7]
            .iter()
            .map(|e| e.blocks)
            .collect::<Vec<_>>(),
        [0, 0, 4, 0, 0, 0, 4]
    );
}
