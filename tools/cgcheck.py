#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Leonardo Roman da Rosa
"""cgcheck.py -- finds the code the compiler got wrong, before it is linked.

WHY. SDCC 4.5 (z88dk's zsdcc) miscompiles one ordinary shape of C. Comparing a
byte it has just read with a GLOBAL byte, for equality, it writes

        ld   hl,_global
        sub  a,(hl)                 ; not cp: A is gone, and so is what HL held

and then goes on as if A and HL still held what they did before. So

        if (tab[k] == global || tab[k] == 3)    tests tab[k]-global against 3
        if (p->x == global) p->x = 0;           writes the 0 into the global

It compiles without a word, and nothing in it looks wrong until it runs. Two
functions had it on both Spectrums through 2.1.1 (2026-12-26): stash_store
handed the items of a level's floor out again on every visit, and art_gift never
offered two of the artifacts. The MSX's code generator reaches a global through
IY and got both right, which is how they were found.

WHAT. Reads the assembler's listings (zcc --list) and reports, function by
function, the two shapes no correct code has:

  A   after `sub a,X` and a jump on Z or C, A read again before it is loaded, on
      the side where it is not known to be zero;
  HL  after a byte read through a computed HL is compared through `ld hl,_global`,
      HL used again before it is loaded, as if it were still the pointer. The
      second byte of a 16-bit compare (`inc hl` and another compare) is right and
      let through.

The three builds run it on every module they compile and refuse one it names, as
they refuse a clamped literal (CLAUDE.md, Gotchas). THE FIX IS IN THE C: copy the
global into a local first, or put the constant's test before the global's. A
finding could one day be right code (`if (p->x == g) g = 0;` has the HL shape):
the same rewrite quiets it.

  python tools/cgcheck.py FILE.lis ...    one line a finding, module first; exit 1
  python tools/cgcheck.py selftest        the rules against the real cases (CI)
"""
import os
import re
import sys

INS = re.compile(r'^\s*\d+\s+[0-9a-f]{4,8}\s+[0-9a-f]+\s+([a-z]+)\b\s*(.*?)\s*$')
LAB = re.compile(r'^\s*\d+\s+([A-Za-z_]\w*):\s*$')
ALU = ('sub', 'cp', 'and', 'or', 'xor', 'add', 'adc', 'sbc')
LIMIT = 40                      # instructions followed along one path


def parse(text):
    """-> [(op, args, labels standing before it)], and label -> index."""
    code, labels, pend = [], {}, []
    for line in text.splitlines():
        m = LAB.match(line)
        if m:
            pend.append(m.group(1))
            continue
        m = INS.match(line.split(';')[0])
        if not m or m.group(1).startswith('def'):
            continue
        op, arg = m.group(1), m.group(2).replace(' ', '').replace('\t', '')
        if op in ALU and arg.startswith('a,'):
            arg = arg[2:]       # `sub a,(hl)` and `sub (hl)`: one spelling
        for name in pend:
            labels[name] = len(code)
        code.append((op, arg, pend))
        pend = []
    return code, labels


def reads_a(op, b):
    if op == 'xor':
        return b != 'a'
    if op in ('sub', 'cp', 'and', 'or', 'sbc'):
        return True             # `or a,a` asks what A is: a read
    if op in ('add', 'adc'):
        return not b.startswith(('hl,', 'ix,', 'iy,', 'de,', 'bc,'))
    if op == 'ld':
        return b.endswith(',a')
    if op == 'push':
        return b == 'af'
    if op in ('rlca', 'rrca', 'rla', 'rra', 'cpl', 'neg', 'daa'):
        return True
    if op in ('bit', 'set', 'res'):
        return b.endswith(',a')
    return op in ('inc', 'dec', 'srl', 'sla', 'sra', 'rl', 'rr', 'rlc', 'rrc',
                  'swap', 'swapnib', 'test') and b in ('a', '')


def loads_a(op, b):
    return (op == 'ld' and b.startswith('a,')) or (op == 'pop' and b == 'af') or \
        (op == 'xor' and b == 'a') or op in ('call', 'rst', 'ret', 'reti') or \
        (op == 'ex' and b.startswith('af'))


def uses_hl(op, b):
    if (op == 'ld' and b.startswith('hl,')) or (op == 'pop' and b == 'hl'):
        return False
    return '(hl)' in b or b in ('hl', 'h', 'l') or \
        b.startswith('hl,') or b.endswith((',hl', ',h', ',l')) or \
        op in ('ldi', 'ldir', 'ldd', 'lddr', 'cpi', 'cpir')


def loads_hl(op, b):
    return (op == 'ld' and b.startswith(('hl,', 'h,', 'l,'))) or \
        (op == 'pop' and b == 'hl') or op in ('call', 'rst', 'ret', 'reti') or \
        op == 'exx' or (op == 'ex' and 'hl' in b)


def follow(code, labels, start, uses, loads):
    """The first index along any path from start that uses the register before
    loading it, or None. A jump out of the function ends its path."""
    seen, work = set(), list(start)
    while work:
        i, n = work.pop(), 0
        while i is not None and i < len(code) and n < LIMIT and i not in seen:
            seen.add(i)
            op, b, _ = code[i]
            if uses(op, b):
                return i
            if loads(op, b):
                break
            n += 1
            if op in ('jr', 'jp', 'djnz'):
                to = labels.get(b.split(',')[-1])
                if op == 'djnz' or ',' in b:
                    if to is not None:
                        work.append(to)
                    i += 1
                else:
                    i = to
                continue
            i += 1
    return None


def wide_compare(code, i):
    """code[i] is the `inc hl` that reaches a 16-bit global's second byte."""
    if code[i][:2] != ('inc', 'hl'):
        return False
    for op, b, _ in code[i + 1:i + 5]:
        if op in ('sub', 'sbc', 'cp', 'or', 'xor') and b == '(hl)':
            return True
        if op in ('jr', 'jp', 'call', 'ret'):
            return False
    return False


def check(text):
    """-> [(function, rule, the instructions, the wrong use)]"""
    code, labels = parse(text)
    out, fn = [], '?'
    for i, (op, arg, labs) in enumerate(code):
        for name in labs:
            if name.startswith('_') and not name.startswith('__'):
                fn = name[1:]
        if op != 'sub' or i + 1 >= len(code):
            continue
        jop, jarg = code[i + 1][:2]
        if jop not in ('jr', 'jp') or ',' not in jarg:
            continue
        cond, to = jarg.lower().split(',')[0], labels.get(jarg.split(',')[-1])
        if cond not in ('z', 'nz', 'c', 'nc'):
            continue            # P, M, PO: a signed compare, A its own business
        fall, jump = i + 2, to
        shown = ' / '.join('%s %s' % c[:2] for c in code[max(0, i - 2):i + 2])

        # A: on the Z side it IS zero, and the compiler rightly uses it as such
        paths = [p for p in ([jump] if cond == 'nz' else [fall] if cond == 'z'
                             else [fall, jump]) if p is not None]
        use = follow(code, labels, paths, reads_a, loads_a)
        if use is not None:
            out.append((fn, 'A', shown, '%s %s' % code[use][:2]))

        # HL: <computed pointer>, ld a,(hl), ld hl,_global, sub a,(hl)
        k = i - 1
        while k >= 0 and k > i - 4 and not code[k][1].startswith('hl,'):
            k -= 1
        if arg != '(hl)' or k < 1 or code[k][0] != 'ld' or \
                not re.match(r'hl,(\+?\(*)?_\w+', code[k][1]):
            continue
        if code[k - 1][:2] != ('ld', 'a,(hl)'):
            continue
        use = follow(code, labels, [p for p in (fall, jump) if p is not None],
                     uses_hl, loads_hl)
        if use is not None and not wide_compare(code, use):
            out.append((fn, 'HL', shown, '%s %s' % code[use][:2]))
    return out


# --- the self-test: what the compiler wrote, from the 2.1.1 builds ----------
def lis(asm):
    """An assembly fragment as a listing (numbers and bytes made up)."""
    rows = []
    for n, line in enumerate(asm.strip('\n').split('\n')):
        if line.endswith(':'):
            rows.append('%6d                          %s' % (n, line.strip()))
        else:
            rows.append('%6d  %04x  00                \t%s' % (n, n, line.strip()))
    return '\n'.join(rows)


CASES = [
    ('art_gift', ['A'], """
_art_gift:
 add hl, bc
 ld a,(hl)
 ld hl,_alignment
 sub a, (hl)
 jr Z,l_art_gift_00108
 sub a,0x03
 jr NZ,l_art_gift_00124
l_art_gift_00108:
 inc c
l_art_gift_00124:
 ret
"""),
    ('stash_store, first loop', ['A'], """
_stash_store:
 ld a,(hl)
 ld hl,_stash_prev
 sub a, (hl)
 jr NZ,l_stash_store_00104
 ld b,0x01
 jr l_stash_store_00106
l_stash_store_00104:
 or a, a
 jr NZ,l_stash_store_00106
 ld c,b
l_stash_store_00106:
 ret
"""),
    ('stash_store, second loop', ['HL'], """
_stash_store:
 add hl, de
 ld a,(hl)
 ld hl,_stash_prev
 sub a, (hl)
 jr NZ,l_stash_store_00130
 ld (hl), a
 jr l_stash_store_00130
l_stash_store_00130:
 ld a,(_dlvl)
 ld hl,_floor_obj
 ret
"""),
    ('right: a 16-bit global, byte by byte', [], """
_monster_at:
 add hl,bc
 ld a,(hl)
 ld hl,_hero_x
 sub a, (hl)
 jr NZ,l_monster_at_00102
 ld a,b
 inc hl
 sub a, (hl)
 jr NZ,l_monster_at_00102
 ld l,0x01
 ret
l_monster_at_00102:
 ld hl,0x0000
 ret
"""),
    ('right: A known to be zero where they were equal', [], """
_f:
 ld a,(ix-1)
 sub a,(ix-2)
 jr NZ,l_f_00102
 ld (ix-1),a
l_f_00102:
 ld a,0x01
 ret
"""),
    ('right: the global itself, set where it matched', [], """
_g:
 ld a,(ix+4)
 ld hl,_pet_idx
 sub a, (hl)
 jr NZ,l_g_00102
 ld (hl),0xff
l_g_00102:
 ld l,0x00
 ret
"""),
    ('right: a signed compare', [], """
_h:
 ld a,0xfb
 ld hl,_luck
 sub a, (hl)
 jp PO, l_h_00188
 xor a,0x80
l_h_00188:
 jp P, l_h_00102
 ld hl,_luck
 dec (hl)
l_h_00102:
 ret
"""),
]


def unread(text):
    """True for a listing that proves nothing: not SDCC's own, or one with
    functions of which parse() sees none.  A module of consts alone (the title
    pictures) has no function at all, and nothing to check."""
    return ('Created by SDCC' not in text or
            ('; Function ' in text and not parse(text)[0]))


def selftest():
    bad = 0
    for name, want, asm in CASES:
        got = [f[1] for f in check(lis(asm))]
        if got != want:
            bad += 1
        print('%-4s %s%s' % ('ok' if got == want else 'FAIL', name,
                             '' if got == want else ': %s, not %s' % (got, want)))
    sdcc = '     1  ; File Created by SDCC\n'
    for name, want, text in (
            ('consts alone: nothing to check', False,
             sdcc + '     2  _picture:\n     3  \tDEFB +0x40\n'),
            ('functions parse() cannot see: refused', True,
             sdcc + '     2  ; Function f\n'),
            ('an empty listing: refused', True, '')):
        got = unread(text)
        if got != want:
            bad += 1
        print('%-4s %s' % ('ok' if got == want else 'FAIL', name))
    return bad


def main():
    args = sys.argv[1:]
    if not args or args[0] in ('-h', '--help'):
        print(__doc__)
        return 2
    if args == ['selftest']:
        return 1 if selftest() else 0
    found = 0
    for path in args:
        with open(path, encoding='utf-8', errors='replace') as f:
            text = f.read()
        mod = os.path.basename(path).split('.')[0]
        if unread(text):
            print('%s: cannot read the listing %s' % (mod, path))
            found += 1
        for fn, rule, shown, use in check(text):
            print('%s: %s(): %s trusted after a compare destroyed it: %s ... %s'
                  % (mod, fn, rule, shown, use))
            found += 1
    return 1 if found else 0


if __name__ == '__main__':
    sys.exit(main())
