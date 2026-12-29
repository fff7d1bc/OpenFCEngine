//! One worker request covers a run of pending blocks. A seek can overtake
//! it. Never publish bytes beyond the first seek, marker or range boundary.
use crate::records::Records;
pub const CAPACITY: usize = 4;
pub const CHUNK: u32 = 0x6000;
pub const STRIDE: u32 = CHUNK + 20;
const POSITION: u32 = 4;
const CONSUMED: u32 = 8;
const REFERENCES: u32 = 12;
const PAYLOAD: u32 = 16;
const LOOP: u32 = u32::from_le_bytes(*b"RVWS");

/// Incoming music packets, device returns and each reader queue have the
/// same fixed capacity. A zero key never identifies a live block or packet.
#[derive(Clone, Copy)]
pub struct Queue {
    entries: [u32; CAPACITY],
    head: usize,
    count: usize,
}

impl Queue {
    pub const fn empty() -> Self {
        Self {
            entries: [0; CAPACITY],
            head: 0,
            count: 0,
        }
    }
    pub fn offer(&mut self, key: u32) -> bool {
        if self.count == CAPACITY {
            return false;
        }
        debug_assert_ne!(key, 0);
        self.entries[(self.head + self.count) % CAPACITY] = key;
        self.count += 1;
        true
    }
    fn front(&self) -> Option<u32> {
        (self.count != 0).then_some(self.entries[self.head])
    }
    pub fn take(&mut self) -> Option<u32> {
        let key = self.front()?;
        self.head = (self.head + 1) % CAPACITY;
        self.count -= 1;
        Some(key)
    }
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Stage {
    Shared,
    Switching,
    Mission,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct Read {
    pub offset: u32,
    pub bytes: u32,
}

pub struct Reader {
    pub stage: Stage,
    pub length: u32,
    pub position: u32,
    pub resource: u32,
    pub data_base: u32,
    pub stopped: bool,
    pub seen: bool,
    pub(crate) range: bool,
    active: bool,
    available: u32,
    pending: Queue,
    flight: usize,
    ready: Queue,
    output: u32,
    held: u32,
}

/// Free, delivered and device-held blocks use the link in the block
/// itself. Empty links are zero and the tail always terminates the list.
fn append(r: Records<'_>, head: &mut u32, node: u32) {
    let mut tail = *head;
    if tail == 0 {
        *head = node;
        return;
    }
    while r.u32(tail) != 0 {
        tail = r.u32(tail);
    }
    r.set_u32(tail, node);
}

impl Reader {
    pub const fn closed() -> Self {
        Self {
            stage: Stage::Shared,
            length: 0,
            position: 0,
            resource: 0,
            data_base: 0,
            stopped: false,
            seen: false,
            range: false,
            active: false,
            available: 0,
            pending: Queue::empty(),
            flight: 0,
            ready: Queue::empty(),
            output: 0,
            held: 0,
        }
    }

    pub fn open(r: Records<'_>, pool: u32) -> Self {
        let mut reader = Self {
            resource: u32::MAX - 1,
            active: true,
            seen: true,
            range: true,
            ..Self::closed()
        };
        for i in 0..CAPACITY as u32 {
            let node = pool + i * STRIDE;
            r.set_u32(node, reader.available);
            r.set_u32(node + CONSUMED, 0);
            r.set_u32(node + REFERENCES, 0);
            reader.available = node;
        }
        reader
    }

    pub fn switching(&self) -> bool {
        self.stage == Stage::Switching && self.output == 0
    }
    pub fn switch(&mut self, length: u32) {
        self.length = length;
        self.position = 0;
        self.data_base = 0;
        self.stopped = false;
        self.stage = Stage::Mission;
    }
    pub fn output(&self) -> u32 {
        self.output
    }
    pub fn ready(&self) -> u32 {
        self.ready.count as u32
    }
    pub fn busy(&self) -> bool {
        self.flight != 0
    }
    pub fn discard(&mut self) {
        self.flight = 0;
    }

    /// Only a visit from the parser replenishes the pending queue.
    /// Completion alone may immediately retry the remaining pending run.
    pub fn replenish(&mut self, r: Records<'_>) {
        if self.stopped {
            return;
        }
        while self.available != 0 {
            let node = self.available;
            self.available = r.u32(node);
            r.set_u32(node, 0);
            assert!(self.pending.offer(node));
        }
    }

    pub fn submit(&mut self, r: Records<'_>) -> Option<Read> {
        if self.busy() || self.stopped {
            return None;
        }
        let first = self.pending.front()?;
        r.set_u32(first + POSITION, self.position);
        self.flight = self.pending.count;
        Some(Read {
            offset: self.position,
            bytes: self.flight as u32 * CHUNK,
        })
    }

    fn recycle(&mut self, r: Records<'_>, node: u32) {
        r.set_u32(node + REFERENCES, 0);
        append(r, &mut self.available, node);
    }

    /// A short final block succeeds at exact EOF, even if it is empty.
    /// Only a full, clean shared EOF promotes the next file.
    fn finish(&mut self, r: Records<'_>, node: u32, count: u32) -> bool {
        let next = self.position.wrapping_add(count);
        if self.position != r.u32(node + POSITION) || (next != self.length && count != CHUNK) {
            self.recycle(r, node);
            return false;
        }
        if next == self.length {
            self.stopped = true;
            if self.stage == Stage::Shared && count == CHUNK {
                self.stage = Stage::Switching;
            } else {
                self.range = false;
            }
        }
        self.position = next;
        if self.range && next == self.data_base {
            self.range = false;
            self.stopped = true;
        }
        if self.resource != u32::MAX && r.u32(node + PAYLOAD) == LOOP {
            if self.seen {
                self.stopped = true;
                self.recycle(r, node);
                return false;
            }
            self.seen = true;
        }
        assert!(self.ready.offer(node));
        !self.stopped
    }

    pub fn complete(&mut self, r: Records<'_>, mut bytes: &[u8]) {
        for i in 0..self.flight {
            let node = self.pending.take().expect("pending archive block");
            if i != 0 {
                r.set_u32(node + POSITION, self.position);
            }
            let count = bytes.len().min(CHUNK as usize);
            r.write_bytes(node + PAYLOAD, &bytes[..count]);
            bytes = &bytes[count..];
            if !self.finish(r, node, count as u32) {
                break;
            }
        }
        self.flight = 0;
    }

    /// A replay can hold a completed batch. In particular zero must
    /// leave the head untouched until the recorded number is available.
    pub fn deliver(&mut self, r: Records<'_>, limit: u32) -> u32 {
        let count = limit.min(self.ready());
        for _ in 0..count {
            let node = self.ready.take().expect("completed archive block");
            r.set_u32(node, 0);
            append(r, &mut self.output, node);
        }
        count
    }

    pub fn advance(&mut self, r: Records<'_>, node: u32) {
        debug_assert_eq!(self.output, node);
        self.output = r.u32(node);
        r.set_u32(node, 0);
        r.set_u32(node + CONSUMED, 0);
        if (r.u32(node + REFERENCES) as i32) <= 0 {
            self.recycle(r, node);
        } else {
            append(r, &mut self.held, node);
        }
    }

    pub fn retain(&self, r: Records<'_>, node: u32, packet: u32) {
        r.set_u32(node + REFERENCES, r.u32(node + REFERENCES).wrapping_add(1));
        r.set_u32(packet, node);
    }

    /// The device can acknowledge a packet after close. While the pool
    /// is live, always sweep successors before returning the head itself.
    pub fn release(&mut self, r: Records<'_>, packet: u32) {
        if !self.active {
            return;
        }
        let count = r.u32(packet) + REFERENCES;
        r.set_u32(count, r.u32(count).wrapping_sub(1));
        if self.held == 0 {
            return;
        }
        let mut current = self.held;
        while r.u32(current) != 0 {
            let node = r.u32(current);
            if r.u32(node + REFERENCES) != 0 {
                current = node;
            } else {
                r.set_u32(current, r.u32(node));
                r.set_u32(node, 0);
                self.recycle(r, node);
            }
        }
        if r.u32(self.held + REFERENCES) == 0 {
            let head = self.held;
            self.held = r.u32(head);
            r.set_u32(head, 0);
            self.recycle(r, head);
        }
    }
}
