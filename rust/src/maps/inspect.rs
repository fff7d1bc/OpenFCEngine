//! An archive has a control record followed by fixed-size physical blocks.
//! One logical resource can span many data packets and many blocks. Keep
//! only the fields needed to identify an actor or screen a custom PA map.
//! This pass never evaluates scripts or decodes streamed media.
#![forbid(unsafe_code)]
use core::ffi::CStr;

pub const BLOCK: usize = 0x6000;
const CONTROL: usize = 24;
const PREFIX: usize = 37; // player team is the byte at tACT + 36
pub type Result<T = ()> = core::result::Result<T, &'static CStr>;

pub trait Input {
    fn read(&mut self, bytes: &mut [u8]) -> bool;
    fn length(&mut self) -> Option<i64>;
    fn rewind(&mut self) -> bool;
}

fn word(bytes: &[u8], offset: usize) -> u32 {
    u32::from_le_bytes(bytes[offset..offset + 4].try_into().unwrap())
}
// Stored in little-endian order with the first character in the high byte.
fn tag(bytes: &[u8], offset: usize) -> [u8; 4] {
    word(bytes, offset).to_be_bytes()
}

struct Header {
    kind: [u8; 4],
    #[cfg(any(test, feature = "module-tests"))]
    id: u32,
    length: u32,
}

impl Header {
    fn parse(bytes: &[u8]) -> Result<Self> {
        if bytes.len() < 56
            || u64::from(word(bytes, 48)) + u64::from(word(bytes, 52)) > (bytes.len() - 56) as u64
        {
            return Err(c"INVALID RESOURCE HEADER.");
        }
        let length = word(bytes, 32);
        if length == 0 {
            return Err(c"EMPTY MISSION RESOURCE.");
        }
        Ok(Self {
            kind: tag(bytes, 24),
            #[cfg(any(test, feature = "module-tests"))]
            id: word(bytes, 28),
            length,
        })
    }
    #[cfg(any(test, feature = "module-tests"))]
    fn actor(&self) -> bool {
        matches!(&self.kind, b"Cact" | b"Csac")
    }
}

struct Pending {
    header: Header,
    used: u32,
    first: [u8; PREFIX],
}
impl Pending {
    fn nested(&self, kind: &[u8; 4], minimum: u32) -> Option<u32> {
        let size = word(&self.first, 4);
        ((minimum..=self.header.length).contains(&size) && &tag(&self.first, 0) == kind)
            .then_some(size)
    }
    fn append(&mut self, body: &[u8]) -> Result<bool> {
        if body.len() > (self.header.length - self.used) as usize {
            return Err(c"INVALID RESOURCE LENGTH.");
        }
        if let Some(tail) = self.first.get_mut(self.used as usize..) {
            let n = tail.len().min(body.len());
            tail[..n].copy_from_slice(&body[..n]);
        }
        self.used += body.len() as u32;
        Ok(self.used == self.header.length)
    }
}

#[derive(Default)]
struct Assault {
    teams: u8,
    sections: u32,
    expected: u32,
    routes: bool,
    templates: bool,
    models: bool,
    textures: bool,
    programs: bool,
    functions: bool,
    control: bool,
}
impl Assault {
    fn accept(&mut self, item: &Pending) -> Result {
        let b = &item.first;
        match &item.header.kind {
            b"Cact" | b"Csac" => {
                let n = item.nested(b"tACT", 28).ok_or(c"INVALID ACTOR RECORD.")?;
                if &item.header.kind == b"Csac" {
                    self.templates = true;
                } else if word(b, 12) == 1 {
                    if n < PREFIX as u32 {
                        return Err(c"INVALID PLAYER START.");
                    }
                    // Only the two opposing PA starts count. Co-op starts share team 31.
                    if matches!(b[36], 1 | 2) {
                        self.teams |= b[36];
                    }
                }
            }
            b"Cptc" => {
                let n = item.nested(b"GRDB", 44).ok_or(c"INVALID TERRAIN GRID.")?;
                let (w, h) = (word(b, 16), word(b, 20));
                if w == 0 || h == 0 || w > (n - 44) / 4 / h {
                    return Err(c"INVALID TERRAIN GRID.");
                }
                self.expected = word(b, 12);
            }
            b"Ctil" => {
                item.nested(b"Sect", 1488)
                    .ok_or(c"INVALID TERRAIN SECTION.")?;
                self.sections += 1;
            }
            b"Cnet" => {
                let n = item.nested(b"ODtN", 16).ok_or(c"INVALID ROUTE DATA.")?;
                let nodes = u16::from_le_bytes([b[14], b[15]]);
                if n != 16 + 12 * u32::from(nodes) {
                    return Err(c"INVALID ROUTE DATA.");
                }
                self.routes |= nodes != 0;
            }
            b"Cfun" => {
                item.nested(b"tFUN", 12)
                    .ok_or(c"INVALID MISSION FUNCTIONS.")?;
                self.functions = true;
            }
            b"RPNS" => self.programs = true,
            b"Cobj" => self.models = true,
            b"Cbmp" => self.textures = true,
            b"Cctr" => self.control = true,
            _ => {}
        }
        Ok(())
    }
    fn finish(self) -> Result {
        if self.teams != 3 {
            return Err(c"PA REQUIRES TWO OPPOSING STARTS.");
        }
        if self.sections == 0 || self.sections != self.expected {
            return Err(c"INCOMPLETE TERRAIN.");
        }
        if !self.routes {
            return Err(c"NO PA ROUTES.");
        }
        if !self.programs || !self.functions {
            return Err(c"MISSING MISSION SCRIPTS.");
        }
        if !self.templates || !self.models || !self.textures || !self.control {
            return Err(c"MISSING MISSION RESOURCES.");
        }
        Ok(())
    }
}

fn block(
    mut bytes: &[u8],
    open: &mut Option<Pending>,
    accept: &mut impl FnMut(&Pending) -> Result,
) -> Result {
    while !bytes.is_empty() {
        if bytes.len() == 4 && tag(bytes, 0) == *b"FILL" {
            return Ok(());
        }
        if bytes.len() < 8 {
            return Err(c"INCOMPLETE MISSION BLOCK.");
        }
        let size = word(bytes, 4) as usize;
        if !(8..=bytes.len()).contains(&size) {
            return Err(c"INVALID MISSION BLOCK.");
        }
        let (packet, tail) = bytes.split_at(size);
        bytes = tail;
        match &tag(packet, 0) {
            b"FILL" => continue,
            b"SHOC" if size >= 20 => {}
            b"SHOC" => return Err(c"INVALID RESOURCE HEADER."),
            _ => return Err(c"INVALID MISSION BLOCK."),
        }
        match &tag(packet, 16) {
            b"SHDR" => {
                if open.is_some() {
                    return Err(c"INCOMPLETE MISSION RESOURCE.");
                }
                *open = Some(Pending {
                    header: Header::parse(packet)?,
                    used: 0,
                    first: [0; PREFIX],
                });
            }
            b"SDAT" => {
                let item = open.as_mut().ok_or(c"INVALID RESOURCE LENGTH.")?;
                if item.append(&packet[20..])? {
                    accept(item)?;
                    *open = None;
                }
            }
            _ => return Err(c"UNKNOWN RESOURCE RECORD."),
        }
    }
    Ok(())
}

fn scan(file: &mut impl Input, mut accept: impl FnMut(&Pending) -> Result) -> Result {
    let mut bytes = [0u8; BLOCK];
    if !file.read(&mut bytes[..CONTROL])
        || tag(&bytes, 0) != *b"CTRL"
        || word(&bytes, 4) != CONTROL as u32
    {
        return Err(c"EXPECTED A COMPILED PC MISSION.");
    }
    let length = file.length().ok_or(c"CANNOT READ MISSION FILE.")?;
    if !(0..=i64::from(i32::MAX)).contains(&length) {
        return Err(c"UNSUPPORTED MISSION SIZE.");
    }
    let main = word(&bytes, 20) as usize;
    let declared = main + word(&bytes, 16) as usize + word(&bytes, 12) as usize;
    let length = length as usize;
    // Some custom compilers exclude CTRL from the music length. Both
    // conventions place the end of the main stream on a block boundary.
    if main == 0
        || !main.is_multiple_of(BLOCK)
        || !length.is_multiple_of(BLOCK)
        || (length != declared && length != declared + CONTROL)
    {
        return Err(c"INCOMPLETE PC MISSION FILE.");
    }
    let mut open = None;
    for n in 0..main / BLOCK {
        let data = if n == 0 {
            &mut bytes[CONTROL..]
        } else {
            &mut bytes[..]
        };
        if !file.read(data) {
            return Err(c"INCOMPLETE PC MISSION FILE.");
        }
        block(data, &mut open, &mut accept)?;
    }
    if open.is_some() {
        return Err(c"INCOMPLETE MISSION RESOURCE.");
    }
    if main < length && (!file.read(&mut bytes[..4]) || tag(&bytes, 0) != *b"SWVR") {
        return Err(c"INVALID MISSION STREAM.");
    }
    Ok(())
}

fn rewind(file: &mut impl Input) -> Result {
    file.rewind()
        .then_some(())
        .ok_or(c"CANNOT READ MISSION FILE.")
}
pub fn assault(file: &mut impl Input) -> Result {
    let mut checks = Assault::default();
    scan(file, |item| checks.accept(item))?;
    checks.finish()?;
    rewind(file)
}

#[cfg(any(test, feature = "module-tests"))]
pub fn actors(file: &mut impl Input, mut visit: impl FnMut(bool, u32, u8) -> bool) -> Result {
    scan(file, |item| {
        if !item.header.actor() {
            return Ok(());
        }
        item.nested(b"tACT", 28)
            .ok_or(c"EXPECTED A LEADING tACT RECORD.")?;
        let id = item.header.id;
        if id == 0 || word(&item.first, 8) != id {
            return Err(c"ZERO OR MISMATCHED ACTOR ID.");
        }
        if !visit(&item.header.kind == b"Csac", id, item.first[12]) {
            return Err(c"MISSION ACTOR VISITOR STOPPED.");
        }
        Ok(())
    })?;
    rewind(file)
}
#[cfg(test)]
mod tests;
