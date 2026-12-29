//! Writable Windows paths keep the native directory verbatim. Only engine-
//! generated relative names are interpreted here, never a user's chosen path.
const MAX_PATH: usize = 260;
pub const DIRECTORY: usize = 4096;
pub const CAPACITY: usize = DIRECTORY + MAX_PATH + 8;
const SEP: u16 = b'\\' as u16;

fn component(name: &[u8]) -> bool {
    (1..=255).contains(&name.len())
        && !name.starts_with(b".")
        && !name.ends_with(b".")
        && name
            .iter()
            .all(|c| c.is_ascii_alphanumeric() || matches!(c, b'-' | b'_' | b'.'))
}

/// Produce one terminated UTF-16 path and report its length including the null.
/// Keep room for an 8.3 child when passing a directory to Win32.
pub fn join(directory: &[u16], relative: &[u8], out: &mut [u16; CAPACITY]) -> Option<usize> {
    if directory.is_empty()
        || directory.len() >= DIRECTORY
        || relative.len() >= MAX_PATH
        || !relative.split(|&c| c == b'/').all(component)
    {
        return None;
    }
    let separator = directory.last() != Some(&SEP);
    let len = directory.len() + usize::from(separator) + relative.len();
    let (prefix, root) =
        if len < MAX_PATH - 12 || directory.starts_with(&[SEP, SEP, b'?' as u16, SEP]) {
            ("", directory)
        } else if let Some(share) = directory.strip_prefix(&[SEP, SEP]) {
            (r"\\?\UNC\", share)
        } else {
            (r"\\?\", directory)
        };
    let mut n = 0;
    for c in prefix.encode_utf16() {
        out[n] = c;
        n += 1;
    }
    out[n..n + root.len()].copy_from_slice(root);
    n += root.len();
    if separator {
        out[n] = SEP;
        n += 1;
    }
    for &c in relative {
        out[n] = if c == b'/' { SEP } else { c.into() };
        n += 1;
    }
    out[n] = 0;
    Some(n + 1)
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn only_generated_components_are_accepted() {
        let mut path = [17; CAPACITY];
        let cwd = [b'C' as u16, b':' as u16, SEP];
        for bad in [
            b"".as_slice(),
            b"/a",
            b"../a",
            b"a/.",
            b"C:/x",
            b"a//b",
            b"a/",
            b".hidden",
            b"a./b",
            b"a\\b",
            b"aux 1",
            b"a:x",
            b"x.",
            b"a/\xc3\xa9",
            &[b'x'; 256],
        ] {
            assert_eq!(join(&cwd, bad, &mut path), None);
        }
        let mut too_long = [b'a'; MAX_PATH];
        too_long[127] = b'/';
        assert_eq!(join(&cwd, &too_long, &mut path), None);
        assert!(path.iter().all(|&x| x == 17));
        let n = join(&cwd, b"Mixed-Case/A_b.fcr", &mut path).unwrap();
        assert!(
            r"C:\Mixed-Case\A_b.fcr"
                .encode_utf16()
                .chain([0])
                .eq(path[..n].iter().copied())
        );
    }
    #[test]
    fn extend_drive_and_network_paths_exactly_once() {
        let mut root = [b'x' as u16; DIRECTORY];
        let mut path = [0; CAPACITY];
        for (start, extended) in [
            (r"C:\", r"\\?\C:\"),
            (r"\\Host\Share\城", r"\\?\UNC\Host\Share\城"),
            (r"\\?\C:\", r"\\?\C:\"),
            (r"\\?\UNC\Host\Share\", r"\\?\UNC\Host\Share\"),
        ] {
            root.fill(b'x' as u16);
            for (p, c) in root.iter_mut().zip(start.encode_utf16()) {
                *p = c;
            }
            for size in [247, 248, 259, 260] {
                let n = join(&root[..size - 2], b"a", &mut path).unwrap();
                let expected = if size < 248 { start } else { extended };
                assert!(expected.encode_utf16().zip(&path).all(|(a, &b)| a == b));
                assert_eq!(
                    n,
                    size + 1 + expected.encode_utf16().count() - start.encode_utf16().count()
                );
                assert_eq!(&path[n - 3..n], &[SEP, b'a' as u16, 0]);
            }
        }
        assert_eq!(join(&root, b"a", &mut path), None);
        assert_eq!(join(&[], b"a", &mut path), None);
        root[..3].copy_from_slice(&[SEP, SEP, 0xd842]); // Preserve native code units.
        let mut relative = [b'b'; MAX_PATH - 1];
        relative[3] = b'/';
        let n = join(&root[..DIRECTORY - 1], &relative, &mut path).unwrap();
        assert_eq!(path[8], 0xd842);
        assert_eq!(n, DIRECTORY + MAX_PATH + 6);
    }
}
