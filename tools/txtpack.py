#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Leonardo Roman da Rosa
"""txtpack.py -- the game's text dictionary: shorter string literals for free.

WHY. By 2.0 the 128K's six code banks had 2.3 KB between them and ~15 KB of
string literals in them. Text packs well, and the game's text has a property
that makes the packing cost no RAM: it all reaches the screen through ONE
resident function, print_str (platform.c), which can expand a token while it
draws -- the destination (the screen) already exists, which is the rule that
made the templates' LZ pay (CLAUDE.md). So a literal that goes nowhere but
print_str may be stored with its common words replaced by single bytes.

THE CODE. Bytes 0x80..0xFF are tokens: id = byte & 0x7F. The font uses 32..126
only, so no text byte is ambiguous. A token's entry may itself hold tokens (a
merge of merges, as in byte-pair encoding), to depth MAXDEPTH, which bounds the
decoder's recursion. Entries are laid out by length so the decoder needs no
index table: txt_cnt[L - TXT_MINLEN] entries of exactly L bytes each, in id
order, back to back in txt_dict[]. Finding entry t is a walk over at most a
dozen counts instead of a 256-byte offset table in the resident half.

WHICH LITERALS. Only one rule, and it is the safety of the whole scheme: a
literal is packed only where it is written as a text argument of a function
that expands tokens (SINKS below), directly or as an arm of a ?: there. Its
value then goes nowhere else, by construction. Everything else -- a key list,
a class-char list, a file name, a table of names some code indexes into --
is left exactly as written. A literal that is a sink argument but is also
indexed or offset (followed by [ or +) is left alone too.

WHERE. The build runs `encode-dir` on each stale module into
src/txt/<target>/<mod>.c (outside the src/*.c glob every other tool reads,
and one folder per target so the two builds can run at once) and compiles
that copy, -Isrc. The
copy keeps every line where it was, so compiler errors and the .map's line
numbers still point into src/<mod>.c's lines. The dictionary is FROZEN in
tools/txt_dict.json (and generated into src/txt_dict.h): a new message is
encoded with the dictionary as it is, so editing one module rebuilds that
module only. `train` rebuilds the dictionary from the text as it is now --
every module then recompiles -- and `report` says what a retrain would win.

  python tools/txtpack.py report          what packing saves, per module and bank
  python tools/txtpack.py train           rebuild the dictionary (json + header)
  python tools/txtpack.py header          regenerate src/txt_dict.h from the json
  python tools/txtpack.py encode IN OUT   write the packed copy of one module
  python tools/txtpack.py encode-dir DIR MOD...   the builds' batch form
  python tools/txtpack.py check           CI: header current, every literal round-trips
  python tools/txtpack.py dump MOD        list one module's literals and whether each packs
"""
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, 'src')
DICT_JSON = os.path.join(ROOT, 'tools', 'txt_dict.json')
DICT_H = os.path.join(SRC, 'txt_dict.h')

# name -> the argument positions that are text it prints through print_str.
# platform.c's message family and print_str itself; item.c's print_upto
# expands too. NOT nexthack.c's sd_str: the 128K's status line draws a byte
# >= 128 there as a UDG tile (the '$'), so a token would come out as a tile.
SINKS = {
    'print_str':  (2,),
    'msg':        (0,),
    'msg2':       (0, 1, 2),
    'msg_num':    (0, 2),
    'msg_more':   (0,),
    'print_upto': (2,),
}
NTOK = 128          # bytes 0x80..0xFF
MINLEN = 2          # an entry shorter than 2 bytes saves nothing
MAXLEN = 16         # longest entry the trainer considers (bytes of its packed form)
MAXDEPTH = 3        # a token's expansion nests at most this deep (decoder recursion)
PUA = 0xE000        # tokens while training/encoding: chr(PUA + merge index)
# A dictionary byte is RESIDENT and a literal byte is banked, and by 2026-11
# the resident half was the scarcer (1416 B on the 128K against ~2.3 KB of
# banks, and growing). So the trainer charges an entry DICT_WEIGHT bank bytes
# per byte it costs. Measured on the 2.0.1 text (555 literals): weight 1 took
# a 558 B dictionary to save 5434 B; 3 takes 336 B to save 5110 B.
DICT_WEIGHT = 3

KEYWORDS = {'if', 'while', 'for', 'switch', 'return', 'sizeof', 'case', 'do',
            'else', 'goto', 'defined'}


# ------------------------------------------------------------------ the C lexer

class Tok:
    __slots__ = ('kind', 'text', 'start', 'end', 'value')

    def __init__(self, kind, text, start, end, value=None):
        self.kind, self.text, self.start, self.end, self.value = kind, text, start, end, value

    def __repr__(self):
        return '%s(%r)' % (self.kind, self.text)


def unescape(body, where):
    """a C string literal's body -> its characters (str of code points < 256)"""
    out, i, n = [], 0, len(body)
    simple = {'n': 10, 't': 9, 'r': 13, '0': 0, '\\': 92, '"': 34, "'": 39,
              'a': 7, 'b': 8, 'f': 12, 'v': 11, '?': 63}
    while i < n:
        c = body[i]
        if c != '\\':
            out.append(c)
            i += 1
            continue
        i += 1
        if i >= n:
            raise ValueError('%s: a string ends in a backslash' % where)
        c = body[i]
        if c in '01234567':
            j = i
            while j < n and j < i + 3 and body[j] in '01234567':
                j += 1
            out.append(chr(int(body[i:j], 8) & 0xFF))
            i = j
        elif c == 'x':
            j = i + 1
            while j < n and body[j] in '0123456789abcdefABCDEF':
                j += 1
            out.append(chr(int(body[i + 1:j], 16) & 0xFF))
            i = j
        elif c in simple:
            out.append(chr(simple[c]))
            i += 1
        else:
            raise ValueError('%s: unknown escape \\%s' % (where, c))
    return ''.join(out)


def lex(src, name):
    """tokens of a C file; preprocessor lines are one 'pp' token each, so no
    literal in an #include, #define or #error is ever seen as code"""
    toks, i, n = [], 0, len(src)
    line_start = True
    while i < n:
        c = src[i]
        if c == '\n':
            line_start = True
            i += 1
            continue
        if c in ' \t\r\f\v':
            i += 1
            continue
        if src.startswith('/*', i):
            j = src.find('*/', i + 2)
            if j < 0:
                raise ValueError('%s: unterminated comment' % name)
            i = j + 2
            continue
        if src.startswith('//', i):
            j = src.find('\n', i)
            i = n if j < 0 else j
            continue
        if c == '#' and line_start:
            # to the end of the line: past backslash continuations, and past a
            # /* comment that opens on it and closes lines later
            k = i
            while k < n and src[k] != '\n':
                if src.startswith('/*', k):
                    e = src.find('*/', k + 2)
                    if e < 0:
                        raise ValueError('%s: unterminated comment' % name)
                    k = e + 2
                elif src.startswith('//', k):
                    while k < n and src[k] != '\n':
                        k += 1
                elif src[k] == '\\' and k + 1 < n and src[k + 1] in '\r\n':
                    k += 2 if src[k + 1] == '\n' else 3
                elif src[k] in '"\'':
                    q, k = src[k], k + 1
                    while k < n and src[k] != q and src[k] != '\n':
                        k += 2 if src[k] == '\\' else 1
                    k += 1
                else:
                    k += 1
            toks.append(Tok('pp', src[i:k], i, k))
            i = k
            continue
        line_start = False
        if c == '"':
            j = i + 1
            while True:
                if j >= n or src[j] == '\n':
                    raise ValueError('%s:%d: unterminated string' % (name, src.count('\n', 0, i) + 1))
                if src[j] == '\\':
                    j += 2
                    continue
                if src[j] == '"':
                    break
                j += 1
            where = '%s:%d' % (name, src.count('\n', 0, i) + 1)
            toks.append(Tok('str', src[i:j + 1], i, j + 1, unescape(src[i + 1:j], where)))
            i = j + 1
            continue
        if c == "'":
            j = i + 1
            while True:
                if j >= n or src[j] == '\n':
                    raise ValueError('%s:%d: unterminated char' % (name, src.count('\n', 0, i) + 1))
                if src[j] == '\\':
                    j += 2
                    continue
                if src[j] == "'":
                    break
                j += 1
            toks.append(Tok('chr', src[i:j + 1], i, j + 1))
            i = j + 1
            continue
        if c.isalpha() or c == '_':
            j = i + 1
            while j < n and (src[j].isalnum() or src[j] == '_'):
                j += 1
            toks.append(Tok('id', src[i:j], i, j))
            i = j
            continue
        if c.isdigit() or (c == '.' and i + 1 < n and src[i + 1].isdigit()):
            j = i + 1
            while j < n and (src[j].isalnum() or src[j] in '._'):
                j += 1
            toks.append(Tok('num', src[i:j], i, j))
            i = j
            continue
        for p in ('<<=', '>>=', '...', '->', '++', '--', '<<', '>>', '<=', '>=', '==',
                  '!=', '&&', '||', '+=', '-=', '*=', '/=', '%=', '&=', '|=', '^='):
            if src.startswith(p, i):
                toks.append(Tok('op', p, i, i + len(p)))
                i += len(p)
                break
        else:
            toks.append(Tok('op', c, i, i + 1))
            i += 1
    return toks


def literals(toks):
    """groups of adjacent string tokens (C concatenates them): (first, last) indices"""
    out, i = [], 0
    while i < len(toks):
        if toks[i].kind == 'str':
            j = i
            while j + 1 < len(toks) and toks[j + 1].kind == 'str':
                j += 1
            out.append((i, j))
            i = j + 1
        else:
            i += 1
    return out


def sink_of(toks, first, last):
    """the sink a literal group is a text argument of, or None. Walks outward
    through grouping parentheses and ?: arms only; any other enclosing
    construct (another call, an index, an initializer) disqualifies it."""
    prev = toks[first - 1] if first > 0 else None
    nxt = toks[last + 1] if last + 1 < len(toks) else None
    if prev is None or nxt is None:
        return None
    if not (prev.kind == 'op' and prev.text in ('(', ',', '?', ':')):
        return None
    if not (nxt.kind == 'op' and nxt.text in (')', ',', ':')):
        return None
    i, depth, commas = first - 1, 0, 0
    while i >= 0:
        t = toks[i]
        if t.kind == 'op':
            if t.text in (')', ']', '}'):
                depth += 1
            elif t.text in ('[', '{'):
                if depth == 0:
                    return None             # an index or an initializer
                depth -= 1
            elif t.text == '(':
                if depth == 0:
                    before = toks[i - 1] if i > 0 else None
                    if before is not None and before.kind == 'id' and before.text not in KEYWORDS:
                        pos = SINKS.get(before.text)
                        return before.text if pos is not None and commas in pos else None
                    # a grouping parenthesis: the literal must be all there is
                    # to it but ?: arms, so it is still the argument's value
                    commas = 0
                    if before is None or not (before.kind == 'op' and before.text in ('(', ',', '?', ':')):
                        return None
                else:
                    depth -= 1
            elif t.text == ',' and depth == 0:
                commas += 1
            elif t.text == ';' or t.text == '=' and depth == 0:
                return None
        elif t.kind == 'pp':
            return None
        i -= 1
    return None


def module_literals(path):
    """every literal group of one file: (value, first_tok, last_tok, sink or None)"""
    src = open(path, encoding='latin-1').read()
    toks = lex(src, os.path.relpath(path, ROOT))
    out = []
    for first, last in literals(toks):
        value = ''.join(toks[k].value for k in range(first, last + 1))
        out.append((value, first, last, sink_of(toks, first, last)))
    return src, toks, out


def all_sources():
    return sorted(f for f in os.listdir(SRC) if f.endswith('.c'))


def packable(value):
    return value != '' and all(32 <= ord(c) < 127 for c in value)


# ------------------------------------------------------------- the dictionary

def train(corpus):
    """greedy byte-pair-style merges: each round takes the substring (of plain
    chars and earlier tokens) whose replacement saves the most bytes, counting
    the entry's own cost in the dictionary. Returns the merges in order, each
    a str over plain chars and chr(PUA + k) for earlier merges."""
    merges, depth = [], []
    corpus = list(corpus)
    while len(merges) < NTOK:
        cnt = {}
        for t in corpus:
            n = len(t)
            for L in range(MINLEN, MAXLEN + 1):
                for i in range(n - L + 1):
                    w = t[i:i + L]
                    cnt[w] = cnt.get(w, 0) + 1
        best, best_s = None, 0
        for w, c in cnt.items():
            if c < 2:
                continue
            d = 1 + max((depth[ord(ch) - PUA] for ch in w if ord(ch) >= PUA), default=0)
            if d > MAXDEPTH:
                continue
            s = c * (len(w) - 1) - DICT_WEIGHT * len(w)
            if s > best_s or (s == best_s and best is not None and w < best):
                best, best_s = w, s
        if best is None:
            break
        # count the real (non-overlapping) saving before committing to it
        real = sum(t.count(best) for t in corpus) * (len(best) - 1) - DICT_WEIGHT * len(best)
        if real <= 0:
            break
        tok = chr(PUA + len(merges))
        merges.append(best)
        depth.append(1 + max((depth[ord(ch) - PUA] for ch in best if ord(ch) >= PUA), default=0))
        corpus = [t.replace(best, tok) for t in corpus]
    return merges


def layout(merges):
    """token ids: entries sorted by length (then merge order), so the decoder
    finds one by counts alone. Returns (ids: merge index -> id, by_id list)."""
    order = sorted(range(len(merges)), key=lambda k: (len(merges[k]), k))
    ids = {k: i for i, k in enumerate(order)}
    return ids, order


def apply(merges, text):
    for k, w in enumerate(merges):
        if w in text:
            text = text.replace(w, chr(PUA + k))
    return text


def to_bytes(merges, ids, packed):
    return bytes((0x80 | ids[ord(ch) - PUA]) if ord(ch) >= PUA else ord(ch) for ch in packed)


def expand(merges, packed):
    out = []
    for ch in packed:
        if ord(ch) >= PUA:
            out.append(expand(merges, merges[ord(ch) - PUA]))
        else:
            out.append(ch)
    return ''.join(out)


def decode_bytes(entries_by_id, b):
    """the decoder's model: what print_str will draw for these bytes"""
    out = []
    for x in b:
        if x & 0x80:
            out.append(decode_bytes(entries_by_id, entries_by_id[x & 0x7F]))
        else:
            out.append(chr(x))
    return ''.join(out)


def load_dict():
    if not os.path.exists(DICT_JSON):
        return []
    d = json.load(open(DICT_JSON, encoding='utf-8'))
    merges = []
    for e in d['merges']:
        merges.append(''.join(chr(PUA + s) if isinstance(s, int) else s for s in e))
    return merges


def save_dict(merges):
    def split(w):
        out = []
        for ch in w:
            if ord(ch) >= PUA:
                out.append(ord(ch) - PUA)
            elif out and isinstance(out[-1], str):
                out[-1] += ch
            else:
                out.append(ch)
        return out
    doc = {
        '_doc': 'tools/txtpack.py\'s frozen text dictionary: the merges in the order '
                'they apply, each a list of plain text and references (ints) to '
                'earlier merges. Edited only by `python tools/txtpack.py train`.',
        'merges': [split(w) for w in merges],
    }
    with open(DICT_JSON, 'w', encoding='utf-8', newline='\n') as f:
        json.dump(doc, f, indent=1, ensure_ascii=True)
        f.write('\n')


def header_text(merges):
    ids, order = layout(merges)
    entries = [to_bytes(merges, ids, merges[k]) for k in order]
    maxlen = max((len(e) for e in entries), default=MINLEN)
    cnt = [0] * (maxlen - MINLEN + 1)
    for e in entries:
        cnt[len(e) - MINLEN] += 1
    lines = [
        '/* txt_dict.h -- GENERATED by tools/txtpack.py from tools/txt_dict.json;',
        ' * do not edit. The text dictionary print_str expands (platform.c): a byte',
        ' * 0x80 | t in a packed literal is entry t. Entries are grouped by length --',
        ' * txt_cnt[i] entries of TXT_MINLEN + i bytes each, in id order, back to back',
        ' * in txt_dict[] -- so finding one needs no offset table. An entry may hold',
        ' * tokens itself, at most %d deep. */' % MAXDEPTH,
        '#ifndef TXT_DICT_H',
        '#define TXT_DICT_H',
        '',
        '#define TXT_MINLEN %d' % MINLEN,
        '#define TXT_NTOK   %d' % len(entries),
        '#define TXT_NLEN   %d' % len(cnt),
        '',
        'static const uint8_t txt_cnt[TXT_NLEN + 1] = {',
        '    ' + ', '.join(str(c) for c in cnt) + ', 255   /* 255: a guard past the last group */',
        '};',
        '',
        'static const uint8_t txt_dict[%d] = {' % max(1, sum(len(e) for e in entries)),
    ]
    for i, e in enumerate(entries):
        shown = decode_bytes(entries, e).replace('*/', '* /')
        lines.append('    %s,   /* %02X "%s" */' % (', '.join('0x%02X' % x for x in e), 0x80 | i, shown))
    if not entries:
        lines.append('    0')
    lines += ['};', '', '#endif', '']
    return '\n'.join(lines)


# ------------------------------------------------------------------- encoding

def c_literal(b):
    out = ['"']
    for x in b:
        if x == 34:
            out.append('\\"')
        elif x == 92:
            out.append('\\\\')
        elif 32 <= x < 127 and x != 63:      # '?' escaped: no trigraph can form
            out.append(chr(x))
        else:
            out.append('\\%03o' % x)
    out.append('"')
    return ''.join(out)


def encode_file(path, merges):
    """the packed copy of one source: every sink literal rewritten in place,
    the span's newlines kept so no line moves"""
    src, toks, lits = module_literals(path)
    ids, _ = layout(merges)
    out, pos = [], 0
    for value, first, last, sink in lits:
        if sink is None or not packable(value):
            continue
        packed = to_bytes(merges, ids, apply(merges, value))
        if len(packed) >= len(value.encode('latin-1')):
            continue                            # nothing to win: leave it as written
        a, b = toks[first].start, toks[last].end
        out.append(src[pos:a])
        out.append(c_literal(packed) + '\n' * src.count('\n', a, b))
        pos = b
    out.append(src[pos:])
    return ''.join(out)


# ------------------------------------------------------------------ reporting

def bank_of_consts(target):
    bj = json.load(open(os.path.join(ROOT, 'banks.json'), encoding='utf-8'))
    t = bj[target]
    return {m: (e.get('const') or 'resident') for m, e in t.items()
            if not m.startswith('_') and isinstance(e, dict)}


def corpus_of(files=None):
    out = []
    for f in files or all_sources():
        _, _, lits = module_literals(os.path.join(SRC, f))
        out += [(f, v, s) for v, _, _, s in lits]
    return out


def cmd_report(args):
    merges = load_dict()
    lits = corpus_of()
    sink = [(f, v) for f, v, s in lits if s and packable(v)]
    other = [(f, v) for f, v, s in lits if not s]
    print('literals: %d in sinks (%d B), %d elsewhere (%d B, never packed)' % (
        len(sink), sum(len(v) + 1 for _, v in sink), len(other), sum(len(v) + 1 for _, v in other)))
    fresh = train([v for _, v in sink]) if '--retrain' in args else None
    for label, m in (('frozen dictionary', merges), ('a retrain now', fresh)):
        if m is None:
            continue
        ids, _ = layout(m)
        dcost = sum(len(w) for w in m) + (max((len(w) for w in m), default=MINLEN) - MINLEN + 2)
        per = {}
        for f, v in sink:
            b = len(to_bytes(m, ids, apply(m, v)))
            if b < len(v):
                per[f] = per.get(f, 0) + len(v) - b
        tot = sum(per.values())
        print('\n== %s: %d entries, %d B resident; saves %d B of literals, net %d ==' % (
            label, len(m), dcost, tot, tot - dcost))
        for f, s in sorted(per.items(), key=lambda kv: -kv[1]):
            print('    %-18s %5d' % (f, s))
        for target in ('zx128', 'next'):
            bank = bank_of_consts(target)
            byb = {}
            for f, s in per.items():
                b = bank.get(f[:-2], '?')
                byb[b] = byb.get(b, 0) + s
            print('  %s by bank: %s' % (target, ', '.join('%s %d' % kv for kv in sorted(byb.items()))))


def cmd_dump(args):
    merges = load_dict()
    ids, _ = layout(merges)
    f = args[0] if args[0].endswith('.c') else args[0] + '.c'
    src, toks, lits = module_literals(os.path.join(SRC, f))
    for value, first, last, sink in lits:
        line = src.count('\n', 0, toks[first].start) + 1
        if sink and packable(value):
            b = to_bytes(merges, ids, apply(merges, value))
            print('%5d  %-10s %3d->%3d  %r' % (line, sink, len(value), len(b), value))
        else:
            print('%5d  %-10s          %r' % (line, '-' if not sink else sink + '!', value))


def cmd_train(args):
    corpus = [v for _, v, s in corpus_of() if s and packable(v)]
    merges = train(corpus)
    save_dict(merges)
    open(DICT_H, 'w', encoding='ascii', newline='\n').write(header_text(merges))
    print('txtpack: %d merges from %d literals -> %s, %s' % (
        len(merges), len(corpus), os.path.relpath(DICT_JSON, ROOT), os.path.relpath(DICT_H, ROOT)))


def cmd_header(args):
    open(DICT_H, 'w', encoding='ascii', newline='\n').write(header_text(load_dict()))


def cmd_encode(args):
    src, dst = args[0], args[1]
    text = encode_file(src, load_dict())
    os.makedirs(os.path.dirname(os.path.abspath(dst)), exist_ok=True)
    with open(dst, 'w', encoding='latin-1', newline='') as f:
        f.write(text)


def cmd_encode_dir(args):
    """the builds' form: one python start for every stale module --
    encode-dir OUTDIR MOD... writes OUTDIR/MOD.c from src/MOD.c"""
    out, mods = args[0], args[1:]
    merges = load_dict()
    os.makedirs(out, exist_ok=True)
    for m in mods:
        text = encode_file(os.path.join(SRC, m + '.c'), merges)
        with open(os.path.join(out, m + '.c'), 'w', encoding='latin-1', newline='') as f:
            f.write(text)


def cmd_check(args):
    merges = load_dict()
    want = header_text(merges)
    have = open(DICT_H, encoding='ascii').read() if os.path.exists(DICT_H) else ''
    bad = 0
    if want != have.replace('\r\n', '\n'):
        print('txtpack: src/txt_dict.h is stale -- run `python tools/txtpack.py header`')
        bad = 1
    ids, order = layout(merges)
    entries = [to_bytes(merges, ids, merges[k]) for k in order]
    for e in entries:
        if any(x == 0 for x in e):
            print('txtpack: a dictionary entry holds a NUL')
            bad = 1
    n = 0
    for f in all_sources():
        path = os.path.join(SRC, f)
        src, toks, lits = module_literals(path)
        for value, first, last, sink in lits:
            if sink is None or not packable(value):
                continue
            b = to_bytes(merges, ids, apply(merges, value))
            if decode_bytes(entries, b) != value or 0 in b:
                print('txtpack: %s: %r does not round-trip' % (f, value))
                bad = 1
            n += 1
        # the packed copy must lex to the same tokens but for the literals
        packed = encode_file(path, merges)
        if packed.count('\n') != src.count('\n'):
            print('txtpack: %s: the packed copy moved a line' % f)
            bad = 1
        for (a, b2) in zip(lex(src, f), lex(packed, f)):
            if a.kind != b2.kind or (a.kind != 'str' and a.text != b2.text):
                print('txtpack: %s: the packed copy differs outside a literal near %r' % (f, a.text))
                bad = 1
                break
    if bad:
        sys.exit(1)
    print('txtpack: dictionary of %d entries, %d sink literals round-trip' % (len(merges), n))


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    cmd, args = sys.argv[1], sys.argv[2:]
    fn = {'report': cmd_report, 'train': cmd_train, 'header': cmd_header,
          'encode': cmd_encode, 'encode-dir': cmd_encode_dir,
          'check': cmd_check, 'dump': cmd_dump}.get(cmd)
    if fn is None:
        sys.exit(__doc__)
    fn(args)


if __name__ == '__main__':
    main()
