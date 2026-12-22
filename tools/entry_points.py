"""Generate small C call adapters for the engine's native Windows entry points."""
import re


# The formatter and parser share unit 37. Leave their implementation
# and the dispatch data on the established build settings.
CALLBACK_UNITS = frozenset(f'recomp_{n:04d}.c' for n in range(42) if n != 37)


def parse_entries(table):
    """Read the callback ID, build group and C implementation as one record."""
    owners = set()
    rows = {}
    for line in table.splitlines():
        match = re.fullmatch(r'([a-fA-F0-9]{8}) ([0-9]{2}) ([A-Za-z0-9_]+)', line)
        if not match:
            raise ValueError('Malformed callback record '+line)
        pc, unit, function = int(match[1], 16), int(match[2]), match[3]
        if not pc or pc in rows or unit >= 42 or function in owners:
            raise ValueError('Invalid or duplicate callback '+match[1])
        owners.add(function)
        rows[pc] = (unit, function)
    if not rows.keys() >= WIDE.keys():
        raise ValueError('Missing view callbacks')
    return rows


def compiler_options(name):
    """Only for the complete native player, never a partial PC selection."""
    flags = []
    if name == 'recomp_0012.c':
        flags.extend(('-DFC_MUZZLE_POLICY=1', '-DFC_MUZZLE_DIAGNOSTICS=0'))
    if name in CALLBACK_UNITS:
        # RECOMP_ENTER also loads four local flag copies. In simple
        # callbacks the guest consumes the globals directly.
        flags.append('-O2')
    return flags


def declarations(pcs):
    # Guest names remain the ABI of the handwritten methods. In particular
    # no declaration or fallback symbol is provided for a disabled address.
    return ('#pragma once\n#include <stdint.h>\n\n' +
            ''.join(f'void sub_{pc:08X}(void);\n' for pc in pcs))


def named_declarations(rows):
    """Let callers name an implementation while entering through its adapter.

    A direct call to fc_guest_* would bypass entry hooks and the view wrappers.
    FC_ENTRY also works when passing a callback as a function pointer.
    """
    pcs = sorted(rows)
    return (declarations(pcs) + '\n#define FC_ENTRY(fn) fc_entry_ ## fn\n' +
            ''.join(f'#define fc_entry_fc_guest_{rows[pc][1]} sub_{pc:08X}\n' for pc in pcs))


def dispatch(pcs):
    rows = ''.join(f'    {{ 0x{pc:08X}u, sub_{pc:08X} }},\n' for pc in pcs)
    return ('#include "recomp_types.h"\n#include "recomp_funcs.h"\n\n'
            'const recomp_dispatch_entry_t recomp_dispatch_table[] = {\n' +
            rows + '};\n\n' +
            f'const uint32_t recomp_dispatch_count = {len(pcs)};\n')


# These bridges share a single copy of the format guard and parser.
# Place them after the unit-37 public entries, as in the qualified release.
FORMAT_API = '''
int fc_native_format_allowed(uint32_t address,int console) {
    return fc_format_allowed(address,console);
}

void fc_native_crt_format(void) {
    fc_crt_format();
}
'''

WIDE = {
    0x4280a0: ('fc_project_stock_entry','fc_wide_model'),
    0x453360: ('fc_view_stock_entry','fc_wide_terrain'),
}


def adapter(pc, target):
    public = f'sub_{pc:08X}'
    symbol = WIDE[pc][0] if pc in WIDE else public
    lines = [f'void {symbol}(void) {{']
    if pc == 0x453360:
        # The terrain pass sees the caller frame before the observer runs.
        lines.append('    fc_shadow_begin(g_esp);')
    # RECOMP_ENTER captures the lazy arithmetic flags and invokes the player hooks.
    # This includes input, replay and scene hooks even in a release build.
    lines.extend(['    uint32_t _flag_a, _flag_b, _flag_k, _cf;',
                  f'    RECOMP_ENTER(0x{pc:08X}u);',
                  f'    fc_guest_{target}();',
                  '    return;',
                  '}'])
    if pc in WIDE:
        # The callback, not this outer dispatch, owns the single observer.
        lines.extend(['', f'void {public}(void) {{ {WIDE[pc][1]}({symbol}); }}'])
    return '\n'.join(lines)+'\n'


def unit_source(unit, records):
    includes = ['recomp_types.h', 'recomp_funcs.h']
    if unit in (12,26):
        includes.append('rendering/opengl/wide.h')
    if unit == 26:
        includes.append('rendering/opengl/shadow.h')
    if unit == 37:
        includes.extend(('core/startup/rewrite_formatter.h','platform/runtime/rewrite_parser.h'))
    lines = ['/* Native Windows entry points. External calls retain the guest ABI. */',
             '#ifndef RECOMP_TRACE',
             '#error "Windows entry hooks are required for normal play"',
             '#endif']
    lines.extend(f'#include "{name}"' for name in includes)
    # Prototype each implementation locally. Do not let per-family debug
    # headers, or their conditional declarations, select a second policy.
    lines.extend(f'void fc_guest_{target}(void);' for pc,target in records)
    lines.append('')
    chunks = ['\n'.join(lines)+'\n']
    chunks.extend(adapter(pc, target)+'\n' for pc,target in records)
    if unit == 37:
        chunks.append(FORMAT_API)
    return ''.join(chunks)
