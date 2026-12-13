#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Leonardo Roman da Rosa
"""bankmap.py - print NextHack's memory budget: the code banks, the resident
half, and the Bank-5 tenant map -- with overlap detection.

Why this exists: Bank 5 (always mapped at 0x4000-0x7FFF on both targets) is
carved up by hand-picked addresses -- since 2026-11-21 one table per target in
src/memmap.h, read here. When one tenant grows, the others do NOT move, and
nothing in the build catches the collision. That is exactly how PREV_VIS ended up sitting INSIDE fov_pool for
two releases (0.10.0 grew the pool 4->12 slots; the repaint copy at 0x6C00 then
silently corrupted two parked levels' fog of war).

Every size here is DERIVED from the sources (NTILES, FOV_SLOTS, MAXINV, MAPW/H,
BFSQ_SIZE...), so growing a constant moves the map and the overlap check
follows. Do not hard-code sizes.

Usage:
    python tools/bankmap.py            # both targets, full report
    python tools/bankmap.py --check    # exit 1 on any overlap (CI/build guard)
    python tools/bankmap.py next|zx128 # one target
"""

import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, 'src')

BANK_SIZE = 16384
SP_INIT = 0xBFF0              # REGISTER_SP (zpragma*.inc): where SP starts...
STACK_RESERVE = 512           # ...and grows DOWN into, so this much is spoken for
STACK_FLOOR = SP_INIT - STACK_RESERVE   # $BDF0 -- what resident must end below.
# Reporting headroom to SP instead overstated it by the whole reserve (512 B),
# which is most of what is left: at __BSS_END=$BCDD it read 787 B free when 275
# was the truth. The printed figure now hits 0 exactly where the reserve begins.


# ---------------------------------------------------------------- source scan

def _read(name):
    with open(os.path.join(SRC, name), encoding='utf-8', errors='replace') as f:
        return f.read()


def const(name, files, default=None):
    """Value of a #define <name> <int> found in the first file that has it."""
    for fn in files:
        try:
            text = _read(fn)
        except OSError:
            continue
        m = re.search(r'^#define\s+%s\s+\(?(\d+)' % re.escape(name),
                      text, re.M)
        if m:
            return int(m.group(1))
    if default is not None:
        return default
    sys.exit('bankmap: constant %s not found in %s' % (name, ', '.join(files)))


def mm(name, target):
    """MM_<name> for target ('next', 'zx128' or 'msx') out of src/memmap.h:
    the #define in that target's block, its value hex or another MM_ name of
    the same block (the Next's secret.c labels are `MM_SEEN MM_DIST`)."""
    guard = {'next': '__ZXNEXT', 'zx128': '__SPECTRUM', 'msx': '__MSX__'}[target]
    m = re.search(r'^#(?:el)?if\s+defined\(%s\)\s*$(.*?)^#(?:elif|else|endif)\b'
                  % guard, _read('memmap.h'), re.M | re.S)
    if not m:
        sys.exit('bankmap: memmap.h has no block for %s' % target)
    vals = dict(re.findall(r'^#define\s+(MM_\w+)\s+(\S+)', m.group(1), re.M))
    v, seen = 'MM_' + name, set()
    while v.startswith('MM_'):
        if v in seen or v not in vals:
            sys.exit('bankmap: memmap.h has no %s for %s' % (v, target))
        seen.add(v)
        v = vals[v]
    return int(v, 16)


def obj_size():
    """sizeof(obj_t), counted from its typedef in item_int.h. It was a literal 5
    until a stack count made it 6 (1.9), and the literal would have drawn the
    128K's inv[] 26 B short -- right where it ends 4 B under dist[]. Every
    member must be a byte: anything wider makes this refuse, not guess."""
    m = re.search(r'typedef struct \{(.*?)\}\s*obj_t;', _read('item_int.h'), re.S)
    if not m:
        sys.exit('bankmap: obj_t not found in item_int.h')
    body = re.sub(r'/\*.*?\*/', '', m.group(1), flags=re.S)
    fields = re.findall(r'^\s*(\w+)\s+\w+\s*;', body, re.M)
    if not fields or any(t not in ('uint8_t', 'int8_t', 'char') for t in fields):
        sys.exit('bankmap: obj_t has a member that is not a byte: %s' % fields)
    return len(fields)


def asm_equ(symbol, filename):
    text = _read(filename)
    m = re.search(r'^%s\s+equ\s+0x([0-9A-Fa-f]+)' % re.escape(symbol),
                  text, re.M)
    return int(m.group(1), 16) if m else None


# ------------------------------------------------------------- the tenant map

def bank5_map(target):
    """[(start, size, name, note)] for Bank 5, derived from the sources. For
    'msx' it is page 0 (0x0000-0x3FFF), the RAM that holds the 128K's Bank-5
    buffers there (memmap.h): no ULA, but the restart vectors, the interrupt
    handler's key latch and the attribute -> colour table. The MSX is not in
    this tool's report yet; the fuzzer (fuzzcfg.py) reads it for its guards."""
    ntiles = const('NTILES', ['platform.h'])
    maxinv = const('MAXINV', ['item_int.h', 'item.c'])
    mapw = const('MAPW', ['level.h'])
    maph = const('MAPH', ['level.h'])
    fov_slots = const('FOV_SLOTS', ['levelfov.c'])
    fov_bytes = (mapw * maph + 7) // 8
    bfsq_size = const('BFSQ_SIZE', ['monster_ai.c'])
    dug_max = const('DUG_MAX', ['levelfov.c'])
    objsz = obj_size()             # obj_t: otyp, ench, ero, worn, buc, qty

    dist_a = mm('DIST', target)
    bfsq_a = mm('BFSQ', target)
    # the pick-axe's tunnels (1.6): a count byte, then 3 B a dug cell
    items = [(mm('DUG_POOL', target), 1 + dug_max * 3, 'dug_pool',
              'count + DUG_MAX %d x 3 B' % dug_max)]

    if target == 'next':
        tm_w, tm_h = 80, 32
        items += [
            (0x4000, (128 + ntiles) * 32, 'tile definitions',
             '128 font + %d graphic, 32 B each (4bpp)' % ntiles),
            (mm('INV', target), maxinv * objsz, 'inv[]',
             'MAXINV %d x %d B' % (maxinv, objsz)),
            (0x5C00, 0, '-- NextZXOS sysvars --', 'tile defs must end below here'),
            (0x6000, tm_w * tm_h * 2, 'tilemap',
             '%dx%d cells x 2 B' % (tm_w, tm_h)),
            (dist_a, mapw * maph, 'dist[] (BFS)', 'MAPW*MAPH'),
            (bfsq_a, bfsq_size * 2, 'bfsq[] (BFS)', 'BFSQ_SIZE %d x 2 B' % bfsq_size),
        ]
    else:
        tm_w = 32
        udg = mm('UDG_BITMAP', target)
        # puttile_asm.asm is the 128K's: the MSX blits in platform_msx.c
        udg_asm = asm_equ('UDG_BITMAP', 'puttile_asm.asm') if target == 'zx128' else None
        note = 'NTILES %d x 8 B' % ntiles
        if udg_asm is not None and udg_asm != udg:
            note += '  !! puttile_asm.asm disagrees with memmap.h: 0x%04X' % udg_asm
        # the mirrored-UDG annex (T_HERO_R..): ids past the range inv blocks,
        # reached by the blit's own udg_bitmap + (id-128)*8 formula
        mir = re.findall(r'#define\s+T_\w+_R\s+(\d+)', _read('platform.h'))
        font = mm('FONT_RAM', target)
        font_asm = asm_equ('FONT_RAM', 'puttile_asm.asm') if target == 'zx128' else None
        fnote = 'codes 32..127 x 8 B, copied in by tm_init'
        if font_asm is not None and font_asm != font:
            fnote += '  !! puttile_asm.asm disagrees with memmap.h: 0x%04X' % font_asm
        if target == 'zx128':
            items += [
                (0x4000, 6144, 'ULA pixel bitmap', 'SCRN_BASE'),
                (0x5800, 768, 'ULA attributes', 'ATTR_BASE'),
            ]
        else:
            items += [
                (0x0000, 0x100, 'restart vectors', 'the interrupt jump at 0x0038'),
                (mm('FLAGS', target), 1, 'key latch', 'MM_FLAGS, the handler\'s'),
                (mm('ATTR_COL', target), 128, 'attr_col', 'attribute -> colour byte'),
                (mm('BFX', target), const('BFX_SIZE', ['sfx.c']), 'bfx_buf',
                 'sfx.c: the effect being played'),
                (mm('KEYS', target), 176, 'keys',
                 'platform_msx.c: 88 keys, plain then SHIFT'),
                (mm('TX_PTR', target), 256, 'tx_ptr',
                 'platform.c: each text-dictionary entry, 128 words'),
                (mm('TX_LEN', target), 128, 'tx_len',
                 'platform.c: ... and its length'),
            ]
        items += [
            (font, 96 * 8, 'font', fnote),
            (mm('VIEW_SHADOW', target), maph * tm_w * 2, 'VIEW_SHADOW',
             'MAPH %d x %d cols x 2 B' % (maph, tm_w)),
            (mm('SSHADOW', target), 2 * tm_w * 2, 'SSHADOW',
             'status rows 22-23'),
            (udg, ntiles * 8, 'udg_bitmap', note),
            (mm('INV', target), maxinv * objsz, 'inv[]',
             'MAXINV %d x %d B' % (maxinv, objsz)),
        ]
        if mir:
            ids = sorted(int(i) for i in mir)
            items.append((udg + (ids[0] - 128) * 8, len(ids) * 8,
                          'mirrored UDG annex',
                          'ids %d-%d, via udg_bitmap+(id-128)*8'
                          % (ids[0], ids[-1])))
        items += [
            (mm('FOV_POOL', target), fov_slots * fov_bytes, 'fov_pool',
             'FOV_SLOTS %d x %d B' % (fov_slots, fov_bytes)),
            (mm('PREV_VIS', target), fov_bytes, 'PREV_VIS',
             'one vis bitmap'),
            (dist_a, mapw * maph, 'dist[] (BFS)', 'MAPW*MAPH'),
            (bfsq_a, bfsq_size * 2, 'bfsq[] (BFS)', 'BFSQ_SIZE %d x 2 B' % bfsq_size),
            # draw_map's full path (dm_row in puttile_asm.asm): the cells it
            # painted a monster on, and its char -> tile table
            (mm('MON_MAP', target), fov_bytes, 'MON_MAP',
             'drawn monsters, 1 bit a cell'),
        ]
        ctab = mm('DM_CTAB', target)
        ctab_asm = asm_equ('DM_CTAB', 'puttile_asm.asm') if target == 'zx128' else None
        note = 'dm_row: char -> tile'
        if ctab_asm is not None and ctab_asm != ctab:
            note += '  !! puttile_asm.asm disagrees with memmap.h: 0x%04X' % ctab_asm
        items.append((ctab, 128, 'DM_CTAB', note))

    return sorted(items, key=lambda t: (t[0], t[1]))


def report_bank5(target):
    items = bank5_map(target)
    print('  Bank 5 (0x4000-0x8000, always mapped) -- %s' % target)
    overlaps = []
    prev_end = 0x4000
    prev_name = 'start of bank'
    for start, size, name, note in items:
        end = start + size
        if size and start < prev_end:
            overlaps.append((name, prev_name, start, prev_end))
            flag = '  <== OVERLAPS %s' % prev_name
        elif size and start > prev_end:
            flag = '   (%d B free above %s)' % (start - prev_end, prev_name)
        else:
            flag = ''
        if size:
            print('    0x%04X-0x%04X  %-22s %5d B  %s%s'
                  % (start, end, name, size, note, flag))
            prev_end, prev_name = end, name
        else:
            print('    0x%04X         %-22s        %s' % (start, name, note))
    tail = 0x8000 - prev_end
    if tail > 0:
        print('    0x%04X-0x8000  %-22s %5d B  free tail'
              % (prev_end, '(free)', tail))
    return overlaps


# ------------------------------------------------------------- the code banks

def report_code_banks(prefix, label):
    """Sizes of the emitted per-bank binaries (the linker overflows silently)."""
    print('  Code banks -- %s' % label)
    found = False
    over = []
    seen = set()
    for fn in sorted(os.listdir(ROOT)):
        m = re.match(r'^%s_((?:PAGE|BANK)_\w+)\.bin$' % re.escape(prefix), fn)
        if not m:
            continue
        name = m.group(1)
        # the Next's BANK_16..21 are the Layer 2 image thirds, not code
        if prefix == 'nexthack' and re.match(r'^BANK_(1[6-9]|2[01])$', name):
            continue
        size = os.path.getsize(os.path.join(ROOT, fn))
        free = BANK_SIZE - size
        found = True
        n = re.match(r'^BANK_(\d+)$', name)
        if n:
            seen.add(int(n.group(1)))
        if free < 0:
            over.append((name, -free))
            note = '  <== OVERFLOWS by %d B' % -free
        elif name == 'PAGE_24_CODE':
            # bank 12 is NOT free space: this is PAGE_22's const spill. A new
            # section ORG'd there collides ("overlaps PAGE_22") -- use 26/28.
            note = '  <== PAGE_22 const spill, NOT usable (see mmap.inc)'
        elif free < 256:
            note = '  <== effectively FULL'
        elif free < 1024:
            note = '  (tight)'
        else:
            note = ''
        print('    %-14s %6d / %d B   %6d B free%s'
              % (name, size, BANK_SIZE, free, note))
    if not found:
        print('    (no .bin files -- build the target first)')
        return over

    if prefix == 'nexthack128':
        # The 128K has exactly 8 banks. 5 is the always-mapped data bank and 2
        # is the resident 0x8000-0xBFFF half, so neither can hold banked code;
        # anything else unlisted is a spare 16 KB. Report it -- this is the
        # answer to "a bank is full, where do I move a module?".
        spare = [b for b in range(8) if b not in seen and b not in (2, 5)]
        for b in spare:
            print('    %-14s %6s   %d B free   <== UNUSED: a spare bank%s'
                  % ('BANK_%d' % b, '-', BANK_SIZE,
                     ' (contended: cold code only)' if b % 2 else ''))
        if spare:
            print('      to claim one: CRT_ORG_BANK_n = 0x0nC000 in '
                  'zpragma-zx128.inc, the module\'s "code" in banks.json,')
            print('      + an entry in mktap128.py BANKS (an unpacked bank is '
                  'simply absent -- the first banked call crashes)')
    return over


def report_resident(mapfile, label):
    path = os.path.join(ROOT, mapfile)
    if not os.path.exists(path):
        print('  Resident half -- %s: no %s (build first)' % (label, mapfile))
        return []
    with open(path, encoding='utf-8', errors='replace') as f:
        text = f.read()
    out, warn = {}, []
    for sym in ('__CODE_END_tail', '__BSS_END_tail'):
        m = re.search(r'^%s\s+=\s+\$([0-9A-Fa-f]+)' % re.escape(sym), text, re.M)
        if m:
            out[sym] = int(m.group(1), 16)
    bss = out.get('__BSS_END_tail')
    print('  Resident half -- %s' % label)
    if bss is None:
        print('    (symbols not found)')
        return warn
    free = STACK_FLOOR - bss
    note = ''
    if bss >= SP_INIT:
        note = '  <== PAST SP -- the stack has nowhere to live!'
        warn.append(('resident %s past SP' % label, bss))
    elif bss >= STACK_FLOOR:
        # advice, not a defect: the project has shipped this tight before
        note = ('  <== %d B INTO the %d B stack reserve'
                % (bss - STACK_FLOOR, STACK_RESERVE))
    print('    __CODE_END=$%04X  __BSS_END=$%04X   %d B to the stack floor '
          '($%04X = SP $%04X - %d B reserve)%s'
          % (out.get('__CODE_END_tail', 0), bss, free, STACK_FLOOR, SP_INIT,
             STACK_RESERVE, note))

    # The Next streams the Layer 2 palettes with bank 11 mapped: if PAGE_22
    # grows past 16 KB they spill into bank 12 and the title colours scramble.
    bad = []
    for sym in ('_title_pal', '_victory_pal'):
        m = re.search(r'^%s\s+=\s+\$([0-9A-Fa-f]+)' % sym, text, re.M)
        if m:
            v = int(m.group(1), 16)
            state = 'ok' if v < 0x170000 else '<== SPILLED past bank 11!'
            if v >= 0x170000:
                bad.append((sym, v))
            print('    %-14s $%06X  (must stay < $170000)  %s'
                  % (sym, v, state))
    warn.extend(bad)
    return warn


# ---------------------------------------------------------------------- main

def run(target):
    print()
    if target == 'next':
        print('== ZX Spectrum Next (nexthack.nex) ' + '=' * 34)
        problems = report_resident('nexthack.map', 'Next')
        print()
        problems += report_code_banks('nexthack', 'Next (PAGE_20=b10, 22=b11, 30=b15, '
                                                 '26=b13, 28=b14, 44=b22)')
    else:
        print('== ZX Spectrum 128K (nexthack128.tap) ' + '=' * 31)
        problems = report_resident('nexthack128.map', '128K')
        print()
        problems += report_code_banks('nexthack128', '128K (paged via 0x7FFD)')
    print()
    problems += report_bank5(target)
    return problems


def main(argv):
    check = '--check' in argv
    args = [a for a in argv if not a.startswith('-')]
    targets = args if args else ['next', 'zx128']
    problems = []
    for t in targets:
        if t not in ('next', 'zx128'):
            sys.exit('bankmap: unknown target %r (use next or zx128)' % t)
        problems += run(t)
    print()
    if problems:
        print('!! %d problem(s) above: %s'
              % (len(problems), ', '.join(str(p[0]) for p in problems)))
        print('   see .claude/skills/bank-budget for the relocation procedure')
        return 1 if check else 0
    print('No overlaps or overflows.')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
