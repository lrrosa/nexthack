#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Leonardo Roman da Rosa
"""fuzzcfg.py <zx128|next|msx> <portdir> <out.lua> - the fuzzer's config as a Lua
table, all of it read from the tree the binary was built from (<portdir>):

  * symbol addresses from the target's .map, plus the size of the persistence
    arrays a scan trip clears (the distance to the next symbol);
  * the T_* tile numbers (platform.h), the monster char -> tile table
    (montypes[] in monster.c) and the object catalogue's names (item.c);
  * the Bank-5 tenants the checks read (inv[], dug_pool, the 128K's fov_pool,
    VIEW_SHADOW and udg_bitmap) from tools/bankmap.py, never typed in here --
    inv[] moved in 1.6, and an old address now reads the UDG bitmap;
  * the memory the game must never write: resident code, the code banks,
    Bank 5's gaps between tenants, the free space under the stack's reserve.
    On the MSX: the ROM's two pages but the mapper's page-2 register, page 0's
    gaps between the same tenants (memmap.h), and the stack's floor, which
    fuzz.lua sets from the SP it finds (the BIOS's, under HIMEM);
  * on the MSX, the key matrix the game reads (platform_msx.c keys[][]), so
    the fuzzer presses the position the game decodes, whatever the layout of
    the emulated machine's keyboard.

fuzz.ps1 runs it before every run, so a rebuild never leaves it stale."""
import os
import re
import sys

if len(sys.argv) != 4 or sys.argv[1] not in ('zx128', 'next', 'msx'):
    sys.exit('usage: fuzzcfg.py <zx128|next|msx> <portdir> <out.lua>')
target, port, out = sys.argv[1], os.path.abspath(sys.argv[2]), sys.argv[3]
src = os.path.join(port, 'src')
sys.path.insert(0, os.path.join(port, 'tools'))
import bankmap                                    # noqa: E402 -- the Bank-5 tenant map

mapf = os.path.join(port, {'zx128': 'nexthack128.map', 'next': 'nexthack.map',
                           'msx': 'nexthackmsx.map'}[target])
if not os.path.exists(mapf):
    sys.exit('fuzzcfg: %s missing (build first)' % mapf)

syms, order, allsyms, consts = {}, [], [], {}
for line in open(mapf):
    m = re.match(r'^(\S+)\s+=\s+\$([0-9A-F]+) ; addr, (\w+), ', line)
    if m:
        v = int(m.group(2), 16)
        syms.setdefault(m.group(1), v)
        allsyms.append((v, m.group(1)))
        if m.group(3) == 'public':
            order.append((v, m.group(1)))   # function ends at the next PUBLIC symbol
        continue
    m = re.match(r'^(\S+)\s+=\s+\$([0-9A-F]+) ; const', line)
    if m:
        consts.setdefault(m.group(1), int(m.group(2), 16))
order = sorted(set(order))
allsyms = sorted(set(allsyms))


def need_sym(name):
    if name not in syms:
        sys.exit('fuzzcfg: %s not in %s (renamed? update fuzzcfg.py)' % (name, mapf))
    return syms[name]


def frange(name):
    """[start, next public symbol) of a resident function"""
    a = need_sym(name)
    return a, min(v for v, n in order if a < v < 0x10000)


def func_end(name):
    """the next C symbol in the same bank: the end of a (banked or static) function"""
    a = need_sym(name)
    return min(v for v, n in allsyms if n.startswith('_') and v > a and v >> 16 == a >> 16)


def size_of(name):
    """an array's size: the distance to the next symbol (they are laid out back to back)"""
    a = need_sym(name)
    return min(v for v, n in allsyms if v > a) - a


need = ['_hero_x', '_hero_y', '_hero_face', '_dlvl', '_php', '_pmaxhp', '_nutrition',
        '_mcount', '_m_x', '_m_y', '_m_alive', '_m_type', '_m_face', '_inv_count',
        '_pet_idx', '_have_pet', '_lvl', '_dn_x', '_dn_y', '_mn_x', '_mn_y', '_up_x', '_up_y',
        '_turns', '_world_seed', '_rng', '_gold', '_resting', '_dead', '_won', '_st_blind',
        '_st_sleep', '_intrinsics', '_amu_esp', '_shop_room', '_r_x', '_r_y', '_r_w', '_r_h',
        '_rcount', '_vis_now', '_cur_slot', '_amu_taken', '_floor_n', '_stash', '_gold_taken',
        '_item_taken', '_mon_dead', '_door_open', '_door_passed', '_el_life', '_m_track', 'tempsp']
if target in ('zx128', 'msx'):
    need += ['_vx_origin', '_udg_ink']
    if target == 'msx':
        need += ['__current_bank']               # the ROM bank in page 2 (rom.asm)
else:
    need += ['_fov_pool_buf']
S = {n.lstrip('_'): need_sym(n) for n in need}
for n in ('_wiz', '_has_amulet'):                 # 2.0: absent from an older -PortDir
    if n in syms:
        S[n.lstrip('_')] = syms[n]
# what a scan trip forgets when it switches worlds (fuzz.lua arm_trip)
sizes = {n.lstrip('_'): size_of(n) for n in
         ('_stash', '_gold_taken', '_item_taken', '_mon_dead', '_door_open', '_door_passed')}

tiles = {}
for line in open(os.path.join(src, 'platform.h'), encoding='utf-8'):
    m = re.match(r'#define\s+(T_\w+)\s+(\d+)', line)
    if m:
        tiles[m.group(1)] = int(m.group(2))
# Next: the monster tiles drawn from the second palette (tile_pal2(), and the
# attribute draw_map gives them, PAL2_ATTR) -- read, so the oracle follows it
ph = open(os.path.join(src, 'platform.h'), encoding='utf-8').read()
m = re.search(r'#define\s+tile_pal2\(t\)((?:[^\n]*\\\n)*[^\n]*)', ph)
pal2 = [tiles[n] for n in re.findall(r'\bT_\w+', m.group(1))] if m else []
m = re.search(r'#define\s+PAL2_ATTR\s+(0x[0-9A-Fa-f]+|\d+)', ph)
pal2_attr = int(m.group(1), 0) if m else 0      # none before 1.7: an older -PortDir
mon = {}
for m in re.finditer(r"\{\s*('(.)'|MON_KEEPER),\s*\d+,\s*\d+,\s*\d+,\s*\d+,\s*(T_\w+)",
                     open(os.path.join(src, 'monster.c'), encoding='utf-8').read()):
    mon[m.group(2) or '@'] = tiles[m.group(3)]      # MON_KEEPER is '@' (monster.h)
if not mon:
    sys.exit('fuzzcfg: no montypes[] rows parsed out of monster.c')
# 1.9: the depth window of every type that has one (maxdep < 255), by char
# code -- pick_mon's rule, restated for the fuzzer's mon-window check
monwin = {}
for m in re.finditer(r"\{\s*'(.)',\s*\d+,\s*\d+,\s*\d+,\s*(\d+),\s*T_\w+,\s*\d+,\s*ATK_\w+,"
                     r"\s*\d+,\s*\d+,\s*(\d+),",
                     open(os.path.join(src, 'monster.c'), encoding='utf-8').read()):
    if int(m.group(3)) < 255:
        monwin[ord(m.group(1))] = [int(m.group(2)), int(m.group(3))]

code_end = syms.get('__CODE_END_head') or consts.get('__CODE_END_head')
bss_end = syms.get('__BSS_END_head') or consts.get('__BSS_END_head')
if code_end is None or bss_end is None:
    for line in open(mapf):
        m = re.match(r'^(__CODE_END_head|__BSS_END_head)\s+=\s+\$([0-9A-F]+)', line)
        if m:
            if m.group(1) == '__CODE_END_head':
                code_end = int(m.group(2), 16)
            else:
                bss_end = int(m.group(2), 16)
if code_end is None or bss_end is None:
    sys.exit('fuzzcfg: __CODE_END_head / __BSS_END_head not in the map')

guard = []                                         # (lo, hi, label)
if target == 'msx':
    # the ROM: a write there is a write to nothing, but for the ASCII16
    # mapper's page-2 register (0x7000, rom.asm's MAPPER_ADDRESS_8000), which
    # the trampoline writes and fuzz.lua watches apart. The stack's floor is
    # fuzz.lua's: the SP is the BIOS's, under HIMEM, so it is read at run time.
    guard.append((0x4000, 0x7000, 'rom-page1'))
    guard.append((0x7001, 0xC000, 'rom-page2'))
    lo5, hi5, tag5 = 0x0000, 0x4000, 'page0'
else:
    guard.append((0x8000, code_end, 'resident-code'))
    guard.append((0xC000, 0x10000, 'code-bank'))
    guard.append((bss_end, bankmap.STACK_FLOOR, 'under-stack-reserve'))
    lo5, hi5, tag5 = 0x4000, 0x8000, 'bank5'
prev = lo5
for start, size, name, note in bankmap.bank5_map(target):
    if not size:
        continue
    if start > prev:
        guard.append((prev, start, tag5 + '-gap-before-' + re.sub(r'\W+', '_', name)))
    prev = max(prev, start + size)
if prev < hi5:
    guard.append((prev, hi5, tag5 + '-tail'))

if target == 'msx':
    # each function up to the next C symbol, static ones included: the next
    # PUBLIC one after getkey_rpt is past platform_msx.c's static blits, and
    # a check run mid-blit would read a half-drawn cell. The matrix scan:
    # kb_row (static) up to msx_isr, after msx_wait_nokey.
    idle = [(need_sym(n), func_end(n)) for n in ('_getkey_rpt', '_getkey')] + \
           [(need_sym('_kb_row'), need_sym('_msx_isr'))]
    main_idle = idle[0]
else:
    idle = [frange(n) for n in ('_getkey_rpt', '_getkey', 'asm_in_inkey', 'asm_in_wait_nokey')]
    main_idle = frange('_getkey_rpt')

cat = open(os.path.join(src, 'item.c'), encoding='utf-8').read()
body = cat[cat.index('objtypes[NUMOBJ] = {'):]
body = body[:body.index('\n};')]
objs = {nm: i for i, nm in enumerate(re.findall(r'"([^"]*)"\s*\}', body))}
# which otyps may be a stack (1.9): item.c stacks_with's classes, restated here
# as an independent oracle -- qty > 1 on anything else is a violation
rows = re.findall(r"\{\s*'(.)'\s*,[^}]*?\"([^\"]*)\"\s*\}", body)
if len(rows) != len(objs):
    sys.exit('fuzzcfg: %d catalogue rows parsed for classes, %d names' % (len(rows), len(objs)))
stackable = [i for i, (c, nm) in enumerate(rows) if c in '!?%' or nm == 'dagger']

mapw = bankmap.const('MAPW', ['level.h'])
maph = bankmap.const('MAPH', ['level.h'])
b5 = {
    'inv': bankmap.mm('INV', target),
    'dug_pool': bankmap.mm('DUG_POOL', target),
    'dug_max': bankmap.const('DUG_MAX', ['levelfov.c']),
    'fov_bytes': (mapw * maph + 7) // 8,
}
if target in ('zx128', 'msx'):
    b5['fov_pool'] = bankmap.mm('FOV_POOL', target)
    b5['view_shadow'] = bankmap.mm('VIEW_SHADOW', target)
    b5['udg'] = bankmap.mm('UDG_BITMAP', target)
else:
    b5['fov_pool'] = S['fov_pool_buf']
if target == 'msx':
    b5['attr_col'] = bankmap.mm('ATTR_COL', target)   # attribute -> SCREEN 2 colour byte
    b5['frames'] = bankmap.mm('FRAMES', target)       # JIFFY: the control watchpoint


def keymatrix():
    """platform_msx.c's keys[2][88]: char code -> [row, bit, shift], the first
    place in matrix order that types it, unshifted before shifted -- the key
    msx_inkey returns for it."""
    text = open(os.path.join(src, 'platform_msx.c'), encoding='utf-8').read()
    m = re.search(r'keys\[2\]\[88\]\s*=\s*\{\s*\{(.*?)\}\s*,\s*\{(.*?)\}\s*\};', text, re.S)
    if not m:
        sys.exit('fuzzcfg: keys[2][88] not found in platform_msx.c')
    halves = []
    for body in m.groups():
        body = re.sub(r'/\*.*?\*/', '', body, flags=re.S)
        vals = []
        for tok in re.findall(r"'(?:\\.|[^'])'|\d+", body):
            if tok.startswith("'"):
                ch = tok[1:-1]
                vals.append(ord(ch[1]) if ch.startswith('\\') else ord(ch))
            else:
                vals.append(int(tok))
        if len(vals) != 88:
            sys.exit('fuzzcfg: %d keys in a half of keys[2][88], not 88' % len(vals))
        halves.append(vals)
    km = {}
    for shift, vals in enumerate(halves):
        for i, c in enumerate(vals):
            if c and c not in km:
                km[c] = [i // 8, i % 8, shift]
    return km


def lua(v):
    if isinstance(v, dict):
        return '{' + ', '.join('[%s]=%s' % (lua(k), lua(x)) for k, x in v.items()) + '}'
    if isinstance(v, (list, tuple)):
        return '{' + ', '.join(lua(x) for x in v) + '}'
    if isinstance(v, str):
        return '"' + v.replace('\\', '\\\\').replace('"', '\\"') + '"'
    return str(v)


cfg = {
    'target': target, 'sym': S, 'size': sizes, 'tile': tiles, 'mon': mon, 'guard': guard,
    'pal2': pal2, 'pal2_attr': pal2_attr,
    # 128K: code c's glyph is at font_base + c*8 -- the game's font at
    # _font_ram (1.7, codes from 32) or, in an older tree, the ROM's
    'font_base': (bankmap.mm('FONT_RAM', 'msx') if target == 'msx' else
                  syms.get('_font_ram') or consts.get('_font_ram') or 0x3D00) - 0x100,
    'idle': idle, 'main_idle': main_idle, 'code_end': code_end, 'bss_end': bss_end,
    'stack_floor': bankmap.STACK_FLOOR, 'sp_init': bankmap.SP_INIT,
    'banking_stack': consts.get('CLIB_BANKING_STACK_SIZE', 100),
    'objs': objs, 'numobj': len(objs),
    'maxmon': bankmap.const('MAXMON', ['monster.h']),
    'maxinv': bankmap.const('MAXINV', ['item_int.h', 'item.c']),
    'objsz': bankmap.obj_size(), 'stack_max': bankmap.const('STACK_MAX', ['item_int.h']),
    'stackable': stackable,
    'monwin': monwin,
    # 2.0: the climb's pool depth (monster.h; 15 before it was named) and
    # the Amulet's otyp, for the one-Amulet check
    'climb_pool': bankmap.const('CLIMB_POOL', ['monster.h'], 15),
    'amulet_ot': objs.get('the Amulet of Yendor', -1),
    'mines_base': bankmap.const('DLVL_AMULET', ['game.h']) + 1,
    'mines_entr': bankmap.const('MINES_ENTR_DLVL', ['game.h']),
    # getkey_rpt also waits under cursor_pick (farlook, teleport control):
    # a return address in here on the stack tells the two apart
    'cursor': [need_sym('_cursor_pick') & 0xFFFF, func_end('_cursor_pick') & 0xFFFF],
}
cfg.update(b5)
if target == 'msx':
    cfg['keymatrix'] = keymatrix()
with open(out, 'w') as f:
    f.write('return ' + lua(cfg) + '\n')
print('guard ranges:')
for lo, hi, lb in guard:
    print('  %04X-%04X %5d B  %s' % (lo, hi, hi - lo, lb))
print('idle', ['%04X-%04X' % r for r in idle], 'main', '%04X-%04X' % main_idle)
print('inv %04X dug_pool %04X fov_pool %04X  sizes %s' % (b5['inv'], b5['dug_pool'], b5['fov_pool'], sizes))
if target == 'msx':
    print('keys', len(cfg['keymatrix']), 'attr_col %04X' % b5['attr_col'])
print('mon tiles', len(mon), 'syms', len(S), 'objs', len(objs), 'pal2', pal2, '0x%02X' % pal2_attr)
