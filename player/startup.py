"""Plan the English Windows player's data reads. No executable instructions are used."""
from hashlib import sha256
from pathlib import Path
import json
import re
import sys

TOOLS = Path(__file__).resolve().parent
sys.path.insert(0, str(TOOLS.parent/'tools'))
from pause_resource import DIALOG_RVA, pause_template

# The installed and CD editions contain the same nine effects. Hash
# samples in resource order. Material outside these slices is never read.
IMAGE_SIZE = 672256
MENU_SHA256 = 'f696a33885602b79f311604ee25f9f20db865674ec4c11befb2aef6ab4b9fac3'
IDENTITY = 'b7caec7d5e40bd651c7f93896060139be9a68ec553e1148303481ab52bd043a5'
BUFFER_SHA256 = '76469551bd06851ebd8ab0279eb6870e4b3acaf2094731c15f18c0159dfffe34'
# Resource IDs 154 through 162. Each range starts at the first PCM sample.
SOUNDS = ((0x9f314, 669), (0x9f5e0, 1751), (0x9fce4, 989),
          (0xa00f0, 2936), (0xa0c94, 1821), (0xa13e0, 2085),
          (0xa1c34, 2397), (0xa25c0, 896), (0xa296c, 5803))


def require(condition, message):
    if not condition:
        raise ValueError(message)


def services():
    slots = set()
    rows = []
    for line in (TOOLS/'services.txt').read_text(encoding='ascii').splitlines():
        address, name = line.split()
        slot = int(address, 16)
        require(slot not in slots and 0x514424 <= slot < 0x514770 and not slot % 4
                and re.fullmatch(r'[A-Za-z0-9._#]+', name), 'Invalid host service')
        slots.add(slot)
        rows.append((slot, name))
    require(len(rows) == 200, 'Incomplete service list')
    return rows


def plan():
    """Only the engine's command window resides in the simulated image."""
    pause = pause_template()
    parts = [(0x400000+DIALOG_RVA, 0, len(pause))]
    reads, effects = [], []
    offset = len(pause)
    end = 0
    for src, size in SOUNDS:
        require(end <= src < src+size <= IMAGE_SIZE, 'Invalid menu audio range')
        reads.append((src, offset, size))
        effects.append((offset, size))
        offset += size
        end = src+size
    result = parts, effects, reads, pause, offset
    require(contract(result, services()) == IDENTITY, 'Unexpected startup mapping')
    return result


def contract(info, hosts):
    parts, effects, reads, pause, size = info
    raw = json.dumps([parts, effects, reads, pause.hex(), size, hosts, BUFFER_SHA256],
                     separators=(',', ':')).encode('ascii')
    return sha256(raw).hexdigest()


def header():
    # Resolve typed startup references through the same callback registry
    # that builds the host adapters. No callback address comes from an asset.
    from sources import entries
    parts, effects, reads, pause, size = plan()
    hosts = services()
    lines = ['/* Generated startup definitions. */',
             f'#define FC_STARTUP_ID "{IDENTITY}"',
             f'#define FC_DIALOG_SIZE {len(pause)}',
             '#define FC_NATIVE_INITIAL_VALUES 1']
    lines += [f'#define FC_ENTRY_{name} {pc:#x}u' for pc, (_, name) in entries().items()]
    dialog_rows = [','.join(map(str, pause[i:i+32]))+',' for i in range(0, len(pause), 32)]
    lines += ['#ifndef FC_INSTALLED_DATA', '#error "Select installed data"', '#endif',
              f'#define FC_MENU_SHA256 "{MENU_SHA256}"',
              f'#define FC_MENU_SOURCE_SIZE {IMAGE_SIZE}',
              f'static unsigned char initial_data[{size}];',
              f'#define FC_PAUSE_OFFSET {parts[-1][1]}',
              'static const unsigned char command_dialog[] = {', *dialog_rows, '};',
              'static const struct { unsigned source,offset,size; } data_reads[] = {']
    lines += ['{%#x,%d,%d},'%row for row in reads]
    lines += ['};', 'static const struct { unsigned va,offset,size; } startup_parts[] = {']
    lines += ['{%#x,%d,%d},'%row for row in parts]
    lines += ['};', 'static const struct { unsigned slot; const char *name; } services[] = {']
    lines += ['{%#x,"%s"},'%row for row in hosts]
    lines += ['};', 'static const struct { unsigned offset,size; } effects[] = {']
    lines += ['{%d,%d},'%row for row in effects]
    lines.append('};')
    return ('\n'.join(lines)+'\n').encode('ascii')
