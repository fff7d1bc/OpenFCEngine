"""Plan the English Windows player's data reads. No executable instructions are used."""
from hashlib import sha256
import json
from pathlib import Path

# Only the nine menu sound effects come from the original executable.
# The build records file ranges and a digest. The player supplies the bytes.
IMAGE_SIZE = 672256
MENU_SHA256 = 'f696a33885602b79f311604ee25f9f20db865674ec4c11befb2aef6ab4b9fac3'
IDENTITY = '319164a8b104331e9334e5943bd27bd0a33d7494595b9586d20f819c0a7bf68e'
# Resource IDs 154 through 162. Each range starts at the first PCM sample.
SOUNDS = ((0x9f314, 669), (0x9f5e0, 1751), (0x9fce4, 989),
          (0xa00f0, 2936), (0xa0c94, 1821), (0xa13e0, 2085),
          (0xa1c34, 2397), (0xa25c0, 896), (0xa296c, 5803))


def require(condition, message):
    if not condition:
        raise ValueError(message)


def plan():
    reads = []
    offset = end = 0
    for src, size in SOUNDS:
        require(end <= src < src+size <= IMAGE_SIZE, 'Invalid menu audio range')
        reads.append((src, offset, size))
        offset += size
        end = src+size
    layout = json.dumps([IMAGE_SIZE, SOUNDS, MENU_SHA256], separators=(',', ':')).encode('ascii')
    require(sha256(layout).hexdigest() == IDENTITY, 'Unexpected startup mapping')
    return reads, offset


def header():
    """Authenticate the Rust range table used by the installed sound reader."""
    data = (Path(__file__).resolve().parents[1]/'rust/src/sound_bank/layout.rs').read_bytes()
    require(sha256(data).hexdigest() == "cbca9018047663cdad7f2e28273ed73c0d4b7ac7e86977b4a9840ee7ea0290a2",
            'Changed menu audio layout')
    return data
