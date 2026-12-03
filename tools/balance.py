#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Leonardo Roman da Rosa
"""balance.py - the balance instrument for NextHack.

Answers "is the difficulty curve right?" with numbers instead of impressions.

Three design rules keep the numbers honest:

  1. The tables are READ OUT OF THE C SOURCE, never retyped here.  Edit
     montypes[]/objtypes[]/classes[] and re-run: the model follows.  If a
     table stops parsing, the tool fails loudly rather than using stale data.

  2. Every formula carries the src file:line it mirrors.  They are short
     enough to audit side by side, and "balance.py formulas" prints each
     one next to the C it came from.

  3. The dice are THE GAME'S OWN dice -- the xorshift16 from src/rng.c and
     the pure item/level hashes -- so the distributions come from the
     generator the Spectrum actually runs, not Python's Mersenne Twister.

Usage:
    python tools/balance.py report      # everything, as prose + tables
    python tools/balance.py tables      # what was parsed out of the source
    python tools/balance.py curves      # threat vs durability by depth
    python tools/balance.py duel        # hero-vs-monster win rates
    python tools/balance.py gear        # what the floor actually offers
    python tools/balance.py runs        # full descents: death by depth
    python tools/balance.py formulas    # the C next to its Python mirror
"""

import argparse
import random
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_SRC = os.path.join(os.path.dirname(HERE), "src")

# ---------------------------------------------------------------------------
# 1. The game's own dice (src/rng.c) -- xorshift16, 16-bit wrap throughout.
# ---------------------------------------------------------------------------

M16 = 0xFFFF


class Rng(object):
    """src/rng.c:41 rng_next / :49 rn2 -- bit-exact, 16-bit wrap included."""

    def __init__(self, seed=1):
        self.s = (seed & M16) or 0xACE1

    def next(self):
        s = self.s
        s ^= (s << 7) & M16
        s ^= s >> 9
        s ^= (s << 8) & M16
        self.s = s
        return s

    def rn2(self, n):
        return self.next() % n if n else 0


def fresh_rng(meta):
    """A new life, or a new trial: its own xorshift16 stream, seeded as a game
    seeds one -- 16 bits from a long-period generator. The dice stay the
    game's, bit-exact; what changes is that no simulated life shares a stream
    with the next. One stream used to run all 600 lives of a batch, and at
    ~3700 draws a life it wrapped the 65535-step period about 33 times: lives
    were phases of one cycle, the Valkyrie's wins came out ~8 points low
    (58% against 66-67% from independent streams or a Mersenne Twister), and
    a change that only moved the draw count could swing a result for no
    reason. `meta` is a random.Random with a fixed seed, so runs repeat."""
    return Rng(meta.getrandbits(16) or 1)


def item_hash(world_seed, dlvl, x, y):
    """src/item.c:1113 -- pure; never touches the RNG stream."""
    h = (world_seed + dlvl * 2657 + x * 131 + y * 1009) & M16
    h ^= (h << 7) & M16
    h ^= h >> 9
    h ^= (h << 8) & M16
    return h or 0xA5A5


def level_seed(world_seed, d):
    """src/levelgen.c:55"""
    return (world_seed + d * 0x9E37) & M16


# ---------------------------------------------------------------------------
# 2. Table extraction from the C source.
# ---------------------------------------------------------------------------

class ParseError(Exception):
    pass


def _read(src, name):
    with open(os.path.join(src, name), "r", encoding="utf-8",
              errors="replace") as f:
        return f.read()


def _strip_comments(text):
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
    return re.sub(r"//[^\n]*", " ", text)


def _body(text, decl):
    """the brace-balanced initialiser that follows decl"""
    i = text.find(decl)
    if i < 0:
        raise ParseError("could not find %r" % decl)
    i = text.index("{", i)
    depth, j = 0, i
    while j < len(text):
        if text[j] == "{":
            depth += 1
        elif text[j] == "}":
            depth -= 1
            if depth == 0:
                return text[i + 1:j]
        j += 1
    raise ParseError("unbalanced braces after %r" % decl)


def _rows(body):
    """split a table initialiser into its top-level braced rows"""
    out, depth, start = [], 0, None
    for k, ch in enumerate(body):
        if ch == "{":
            if depth == 0:
                start = k + 1
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                out.append(body[start:k])
    return out


def _fields(row):
    """split a row on top-level commas, so a braced sub-list stays one field.
    Only braces nest: parentheses would break on the ')' weapon class char."""
    out, depth, cur = [], 0, ""
    for ch in row:
        if ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
        if ch == "," and depth == 0:
            out.append(cur.strip())
            cur = ""
        else:
            cur += ch
    if cur.strip():
        out.append(cur.strip())
    return out


def _defines(text):
    d = {}
    for m in re.finditer(r"#define\s+(\w+)\s+(.+)", text):
        d[m.group(1)] = m.group(2).strip()
    return d


def _num(tok, consts):
    tok = tok.strip()
    m = re.fullmatch(r"'(.)'", tok)
    if m:
        return ord(m.group(1))
    if tok in consts:
        return _num(consts[tok], consts)
    if "|" in tok:
        v = 0
        for part in tok.split("|"):
            v |= _num(part, consts)
        return v
    tok = tok.strip("()")
    try:
        return int(tok, 0)
    except ValueError:
        raise ParseError("not a number: %r" % tok)


class Mon(object):
    __slots__ = ("ch", "hp", "dmg", "xp", "mindep", "corr", "atk", "spd",
                 "freq", "maxdep", "name")

    def __init__(self, **kw):
        for k, v in kw.items():
            setattr(self, k, v)


class Obj(object):
    __slots__ = ("idx", "cls", "prop", "price", "mindep", "prob", "slot", "name")

    def __init__(self, **kw):
        for k, v in kw.items():
            setattr(self, k, v)


class Cls(object):
    __slots__ = ("name", "at", "hp", "pw", "kit", "gold", "align", "intr", "idx")

    def __init__(self, **kw):
        for k, v in kw.items():
            setattr(self, k, v)


class Tables(object):
    """everything the model needs, lifted straight out of the .c files"""

    def __init__(self, src):
        self.src = src
        mon_c = _strip_comments(_read(src, "monster.c"))
        mon_h = _strip_comments(_read(src, "monster.h"))
        item_c = _strip_comments(_read(src, "item.c"))
        item_int_h = _strip_comments(_read(src, "item_int.h"))
        cls_c = _strip_comments(_read(src, "classes.c"))
        game_h = _strip_comments(_read(src, "game.h"))

        consts = _defines(mon_h)
        consts.update(_defines(game_h))

        self.mons = []
        for row in _rows(_body(mon_c, "montypes[]")):
            f = _fields(row)
            if len(f) != 12:
                raise ParseError("montypes row has %d fields: %r" % (len(f), row))
            tok = f[0].strip()
            m = re.fullmatch(r"'(.)'", tok)
            ch = m.group(1) if m else chr(_num(tok, consts))
            self.mons.append(Mon(
                ch=ch, hp=int(f[1]), dmg=int(f[2]), xp=int(f[3]),
                mindep=int(f[4]), corr=int(f[6]), atk=f[7].strip(),
                spd=int(f[8]), freq=int(f[9]), maxdep=int(f[10]),
                name=f[11].strip().strip('"')))
        # src/monster.h NORMAL_SPEED: a speed's worth of one action (1.9).
        # No fallback, as with the slots: a default would hide a rename.
        if "NORMAL_SPEED" not in consts:
            raise ParseError("NORMAL_SPEED is not #defined in monster.h")
        self.NORMAL_SPEED = int(consts["NORMAL_SPEED"])
        # the pet is a 'd' (src/nexthack_lvl.c place_pet), so it runs at the
        # dog's speed
        self.PET_SPD = [m.spd for m in self.mons if m.ch == "d"][0]

        item_consts = _defines(item_int_h)   # the SL_* slots (item_wear.c reads them too)
        item_consts.update(_defines(item_c))
        self.objs = []
        for i, row in enumerate(_rows(_body(item_c, "objtypes[NUMOBJ]"))):
            f = _fields(row)
            if len(f) != 7:
                raise ParseError("objtypes row has %d fields: %r" % (len(f), row))
            self.objs.append(Obj(
                idx=i, cls=f[0].strip().strip("'"), prop=int(f[1]),
                price=int(f[2]), mindep=int(f[3]), prob=int(f[4]),
                slot=_num(f[5], item_consts),
                name=f[6].strip().strip('"')))
        self.ARMOR_CAP = int(item_consts.get("ARMOR_CAP", "255"))
        # src/item_int.h SL_*: a shield and a two-hander exclude each other (1.6).
        # No fallback: a default here would quietly switch the rule off.
        for name in ("SL_SHIELD", "SL_TWOHAND"):
            if name not in item_consts:
                raise ParseError("%s is not #defined in item_int.h or item.c" % name)
        self.SL_SHIELD = int(item_consts["SL_SHIELD"])
        self.SL_TWOHAND = int(item_consts["SL_TWOHAND"])

        kc = _defines(cls_c)
        gd = _defines(game_h)
        self.classes = []
        for row in _rows(_body(cls_c, "classes[NCLASS]")):
            f = _fields(row)
            if len(f) != 8:
                raise ParseError("classes row has %d fields: %r" % (len(f), row))
            at = [int(v) for v in f[1].strip("{} ").split(",")]
            kit = []
            for k in f[4].strip("{} ").split(","):
                v = _num(k, kc)
                if v != 0xFF:
                    kit.append((v & 0x7F, bool(v & 0x80)))
            self.classes.append(Cls(
                name=f[0].strip().strip('"'), at=at, hp=int(f[2]),
                pw=int(f[3]), kit=kit, gold=int(f[5]), align=int(f[6]),
                intr=_num(f[7], gd), idx=len(self.classes)))
        # src/game.h: the bits and indices the class rules key on (1.6)
        self.INTR_STEALTH = _num(gd.get("INTR_STEALTH", "0"), gd)
        self.INTR_FAST = _num(gd["INTR_FAST"], gd)      # 1.9: the Samurai's
        self.PC_WIZARD = _num(gd.get("PC_WIZARD", "1"), gd)
        self.PC_ROGUE = _num(gd.get("PC_ROGUE", "2"), gd)
        # 2026-12: the Caveman turns Fast at XL 7. No fallback: a default
        # would quietly hand his speed to whoever sits at that index
        if "PC_CAVEMAN" not in gd:
            raise ParseError("PC_CAVEMAN is not #defined in game.h")
        self.PC_CAVEMAN = _num(gd["PC_CAVEMAN"], gd)

        # src/spells.c: what each spell costs; a kit's spellbook (class '&')
        # carries its spell's index in prop
        spl_c = _strip_comments(_read(src, "spells.c"))
        self.sp_cost = [int(v) for v in _body(spl_c, "sp_cost[NSPELL]").split(",")]
        sd = _defines(spl_c)
        self.SP_FORCE = int(sd.get("SP_FORCE", "0"))
        self.SP_HEAL = int(sd["SP_HEAL"])

        self.DLVL_AMULET = int(_defines(game_h)["DLVL_AMULET"])
        self.MAXMON = int(_defines(mon_h)["MAXMON"])
        # src/monster.h: how much deeper the pool runs once the Amulet has
        # left Dlvl 50 -- 15 until 2.0 paid for the Wizard of Yendor with it
        self.CLIMB_POOL = int(_defines(mon_h)["CLIMB_POOL"])
        # src/wizard.c (2.0): the Wizard of Yendor's timers and odds
        wd = _defines(_strip_comments(_read(src, "wizard.c")))
        for k in ("WAKE_MIN", "WAKE_RND", "AWAY_MIN", "AWAY_RND",
                  "RISE_MIN", "RISE_RND", "FLEE", "STEAL", "SUMMON"):
            if "WIZ_" + k not in wd:
                raise ParseError("src/wizard.c: no #define WIZ_" + k)
            setattr(self, "WIZ_" + k, int(wd["WIZ_" + k]))

    def mon(self, ch):
        for m in self.mons:
            if m.ch == ch:
                return m
        return self.mons[0]

    def pool(self, depth):
        """src/monster.c pick_mon -- types eligible at this depth, each
        repeated freq times (1.9), so pool[rn2(len(pool))] is the game's
        weighted draw: rn2(sum) walked in catalogue order picks the same
        monster as indexing this list.  A type spawns from mindep to maxdep.
        The shopkeeper is skipped; mines natives (mindep 255) are injected
        directly by pick_mon, never pooled."""
        return [m for m in self.mons if m.ch != "@" and m.mindep <= depth <= m.maxdep
                for _ in range(m.freq)]

    def eligible(self, cls, depth):
        """the types src/item.c resolve_otyp draws among"""
        e = [o for o in self.objs if o.cls == cls and o.mindep <= depth]
        return e or [o for o in self.objs if o.cls == cls][:1]

    def pick(self, cls, depth, h):
        """src/item.c resolve_otyp -- weighted by prob since 1.4.  With every
        weight 1 this is elig[h % n], which is what ')' and '[' still are."""
        e = [o for o in self.objs if o.cls == cls and o.mindep <= depth]
        total = sum(o.prob for o in e)
        if not total:
            return [o for o in self.objs if o.cls == cls][0]
        r = h % total
        for o in e:
            if r < o.prob:
                return o
            r -= o.prob
        raise AssertionError("unreachable: r < total")

    def share(self, cls, depth, want):
        """the weighted fraction of cls draws at depth that satisfy want(o)"""
        e = self.eligible(cls, depth)
        total = sum(o.prob for o in e) or 1
        return sum(o.prob for o in e if want(o)) / float(total)

    def cls_by_name(self, name):
        for c in self.classes:
            if c.name.lower() == name.lower():
                return c
        raise SystemExit("no such class: %s (have: %s)" %
                         (name, ", ".join(c.name for c in self.classes)))


# ---------------------------------------------------------------------------
# 3. The formulas, each mirroring one line of C.
# ---------------------------------------------------------------------------

FORMULAS = [
    ("monster spawn HP", "src/monster_spawn.c:72",
     "m_hp = mt->hp + eff_depth() / 2",
     "mon_spawn_hp(mt, depth)"),
    ("monster bite", "src/monster_ai.c:226",
     "bite = rn2(mt->dmg) + 1 + eff_depth() / 4",
     "mon_bite(rng, mt, depth)"),
    ("armour soak", "src/monster_ai.c:238",
     "bite = (armor_def >= bite) ? 1 : bite - armor_def",
     "apply_soak(bite, armor_def)  -- a covered blow GRAZES for 1 (1.2+)"),
    ("hero to-hit", "src/monster_ai.c:185",
     "miss if rn2(20) >= 12 + (at_dex >> 1) + (eff_luck() >> 1)",
     "hero_hits(rng, dex, luck)"),
    ("hero damage", "src/monster_ai.c:189",
     "dmg = rn2(4) + 1 + weapon_dmg; +2 if St>=17, +1 if St>=14",
     "hero_dmg(rng, weapon_dmg, str)"),
    ("XP threshold", "src/monster_ai.c:84",
     "level up while xp >= xlvl * 20 (xlvl < 30)",
     "xp_threshold(xlvl)"),
    ("level-up HP", "src/monster_ai.c:85",
     "gain = rn2(4) + 2 + (at_con >= 14), capped so pmaxhp <= 250",
     "level_gain(rng, con)"),
    ("regeneration", "src/nexthack.c:544",
     "1 HP every 14/17/20 turns (Co>=16 / Co>=13 / else), halved by ring;"
     " heal_timer runs every turn, so a tick at full HP is lost",
     "regen_period(con, ring); Hero.tick(turns) carries the timer"),
    ("wandering monster", "src/monster_spawn.c:291",
     "upkeep() rolls rn2(amu_taken ? 25 : 70) == 0 each turn; spawns awake (:325)",
     "WANDER_P / WANDER_P_AMULET"),
    ("rest ('R')", "src/nexthack.c:1223",
     "rest_step: pass turns until full HP, Weak, a key, or an awake hostile in view",
     "rest_breakeven(con, ring, amulet) = wander_period / regen_period"),
    ("monster speed", "src/monster_ai.c:1207",
     "banks spd a turn (none 1 in 4 vs a Fast hero); acts per NORMAL_SPEED, twice at most",
     "fight(): mv/pmv points for the monster and the dog"),
    ("monsters per level", "src/monster_spawn.c:146",
     "count = 2 + eff_depth(), capped at 8",
     "spawn_count(depth)"),
    ("gear power", "src/item.c gear_eff",
     "eff = prop + ench - ero; +1 blessed, -2 cursed; armour redux = max(eff-1,1)",
     "gear_eff(obj) / armor_redux(eff)"),
    ("worn set", "src/item.c recompute_gear",
     "every worn '[' piece adds; armor_def saturates at ARMOR_CAP",
     "Hero.recompute() -- one piece per SL_* slot since 1.3"),
    ("floor enchantment", "src/item.c:1214",
     "roll = (h >> 5) % 100; +1 if roll < depth, +2 if roll < depth/3",
     "floor_ench(h, depth)"),
    ("floor BUC", "src/item.c:1221",
     "r = (h >> 11) & 7 -- 5/8 uncursed, 2/8 cursed, 1/8 blessed",
     "floor_buc(h)"),
    ("force bolt", "src/spells.c:95",
     "a cast bolt hits the first monster in line for d(2,12)",
     "bolt_dmg(rng, xlvl)"),
    ("casting", "src/spells.c:145",
     "Pw is spent first; the cast fails if rn2(20) >= at_int + xlvl",
     "cast_ok(rng, intel, xlvl)"),
    ("power regen", "src/nexthack.c:555",
     "1 Pw every 8 turns for the Wizard, else 12 (Wi>=14) or 18;"
     " pw_timer runs only while Pw is short",
     "pw_period(wis, wizard); Hero.tick(turns) carries the timer"),
    ("waking", "src/monster_ai.c:312",
     "a sleeper next to you wakes at once -- with stealth, one turn in three",
     "fight(): asleep at the first blow only if stealthy, 2 in 3"),
    ("backstab", "src/monster_ai.c:196",
     "the Rogue on a sleeper: + rn2(xlvl) + 1 + xlvl/4",
     "fight()"),
    ("camera", "src/item_use.c:671",
     "the flash blinds 5..14 turns: no strikes, no dodging (src/monster_ai.c:948)",
     "fight(): flashed at big hitters (bite die >= 6) from Dlvl 20"),
    ("power growth", "src/monster_ai.c:99",
     "each level +2 max Pw (In>=14) or +1, while below 30",
     "Hero.gain_xp"),
    ("Caveman speed", "src/monster_ai.c:106",
     "a Caveman turns Fast at experience level 7 (2026-12)",
     "Hero.gain_xp"),
    ("amulet gauntlet", "src/monster.c:176",
     "pool depth = amu_taken ? eff_depth() + CLIMB_POOL : eff_depth()",
     "pool(depth + t.CLIMB_POOL) -- note the BITE still uses the real depth"),
    ("the Wizard of Yendor", "src/wizard.c:112",
     "wiz_tick: +1 HP a turn, gone under WIZ_FLEE, steals 1 blow in WIZ_STEAL",
     "wiz_level(): bouts on the climb's time, the stairs fight to the death"),
    ("astral plane", "src/ascend.c:78",
     "3 priests (flat 45 HP) + the field filled to 8 slots from the Amulet's pool",
     "do_astral(): the field at engage, then rn2(3) wrong priests"),
]


def bolt_dmg(rng, xlvl):
    """src/spells.c:95 -- force bolt, NetHack's d(2,12) since 1.6"""
    return rng.rn2(12) + rng.rn2(12) + 2


def cast_ok(rng, intel, xlvl):
    """src/spells.c:145 -- the Pw is already spent when the mind fumbles"""
    return rng.rn2(20) < intel + xlvl


def pw_period(wis, wizard=False):
    """src/nexthack.c:555 -- the Wizard's mind refills fastest"""
    return 8 if wizard else 12 if wis >= 14 else 18


def mon_spawn_hp(mt, depth):
    return mt.hp + depth // 2


def mon_bite(rng, mt, depth):
    return rng.rn2(mt.dmg) + 1 + depth // 4


def apply_soak(bite, armor_def):
    """src/monster_ai.c:238 -- armour SUBTRACTS, with a floor of 1.

    Until 1.2 a covered blow was a total miss, and this returned None for it.
    That rule was all-or-nothing at both ends of the dungeon; now the armour
    turns the blow into a graze instead, so every attack lands for at least 1."""
    d = bite - armor_def
    return 1 if d < 1 else d


def hero_hits(rng, dex, luck=0):
    return rng.rn2(20) < 12 + (dex >> 1) + (luck >> 1)


def hero_dmg(rng, weapon_dmg, strength):
    d = rng.rn2(4) + 1 + weapon_dmg
    if strength >= 17:
        d += 2
    elif strength >= 14:
        d += 1
    return d


def xp_threshold(xlvl):
    return xlvl * 20


def level_gain(rng, con):
    return rng.rn2(4) + 2 + (1 if con >= 14 else 0)


def regen_period(con, ring=False):
    p = 14 if con >= 16 else 17 if con >= 13 else 20
    return p >> 1 if ring else p


def spawn_count(depth):
    return min(2 + depth, 8)


def armor_redux(eff):
    """src/item.c:487 -- an armour piece shields eff-1 (at least 1)"""
    return 0 if eff <= 0 else (eff - 1 if eff > 1 else 1)


def armours(o):
    """src/item.c recompute_gear -- of the rings, only protection adds to AC
    and to armor_def (every ring's gear_eff used to, so a blessed ring of
    anything was +1)"""
    return o.cls != "=" or o.name == "ring of protection"


def floor_ench(h, depth):
    roll = (h >> 5) % 100
    e = 0
    if roll < depth:
        e = 1
    if roll < depth // 3:
        e = 2
    return e


def floor_buc(h):
    r = (h >> 11) & 7
    return "uncursed" if r < 5 else "cursed" if r < 7 else "blessed"


def buc_mod(buc):
    return 1 if buc == "blessed" else -2 if buc == "cursed" else 0


def potion_heal(rng, prop):
    """src/item_use.c do_quaff -- heal = rn2(6) + prop"""
    return rng.rn2(6) + prop


SLEEP_P = 0.5   # src/monster_spawn.c:27 -- spawns_asleep is (hash & 1)


# ---------------------------------------------------------------------------
# 4. The hero model: one struct the duel and the run sim both fight with.
# ---------------------------------------------------------------------------

class Hero(object):
    def __init__(self, cls, tables):
        self.t = tables
        self.cls = cls
        self.st, self.dex, self.con, self.i, self.wis, self.cha = cls.at
        self.maxhp = cls.hp
        self.hp = cls.hp
        self.xlvl = 1
        self.xp = 0
        self.luck = 0
        self.weapon_dmg = 0
        self.armor_def = 0
        self.potions = []            # otyps of carried healing potions
        self.maxpw = cls.pw
        self.pw = cls.pw
        self.spells = set()          # read from the kit's spellbooks at once
        self.stealthy = bool(cls.intr & tables.INTR_STEALTH)
        self.rogue = cls.idx == tables.PC_ROGUE
        self.fast = bool(cls.intr & tables.INTR_FAST)   # INTR_FAST (1.9): the Samurai
        self.clock = 0               # turns fought, for Fast's 1 in 4 (game: turns)
        self.heal_timer = 0          # src/nexthack.c:547, across fights and levels
        self.pw_timer = 0            # src/nexthack.c:555
        self.wizard = cls.idx == tables.PC_WIZARD
        self.caveman = cls.idx == tables.PC_CAVEMAN   # Fast from XL 7
        self.charges = 0             # the camera's (src/item.c give_item: 50)
        # best-worn tracking: item.c equips the highest prop+ench-ero
        self.best_wpn = None         # (eff,) of the wielded weapon
        self.wpn_two = False         # it takes both hands (SL_TWOHAND)
        self.wpn_silver = False      # silver: double against V and i
        self.twohand = False         # the --twohand policy (simulate_run sets it)
        self.best_slot = {}          # armour slot -> eff of the piece worn
        self.rings = []              # effs of the rings on: two hands (1.9)
        for otyp, equipped in cls.kit:
            o = tables.objs[otyp]
            if o.cls == "!" and o.prop > 0:
                self.potions.append(otyp)
            if o.cls == "&":
                self.spells.add(o.prop)
            if o.name == "expensive camera":
                self.charges = 50
            if equipped:
                self.offer(o.cls, o.prop, o.slot)
        self.recompute()

    # -- src/item.c:824 item_find_best_gain + :461 recompute_gear ------------------
    def offer(self, cls, eff, slot=0, silver=False):
        """consider a piece of gear.  Armour is per SLOT since 1.3 (do_wear
        takes off only the piece that slot already holds), so a shield and a
        suit are both worn rather than one replacing the other.  Since 1.6 a
        two-handed weapon and a shield exclude each other (src/item.c
        item_find_best / item_find_best_gain): 'w' passes a two-hander over
        while a shield is worn, 'W' a shield while a two-hander is wielded --
        so this hero, like the game's own choosing, keeps whichever came first
        (the player could 'T' one off since 1.9; --twohand models that)."""
        if eff <= 0:
            return False
        if cls == ")":
            if slot == self.t.SL_TWOHAND and self.t.SL_SHIELD in self.best_slot:
                if not self.twohand or (self.best_wpn is not None and eff <= self.best_wpn):
                    return False
                del self.best_slot[self.t.SL_SHIELD]   # --twohand: T the shield off, w
            if self.best_wpn is None or eff > self.best_wpn:
                self.best_wpn = eff
                self.wpn_two = slot == self.t.SL_TWOHAND
                self.wpn_silver = silver
                return True
        elif cls == "[":
            if slot == self.t.SL_SHIELD and self.wpn_two:
                return False
            if slot not in self.best_slot or eff > self.best_slot[slot]:
                self.best_slot[slot] = eff
                return True
        elif cls == "=":
            # src/item_wear.c do_puton: two ring hands since 1.9, so the
            # model keeps the best two -- a swap is T then P in the game
            if len(self.rings) < 2:
                self.rings.append(eff)
                return True
            if eff > min(self.rings):
                self.rings[self.rings.index(min(self.rings))] = eff
                return True
        return False

    def recompute(self):
        """src/item.c recompute_gear -- every worn piece adds, then the total
        saturates at ARMOR_CAP.  Without the cap five enchanted slots reach
        armor_def 17-19 against a single suit's 10, which measured 30-99% of
        runs won."""
        self.weapon_dmg = self.best_wpn or 0
        redux = sum(armor_redux(e) for e in self.best_slot.values())
        redux += sum(self.rings)
        cap = getattr(self.t, "ARMOR_CAP", 255)
        self.armor_def = cap if redux > cap else redux

    def gain_xp(self, rng, amt):
        """src/monster_ai.c:81"""
        self.xp += amt
        while self.xlvl < 30 and self.xp >= xp_threshold(self.xlvl):
            gain = level_gain(rng, self.con)
            self.xlvl += 1
            if self.maxhp + gain > 250:
                gain = 0 if self.maxhp >= 250 else 250 - self.maxhp
            self.maxhp += gain
            self.hp += gain
            if self.caveman and self.xlvl == 7:   # src/monster_ai.c:106
                self.fast = True
            if self.maxpw < 30:             # src/monster_ai.c:99
                pwg = 2 if self.i >= 14 else 1
                self.maxpw += pwg
                self.pw += pwg

    def tick(self, turns=1):
        """`turns` of upkeep()'s regeneration (src/nexthack.c:544-560), on
        the game's own timers -- which run across fights and levels.  Until
        2026-12-03 the run model mended (walk // regen_period) after each
        fight and dropped the rest: from Dlvl 6 that kept 84% of a Co 16
        hero's regeneration, 51% of a Co 13-15 one's and 60% of the rest's,
        a cliff at Co 16 that the game does not have.  heal_timer counts
        every turn, so a tick that falls at full HP is lost; pw_timer counts
        only while Pw is short."""
        p = regen_period(self.con)
        tt = self.heal_timer + turns
        self.hp = min(self.maxhp, self.hp + tt // p)
        self.heal_timer = tt % p
        if self.pw < self.maxpw:
            q = pw_period(self.wis, self.wizard)
            tt = self.pw_timer + turns
            g = tt // q
            if self.pw + g >= self.maxpw:
                self.pw, self.pw_timer = self.maxpw, 0
            else:
                self.pw, self.pw_timer = self.pw + g, tt % q

    def bolt_ready(self):
        """cast force bolt rather than swing? Only when it is known, the Pw is
        there, and its expected harm beats the blade's -- the choice a caster
        actually makes. Expected values, not rolls: the policy, not the dice."""
        t = self.t
        if t.SP_FORCE not in self.spells or self.pw < t.sp_cost[t.SP_FORCE]:
            return False
        bolt = 13.0 * min(1.0, (self.i + self.xlvl) / 20.0)   # E[d(2,12)], spells.c:95
        stb = 2 if self.st >= 17 else 1 if self.st >= 14 else 0
        hit = min(1.0, (12 + (self.dex >> 1) + (self.luck >> 1)) / 20.0)
        return bolt > (2.5 + self.weapon_dmg + stb) * hit

    def cast_bolt(self, rng):
        """spend the Pw, then maybe fumble: the damage, 0 on a fumble"""
        self.pw -= self.t.sp_cost[self.t.SP_FORCE]
        return bolt_dmg(rng, self.xlvl) if cast_ok(rng, self.i, self.xlvl) else 0


# ---------------------------------------------------------------------------
# 5. One fight, turn by turn, in the game's own order.
# ---------------------------------------------------------------------------

def fight(rng, hero, mt, depth, asleep=None, pet_dmg=0, mhp=None,
          regen=0, flee_below=0, steal=0, out=None, tick=False):
    """Melee a single monster to the death.  Returns (won, hp_lost, turns).

    The Wizard of Yendor's rules (2.0, src/wizard.c) are three knobs: he
    mends `regen` a turn and vanishes once under `flee_below` -- both in
    wiz_tick, between your swing and his answer -- and each blow of his that
    does not kill takes the Amulet one time in `steal`.  `out`, if given,
    says how it ended ("killed", "died", "fled", "stole") and his HP then.

    Order mirrors the turn loop (src/mainentry.c): the hero swings, then
    monsters_turn() answers, and upkeep() between them mends the hero:
    with `tick` (the run model) every turn of the fight runs Hero.tick.  The
    per-fight tables (duel, curves, rest, gauntlet) leave it off, so their
    HP lost is a fight's gross cost.  A sleeping monster cannot dodge (the sneak
    attack always lands, src/monster_ai.c:184) and does not answer until the
    blow wakes it (src/monster_ai.c:134 m_sleep = 0 on any hit).

    Since 1.9 the answer is paid for in speed (src/monster_ai.c monsters_turn):
    each round the monster banks mt.spd -- none one round in four against a
    Fast hero -- and bites once per NORMAL_SPEED it holds, twice at most.
    The dog banks the 'd' row's speed the same way.  Both start half a round
    in: a fresh level zeroes m_mv, but a monster walks to you before it bites.
    """
    ns, pet_spd = hero.t.NORMAL_SPEED, hero.t.PET_SPD
    mv = pmv = ns // 2
    if mhp is None:                     # the Astral's priests come flat
        mhp = mon_spawn_hp(mt, depth)
    if out is None:
        out = {}
    out["how"] = "killed"
    if asleep is None:
        asleep = rng.rn2(2) == 0        # spawns_asleep is a coin from a hash
        # ...but a sleeper next to you wakes before you can strike unless you
        # are stealthy, and even then stirs one turn in three
        # (src/monster_ai.c:312 still_asleep)
        asleep = asleep and hero.stealthy and rng.rn2(3) != 0
    start = hero.hp
    turns = 0
    blind = 0
    # the Tourist flashes the big hitters while they cross the room
    if hero.charges and not asleep and mt.dmg >= 6 and depth >= 20:
        hero.charges -= 1
        blind = rng.rn2(10) + 5         # src/item_use.c:671
        turns += 1
        if tick:
            hero.tick()
    if not asleep and hero.bolt_ready():
        mhp -= hero.cast_bolt(rng)      # one bolt while it crosses the room
        turns += 1
        if tick:
            hero.tick()
        if mhp <= 0:
            return True, start - hero.hp, turns
    while True:
        turns += 1
        if hero.bolt_ready():
            mhp -= hero.cast_bolt(rng)
        elif asleep or blind or hero_hits(rng, hero.dex, hero.luck):
            d = hero_dmg(rng, hero.weapon_dmg, hero.st)
            if hero.rogue and asleep:   # src/monster_ai.c:196 backstab
                d += rng.rn2(hero.xlvl) + 1 + (hero.xlvl >> 2)
            if hero.wpn_silver and mt.ch in "Vi":
                d *= 2                  # src/monster_ai.c art_slays: silver
            mhp -= d
        asleep = False                  # the swing wakes it either way
        if tick:                        # src/mainentry.c: upkeep() after the act
            hero.tick()
        if mhp <= 0:
            return True, start - hero.hp, turns
        if regen:                       # src/wizard.c wiz_tick
            mhp = min(mhp + regen, mt.hp)
        if mhp < flee_below:
            out["how"], out["mhp"] = "fled", mhp
            return False, start - hero.hp, turns
        # src/monster_ai.c monsters_turn: a Fast hero's free turn banks nothing
        # for anyone, the dog included -- on the game's turn counter, which runs
        # across fights (a per-fight count would rarely reach its 4th round)
        hero.clock += 1
        free = hero.fast and hero.clock % 4 == 0
        if pet_dmg:
            if not free:
                pmv += pet_spd
            for _ in range(2):
                if pmv < ns:
                    break
                pmv -= ns
                mhp -= pet_dmg
            if mhp <= 0:
                return True, start - hero.hp, turns
        if mt.ch == "@":                # the shopkeeper never fights back
            continue
        if not free:
            mv += min(mt.spd, 24)
        for _ in range(2):              # two passes at most
            if mv < ns:
                break
            mv -= ns
            if blind:                   # it cannot find you: no blow
                blind -= 1
                continue
            bite = mon_bite(rng, mt, depth)
            dealt = apply_soak(bite, hero.armor_def)
            if dealt:
                hero.hp -= dealt
                if hero.hp <= 0:
                    hero.hp = 0
                    out["how"] = "died"
                    return False, start, turns
                if steal and rng.rn2(steal) == 0:   # src/wizard.c wiz_steal
                    out["how"], out["mhp"] = "stole", mhp
                    return False, start - hero.hp, turns
        if turns > 400:                 # a stalemate is a loss of a kind
            out["how"] = "died"
            return False, start - hero.hp, turns


# ---------------------------------------------------------------------------
# 6. The floor's supply: what gear a depth actually offers.
# ---------------------------------------------------------------------------

def floor_gear_sample(t, depth, cls, seeds=400, cells=8):
    """The effective power of one class of item generated at this depth.

    Walks real (seed, cell) pairs through the game's own item_hash, so the
    distribution is the one the dungeon really produces -- not an assumed
    uniform.  Returns the list of eff values (prop + ench + buc)."""
    out = []
    for s in range(1, seeds + 1):
        ws = (s * 2654435761) & M16 or 1
        for c in range(cells):
            x, y = 3 + (c * 7) % 74, 2 + (c * 5) % 19
            h = item_hash(ws, depth, x, y)
            o = t.pick(cls, depth, h)
            eff = o.prop + floor_ench(h, depth) + buc_mod(floor_buc(h))
            out.append(max(eff, 0))
    return out


def mean(xs):
    return sum(xs) / float(len(xs)) if xs else 0.0


def pct(xs, p):
    if not xs:
        return 0
    s = sorted(xs)
    k = min(len(s) - 1, max(0, int(round(p / 100.0 * (len(s) - 1)))))
    return s[k]


# ---------------------------------------------------------------------------
# 7. A whole run, descent and ascent.
# ---------------------------------------------------------------------------

class RunOpts(object):
    """Every judgement call the model has to make is a named knob here, so the
    sensitivity of a conclusion to a guess can be measured instead of argued."""

    def __init__(self, turns_per_level=100, engage=0.8, pet=False,
                 pickup=True, quaff_at=0.35, ascend=True, twohand=False):
        self.turns_per_level = turns_per_level
        self.engage = engage          # fraction of the level's spawns fought
        self.pet = pet                # is the dog still alive and biting?
        self.pickup = pickup          # does the hero collect and wear the loot?
        self.quaff_at = quaff_at      # drink a healing potion below this * max
        self.ascend = ascend          # climb back out with the Amulet
        self.twohand = twohand        # drop the shield for a better two-hander


def level_loot(rng, t, hero, depth, opts):
    """The loot block of one ordinary level (src/levelgen.c:638) resolved
    through the game's own item hash, then offered to the hero."""
    if not opts.pickup:
        return
    ws = rng.next() or 1
    cell = [0]

    def draw(cls):
        cell[0] += 1
        x, y = 3 + (cell[0] * 11) % 74, 2 + (cell[0] * 7) % 19
        h = item_hash(ws, depth, x, y)
        o = t.pick(cls, depth, h)
        ench = floor_ench(h, depth) if cls in ")[" else 0
        eff = o.prop + ench + buc_mod(floor_buc(h)) if cls in ")[=" else o.prop
        if cls == "=" and not armours(o):
            eff = 0     # src/item.c recompute_gear: only protection armours you
        return o, max(eff, 0)

    o, eff = draw(")")
    hero.offer(")", eff, o.slot, o.name == "silver saber")
    o, eff = draw("[")
    hero.offer("[", eff, o.slot)
    for _ in range(1 if depth < 2 else 2):
        o, _e = draw("!")
        if o.prop > 0 and o.cls == "!":          # a healing kind
            hero.potions.append(o.idx)
    if depth >= 3 and rng.rn2(2):
        o, eff = draw("=")
        hero.offer("=", eff)
    hero.recompute()


def do_level(rng, t, hero, depth, opts, log=None, wz=None):
    """Fight through one level.  Returns True if the hero lived.  On the
    climb the Wizard of Yendor (wz) takes his share of the level's turns."""
    n = int(round(spawn_count(depth) * opts.engage))
    pool = t.pool(depth + t.CLIMB_POOL if opts.__dict__.get("amulet") else depth)
    if not pool:
        pool = t.pool(depth)
    tpl = opts.turns_per_level
    pet_dmg = 3 if opts.pet else 0        # the dog's mean bite, rn2(4)+2

    for i in range(n):
        walk = walk_share(tpl, n, i)
        mt = pool[rng.rn2(len(pool))]
        if mt.ch == "e":                  # the floating eye never attacks
            hero.tick(walk)               # ...but the walk to it still mends
            continue
        fight(rng, hero, mt, depth, pet_dmg=pet_dmg, tick=True)
        if not recover(rng, t, hero, mt, depth, opts, walk, log):
            return False
    if wz is not None:
        return wiz_level(rng, t, hero, depth, opts, wz, pool, log)
    return True


def walk_share(tpl, n, i):
    """the turns walked before fight i of n: the level's tpl, split whole"""
    return tpl * (i + 1) // n - tpl * i // n


def recover(rng, t, hero, mt, depth, opts, walk, log, xp=True):
    """What follows a fight: the death check, the XP, the regeneration of the
    `walk` turns to the next one, a heal cast or a potion.  False if it
    killed.  No XP for a fight the monster walked away from (xp=False)."""
    if hero.hp <= 0:
        if log is not None:
            log.append((depth, mt.name, hero.maxhp, hero.armor_def))
        return False
    if xp:
        hero.gain_xp(rng, mt.xp)
    hero.tick(walk)
    # src/spells.c:153 healing (1.9 model): a hurt caster with the book
    # spends the Pw before a potion -- the Pw comes back, a potion does not
    sp_heal = t.SP_HEAL
    while (hero.hp < hero.maxhp * opts.quaff_at and sp_heal in hero.spells
           and hero.pw >= t.sp_cost[sp_heal]):
        hero.pw -= t.sp_cost[sp_heal]
        if cast_ok(rng, hero.i, hero.xlvl):
            hero.hp = min(hero.maxhp, hero.hp + rng.rn2(8) + 6)
    if hero.hp < hero.maxhp * opts.quaff_at and hero.potions:
        ot = hero.potions.pop()
        hero.hp = min(hero.maxhp, hero.hp + potion_heal(rng, t.objs[ot].prop))
    return True


def simulate_run(rng, t, cls, opts, log=None):
    """One life.  Returns (outcome, depth) where outcome is
    'died' | 'won' | 'survived' (ran out of modelled dungeon)."""
    hero = Hero(cls, t)
    hero.twohand = opts.twohand
    opts.amulet = False
    for depth in range(1, t.DLVL_AMULET + 1):
        level_loot(rng, t, hero, depth, opts)
        if not do_level(rng, t, hero, depth, opts, log):
            return "died", depth
    if not opts.ascend:
        return "survived", t.DLVL_AMULET
    # the gauntlet: with the Amulet the pool is 15 floors deeper than the
    # ground under your feet (src/monster.c:176) -- but the BITE bonus still
    # keys off the real depth, which is the whole point of measuring it.
    opts.amulet = True
    wz = Wiz(rng, t)                       # amu_taken: he begins counting
    for depth in range(t.DLVL_AMULET, 0, -1):
        if not do_level(rng, t, hero, depth, opts, log, wz):
            return "died", -depth          # negative depth = died on the way up
    if not do_astral(rng, t, hero, opts, log, wz):
        return "died", ASTRAL              # on the plane, short of the altar
    return "won", 0


# Since 2.0 the climb out of Dlvl 1 leads to the Astral Plane, and the game is
# won at its altar. A death there is reported as this depth: not a floor, so
# the histograms leave it out and the runs report counts it on its own.
ASTRAL = 0
ASTRAL_FIELD = 5    # src/ascend.c:78 -- the plane fills to 8 slots, 3 are priests


def do_astral(rng, t, hero, opts, log=None, wz=None):
    """The Astral Plane (src/ascend.c astral_populate). Its own crowd, drawn
    from the Amulet's pool at eff_depth() 50, half of it asleep: fought at the
    same engage fraction as any level. Then the high priests of the altars
    that were not yours: an altar shows its god only from beside it
    (src/level.c altar_seen), and its priest prays on the row above, so the
    hero meets the wrong ones in whatever order the world dealt the temples --
    none, one or both, a third of the time each. A priest sleeps until then
    and wakes beside you unless you are stealthy (as fight() rules), and has
    a flat 45 HP (src/ascend.c:69). The wrong offering's bolt is not modelled:
    the god's name is plain once you stand there."""
    depth = t.DLVL_AMULET                 # eff_depth() on the plane
    pool = t.pool(depth + t.CLIMB_POOL) or t.pool(depth)
    n = int(round(ASTRAL_FIELD * opts.engage))
    priest = t.mon("M")
    wrong = rng.rn2(3)
    fights = n + wrong
    tpl = opts.turns_per_level
    pet_dmg = 3 if opts.pet else 0
    for i in range(n):
        walk = walk_share(tpl, fights, i)
        mt = pool[rng.rn2(len(pool))]
        if mt.ch == "e":
            hero.tick(walk)
            continue
        fight(rng, hero, mt, depth, pet_dmg=pet_dmg, tick=True)
        if not recover(rng, t, hero, mt, depth, opts, walk, log):
            return False
    for i in range(n, fights):
        walk = walk_share(tpl, fights, i)
        asleep = hero.stealthy and rng.rn2(3) != 0
        fight(rng, hero, priest, depth, asleep=asleep, pet_dmg=pet_dmg,
              mhp=priest.hp, tick=True)
        if not recover(rng, t, hero, priest, depth, opts, walk, log):
            return False
    if wz is not None:                     # he follows you onto the plane
        return wiz_level(rng, t, hero, depth, opts, wz, pool, log)
    return True


# ---------------------------------------------------------------------------
# The Wizard of Yendor (2.0, src/wizard.c).
# ---------------------------------------------------------------------------

WIZ_SEEN = {}       # how his comings ended, summed over every life


def wiz_timer(rng, lo, rnd):
    """src/wizard.c gone(): MIN + rng_next() % RND -- 16 bits, not rn2's 8"""
    return lo + rng.next() % rnd


class Wiz(object):
    """src/wizard.h wiz_t: up (on your level) or counting down to coming."""

    def __init__(self, rng, t):
        self.up = False
        self.amu = False
        self.hp = 0
        self.timer = wiz_timer(rng, t.WIZ_WAKE_MIN, t.WIZ_WAKE_RND)


def wiz_level(rng, t, hero, depth, opts, wz, pool, log=None):
    """The Wizard's share of one level of the climb (or the plane): as many of
    his comings as its turns hold, after the level's own fights.

    A coming is a bout (src/wizard.c wiz_tick): he appears beside you at full
    HP, mends a point a turn, and fights until he is under WIZ_FLEE -- he
    vanishes for WIZ_AWAY turns -- or a blow of his takes the Amulet (one in
    WIZ_STEAL), or one of you dies; killed, he is gone WIZ_RISE turns.  Near
    you he summons 1-2 of the climb's pool one turn in WIZ_SUMMON.  With the
    Amulet he waits on the up stairs, the way you must go, mending all the
    while, and fights to the death: the level is not over until he is dead.
    His bouts spend the level's turns but buy no regeneration -- the walking
    they interrupt already paid for it (do_level ticked the whole walk); the
    fights with his summons are turns of their own, and mend."""
    wm = t.mon("Y")
    top = wm.hp
    pet_dmg = 3 if opts.pet else 0
    left = opts.turns_per_level

    def summons(rounds):
        n = sum(1 + rng.rn2(2) for _ in range(rounds) if rng.rn2(t.WIZ_SUMMON) == 0)
        for _ in range(n):
            mt = pool[rng.rn2(len(pool))]
            if mt.ch == "e":
                continue
            fight(rng, hero, mt, depth, pet_dmg=pet_dmg, tick=True)
            if not recover(rng, t, hero, mt, depth, opts, 0, log):
                return False
        return True

    while True:
        if wz.amu:                         # on the stairs: you must get past
            hp = min(top, wz.hp + max(left, 0))
            _w, _l, turns = fight(rng, hero, wm, depth, pet_dmg=pet_dmg,
                                  mhp=hp, regen=1)
            WIZ_SEEN["stairs"] = WIZ_SEEN.get("stairs", 0) + 1
            if not recover(rng, t, hero, wm, depth, opts, 0, log):
                return False
            wz.amu = wz.up = False
            wz.timer = wiz_timer(rng, t.WIZ_RISE_MIN, t.WIZ_RISE_RND)
            left -= turns
            continue
        if not wz.up:
            if wz.timer > left:
                wz.timer -= max(left, 0)   # a level his bouts overran ends here
                return True
            left -= wz.timer
            wz.up, wz.hp = True, top
        if left <= 0:                      # up as you leave: he follows
            return True
        out = {}
        _w, _l, turns = fight(rng, hero, wm, depth, pet_dmg=pet_dmg, mhp=wz.hp,
                              regen=1, flee_below=t.WIZ_FLEE, steal=t.WIZ_STEAL,
                              out=out)
        how = out["how"]
        WIZ_SEEN[how] = WIZ_SEEN.get(how, 0) + 1
        if not recover(rng, t, hero, wm, depth, opts, 0, log,
                       xp=(how == "killed")):
            return False
        if not summons(turns):
            return False
        left -= turns
        if how == "killed":
            wz.up = False
            wz.timer = wiz_timer(rng, t.WIZ_RISE_MIN, t.WIZ_RISE_RND)
        elif how == "fled":
            wz.up = False
            wz.timer = wiz_timer(rng, t.WIZ_AWAY_MIN, t.WIZ_AWAY_RND)
        else:                              # stole: off to the stairs with it
            wz.amu, wz.hp = True, out["mhp"]


def run_batch(t, cls, opts, trials, seed=1):
    meta = random.Random(seed)
    outcomes = {"died": 0, "won": 0, "survived": 0, "astral": 0}
    deaths = {}
    ascent_deaths = 0
    log = []
    for _ in range(trials):
        what, d = simulate_run(fresh_rng(meta), t, cls, opts, log)
        outcomes[what] += 1
        if what == "died" and d == ASTRAL:
            outcomes["astral"] += 1         # past every floor: no depth bin
            ascent_deaths += 1
        elif what == "died":
            if d < 0:
                ascent_deaths += 1
                d = -d
            deaths[d] = deaths.get(d, 0) + 1
    return outcomes, deaths, ascent_deaths, log


# ---------------------------------------------------------------------------
# 8. Rest economics.
# ---------------------------------------------------------------------------

WANDER_P = 70       # src/monster_spawn.c:291 -- rn2(70), or rn2(25) with the Amulet
WANDER_P_AMULET = 25


def rest_breakeven(con, ring=False, amulet=False):
    """How much a fight may cost before resting stops paying for itself.

    'R' (src/nexthack.c:1223 rest_step) passes turns through the same
    upkeep() (src/mainentry.c:144) as a wait ('.', src/mainentry.c:127) or a
    search ('s', src/nexthack.c:1155), so whichever key spends the time,
    recovery is 1 HP every regen_period turns (src/nexthack.c:544).
    Meanwhile every turn rolls a wandering monster (src/monster_spawn.c:291).
    Resting is profitable only while

        1 / regen_period  >  hp_cost_per_fight / wander_period

    i.e. while a fight costs less than wander_period / regen_period HP.

    'R' does not dodge that cost, it only times it: an awake hostile coming
    into view ends the rest before the turn is charged (src/nexthack.c:1257),
    so each wanderer is one ordinary fight with the hero swinging first --
    the fight cmd_rest prices -- rather than free hits on a sleeper."""
    return (WANDER_P_AMULET if amulet else WANDER_P) / float(regen_period(con, ring))


# ---------------------------------------------------------------------------
# 9. Commands.
# ---------------------------------------------------------------------------

def h1(s):
    print("")
    print(s)
    print("=" * len(s))


def h2(s):
    print("")
    print(s)
    print("-" * len(s))


def cmd_tables(t, a):
    h1("Parsed out of %s" % os.path.relpath(t.src))
    h2("monsters (montypes[], src/monster.c)")
    print("  %-14s %2s %4s %4s %4s %6s  %s" %
          ("name", "ch", "hp", "dmg", "xp", "mindep", "special"))
    for m in t.mons:
        print("  %-14s %2s %4d %4d %4d %6d  %s" %
              (m.name, m.ch, m.hp, m.dmg, m.xp, m.mindep,
               "" if m.atk == "ATK_NONE" else m.atk[4:].lower()))
    h2("objects (objtypes[], src/item.c)")
    for o in t.objs:
        print("  %2d %s %-28s prop %2d  mindep %3d  %5dgp" %
              (o.idx, o.cls, o.name, o.prop, o.mindep, o.price))
    h2("classes (classes[], src/classes.c)")
    for c in t.classes:
        hero = Hero(c, t)
        print("  %-9s St%2d Dx%2d Co%2d  hp %2d  wield +%d  armor_def %d" %
              (c.name, c.at[0], c.at[1], c.at[2], c.hp,
               hero.weapon_dmg, hero.armor_def))


def cmd_formulas(t, a):
    h1("Every formula, next to the C it mirrors")
    for name, where, c, py in FORMULAS:
        print("")
        print("  %s   [%s]" % (name, where))
        print("      C : %s" % c)
        print("      py: %s" % py)


def cmd_curves(t, a):
    h1("Threat vs durability by depth")
    print("""
The monster half is exact -- pure arithmetic on the tables.  The hero half is
the MEDIAN of %d independently rolled gear paths down to that depth, so it is
what the dungeon typically hands out, not a best case.
""".strip() % 41)

    h2("the dungeon's half")
    print("")
    print("  %5s %5s %8s %8s %8s" %
          ("depth", "mobs", "mean HP", "raw bite", "max bite"))
    print("  " + "-" * 38)
    for d in a.depths:
        pool = [m for m in t.pool(d) if m.ch != "@"]
        print("  %5d %5d %8.1f %8.1f %8d" %
              (d, spawn_count(d), mean([mon_spawn_hp(m, d) for m in pool]),
               mean([(m.dmg + 1) / 2.0 + d // 4 for m in pool]),
               max(m.dmg + d // 4 for m in pool)))
    print("""
  mobs     = spawns per level (src/monster_spawn.c:146), capped at 8
  raw bite = mean damage rolled BEFORE armour (src/monster_ai.c:226)
  max bite = the biggest single blow the pool can roll""")

    for cls in ([t.cls_by_name(a.cls)] if a.cls else t.classes):
        h2(cls.name)
        print("")
        print("  %5s %6s %5s %5s %7s %9s %9s %8s" %
              ("depth", "maxHP", "+dmg", "def", "soaked", "HP/fight",
               "fights/bar", "verdict"))
        print("  " + "-" * 64)
        for d in a.depths:
            hero = _hero_at_depth(t, cls, d, a)
            pool = [m for m in t.pool(d) if m.ch not in "@e"]
            # share of every face of every bite die this armour absorbs whole
            faces, blocked = 0, 0
            for m in pool:
                for k in range(m.dmg):
                    faces += 1
                    if hero.armor_def >= k + 1 + d // 4:
                        blocked += 1
            meta = random.Random(31)   # one stream per trial (fresh_rng)
            lost = []
            for _ in range(a.trials // 4):
                rng = fresh_rng(meta)
                h = _clone(hero)
                h.hp = h.maxhp
                m = pool[rng.rn2(len(pool))]
                _w, l, _n = fight(rng, h, m, d)
                lost.append(l)
            cost = mean(lost)
            bar = hero.maxhp / cost if cost > 0.05 else 999
            verdict = ("untouched" if cost < 0.5 else
                       "safe" if bar >= 2 * spawn_count(d) else
                       "tight" if bar >= spawn_count(d) else "lethal")
            print("  %5d %6d %5d %5d %6.0f%% %9.1f %9s %8s" %
                  (d, hero.maxhp, hero.weapon_dmg, hero.armor_def,
                   100.0 * blocked / faces, cost,
                   "-" if bar > 900 else "%.1f" % bar, verdict))
        print("""
  soaked     = share of possible bites this armour absorbs ENTIRELY --
               armor_def >= bite prints a miss (src/monster_ai.c:238)
  HP/fight   = mean HP lost per single melee, fought to the death
  fights/bar = how many such fights one full HP bar buys, against the
               %d spawns a deep level throws at you
  verdict    = safe: a bar covers the level twice over; tight: about once;
               lethal: the level costs more than a full bar""" % 8)


def cmd_duel(t, a):
    h1("Duels: one hero, one monster, at full HP")
    cls = t.cls_by_name(a.cls) if a.cls else t.classes[0]
    print("""
%s with the median gear of each depth.  The cells are HP LOST, because the
win rate turned out to be the boring half of the answer: a hero who starts a
fight at full HP wins essentially every one-on-one in the game.  A cell is
marked with * if the hero lost even one of %d duels.
""".strip() % (cls.name, a.trials))
    depths = a.depths
    shown, seen = [], set()
    for m in t.mons:
        if m.ch in "@Gh" or m.name in seen:
            continue      # keeper never fights; mines natives; 'x'/'m' are one
        seen.add(m.name)
        shown.append(m)
    print("")
    print("  %-14s" % "monster" + "".join("%8s" % ("d%d" % d) for d in depths))
    print("  " + "-" * (14 + 8 * len(depths)))
    for m in shown:
        row = "  %-14s" % m.name
        for d in depths:
            appears = (m.mindep <= d if m.mindep != 255
                       else (d == t.DLVL_AMULET if m.ch == "M" else d >= 6))
            if not appears:
                row += "%8s" % "-"
                continue
            hero = _hero_at_depth(t, cls, d, a)
            meta = random.Random(99)   # one stream per trial (fresh_rng)
            wins, lost = 0, []
            for _ in range(a.trials):
                rng = fresh_rng(meta)
                h = _clone(hero)
                h.hp = h.maxhp
                won, l, _n = fight(rng, h, m, d)
                wins += won
                lost.append(l)
            row += "%7s%s" % ("%.1f" % mean(lost),
                              "*" if wins < a.trials else " ")
        print(row)
    print("""
  The floating eye never bites back but freezes you when you strike it and
  it lives (src/monster_ai.c:205) -- not modelled here, so read its row as
  'free XP, paid for in paralysed turns while everything else closes in'.
  The acid blob's row also understates it: it corrodes the weapon you hit
  it with (src/monster_ai.c:194), a cost that lands on later fights.""")


def _hero_at_depth(t, cls, depth, a, samples=41):
    """The model's MEDIAN hero on arrival at `depth`.

    Gear is a lottery -- the floor's enchant and BUC rolls, and whether a
    ring turned up at all -- so one sampled path is not a hero, it is an
    anecdote.  Walk `samples` independent dungeons down to `depth` and
    return the one whose armor_def is the median, which is the figure the
    duel and rest tables are about."""
    meta = random.Random(4242)   # one stream per trial (fresh_rng)
    heroes = []
    for _ in range(samples):
        rng = fresh_rng(meta)
        hero = Hero(cls, t)
        opts = RunOpts(a.turns, a.engage, a.pet, twohand=a.twohand)
        opts.amulet = False
        for d in range(1, depth + 1):
            level_loot(rng, t, hero, d, opts)
            if d < depth:
                hero.gain_xp(rng, int(spawn_count(d) * a.engage *
                                      mean([m.xp for m in t.pool(d)])))
        hero.hp = hero.maxhp
        heroes.append(hero)
    heroes.sort(key=lambda h: (h.armor_def, h.weapon_dmg))
    return heroes[len(heroes) // 2]


def _clone(h):
    import copy
    c = copy.copy(h)
    c.potions = list(h.potions)
    return c


def cmd_gear(t, a):
    h1("What the floor actually offers")
    print("""
Every ordinary level drops one weapon and one armour (src/levelgen.c:638).
Their power is resolve_floor's: the eligible type pool at that depth, plus a
depth-scaled enchantment and a BUC roll (5/8 uncursed, 2/8 cursed, 1/8
blessed).  Sampled through the game's own item_hash over real cells.
""".strip())
    print("")
    print("  %5s | %-28s | %-28s" % ("depth", "weapon eff (+dmg)", "armour eff"))
    print("  %5s | %6s %6s %6s %6s | %6s %6s %6s %6s" %
          ("", "mean", "p50", "p90", "best", "mean", "p50", "p90", "best"))
    print("  " + "-" * 68)
    for d in a.depths:
        w = floor_gear_sample(t, d, ")", a.seeds)
        ar = floor_gear_sample(t, d, "[", a.seeds)
        print("  %5d | %6.2f %6d %6d %6d | %6.2f %6d %6d %6d" %
              (d, mean(w), pct(w, 50), pct(w, 90), max(w),
               mean(ar), pct(ar, 50), pct(ar, 90), max(ar)))
    h2("healing supply")
    print("""
  Potions are drawn from the whole eligible pool, so the share of them that
  actually heal falls as the pool widens with depth -- while the damage
  rises.  This is the supply curve for the recovery that costs one turn
  rather than hundreds, and so draws no wandering monsters (see the rest
  command).""")
    print("")
    print("  %5s %8s  %s" % ("depth", "healing", "eligible potions"))
    for d in a.depths:
        elig = t.eligible("!", d)
        print("  %5d %7.0f%%  %s" %
              (d, 100.0 * t.share("!", d, lambda o: o.prop > 0),
               ", ".join(o.name.replace("potion of ", "") for o in elig)))


def cmd_rest(t, a):
    h1("Rest economics: can you heal up between fights?")
    print("""
'R' rests (src/nexthack.c:1215 rest_step): the turn loop keeps passing turns
(src/mainentry.c:60) through the same upkeep() as a wait or a search, so it
saves keypresses, not HP.  Regeneration is 1 HP every 14-20 turns
(src/nexthack.c:543), and every turn also rolls a wandering monster at
1/%d -- 1/%d once you carry the Amulet (src/monster_spawn.c:287).

The rest ends before the turn is charged when an awake hostile comes into
view (src/nexthack.c:1249), so a wanderer costs one ordinary fight, not free
hits -- and wanderers spawn awake (src/monster_spawn.c:321), so the fights
below get no sneak attack.  Resting therefore pays only while an average
fight costs less than wander_period / regen_period HP:
""".strip() % (WANDER_P, WANDER_P_AMULET))
    print("")
    print("  %-24s %10s %12s %14s" %
          ("constitution", "HP/turn", "break-even", "with Amulet"))
    print("  " + "-" * 64)
    for label, con, ring in (("Co < 13", 12, False), ("Co 13-15", 13, False),
                             ("Co >= 16", 16, False),
                             ("Co >= 16 + ring of regen", 16, True)):
        p = regen_period(con, ring)
        print("  %-24s %10s %9.1f HP %11.1f HP" %
              (label, "1/%d" % p, rest_breakeven(con, ring),
               rest_breakeven(con, ring, amulet=True)))
    h2("what a fight actually costs")
    cls = t.cls_by_name(a.cls) if a.cls else t.classes[0]
    print("")
    print("  %s, model gear, mean HP lost per single melee:" % cls.name)
    print("")
    print("  %5s %10s %12s" % ("depth", "HP/fight", "resting?"))
    for d in a.depths:
        hero = _hero_at_depth(t, cls, d, a)
        meta = random.Random(31)   # one stream per trial (fresh_rng)
        lost = []
        pool = [m for m in t.pool(d) if m.ch not in "@e"]
        for _ in range(a.trials):
            rng = fresh_rng(meta)
            h = _clone(hero)
            h.hp = h.maxhp
            m = pool[rng.rn2(len(pool))]
            _w, l, _n = fight(rng, h, m, d, asleep=False)  # a wanderer: awake
            lost.append(l)
        be = rest_breakeven(hero.con)
        print("  %5d %10.1f %12s" %
              (d, mean(lost), "pays" if mean(lost) < be else "LOSES"))
    print("""
  LOSES means the wandering monsters a rest attracts cost more HP than the
  rest restores: past that depth the only recovery is potions.

  Left out, and pulling opposite ways: 1/%d is the roll, not the arrival
  rate -- a spawn in view, in a shop or onto a full monster list is dropped
  (src/monster_spawn.c:293-309), so resting is a little cheaper than shown;
  but each HP also costs 14-20 turns of food, and 'R' stops at Weak
  (src/nexthack.c:1243), which this table does not price.""" % WANDER_P)


def cmd_runs(t, a):
    h1("Full runs: where the dungeon kills you")
    print("""
%d lives per class under the model's play policy: fight %.0f%% of every
level's spawns to the death, wear the best of what the floor drops, drink a
healing potion below %.0f%% HP%s, then dive.  Read the SHAPE, not the
absolute rate -- the assumptions are listed at the end.
""".strip() % (a.trials_runs, 100 * a.engage, 100 * RunOpts().quaff_at,
               ", the dog fighting alongside" if a.pet else ", no pet"))
    csv_rows = []
    for cls in ([t.cls_by_name(a.cls)] if a.cls else t.classes):
        opts = RunOpts(a.turns, a.engage, a.pet, twohand=a.twohand)
        outcomes, deaths, ascent, log = run_batch(t, cls, opts, a.trials_runs)
        tot = float(a.trials_runs)
        alld = sorted([k for k, v in deaths.items() for _ in range(v)])
        h2(cls.name)
        print("  won %.1f%%   died %.1f%% (%.1f%% of those on the way back up,"
              " %.1f%% on the Astral Plane)"
              % (100 * outcomes["won"] / tot, 100 * outcomes["died"] / tot,
                 100.0 * ascent / max(1, outcomes["died"]),
                 100.0 * outcomes["astral"] / max(1, outcomes["died"])))
        if alld:
            print("  death depth: p10 %d   median %d   p90 %d   deepest %d" %
                  (pct(alld, 10), pct(alld, 50), pct(alld, 90), max(alld)))
        print("")
        band = 5
        top = ((max(alld) if alld else 0) // band + 1) * band
        for lo in range(1, top + 1, band):
            n = sum(v for k, v in deaths.items() if lo <= k < lo + band)
            print("  d%-7s %-40s %4.1f%%" %
                  ("%d-%d" % (lo, lo + band - 1),
                   "#" * int(round(40.0 * n / tot)), 100.0 * n / tot))
        killers = {}
        for d, name, _mh, _ad in log:
            killers[name] = killers.get(name, 0) + 1
        top_k = sorted(killers.items(), key=lambda kv: -kv[1])[:6]
        print("")
        print("  killed by: " +
              ", ".join("%s %.0f%%" % (k, 100.0 * v / max(1, len(log)))
                        for k, v in top_k))
        for k in sorted(deaths):
            csv_rows.append((cls.name, k, deaths[k]))
    if a.csv:
        _write_csv(a.csv, "deaths.csv", ["class", "depth", "deaths"], csv_rows)
    print("""
  Model assumptions (each is a knob: --turns, --engage, --pet):
    * %d turns walked per level (a guess: see 'sweep'), and every turn of
      the walk and of the fights mends on the game's own timers -- at
      depth 8, about %.1f HP between two fights for a Co 12 hero;
    * the hero never flees a fight it has started, and never rests ('R');
    * a sleeper is still asleep at the first blow only for a stealthy hero
      (the Rogue; two times in three), as in the game;
    * the kit's spells are cast (force bolt, when it beats the blade, one
      bolt before an awake monster closes), and the Tourist's camera is
      flashed at the big hitters (bite die 6+) from Dlvl 20; but no wands,
      found spellbooks,
      altars (nor the artifacts they give), Excalibur or gain-level potions
      (all of which help the hero) -- and no wandering monsters, traps, hunger,
      dragon breath, poison, blindness or cursed gear (all of which hurt it);
    * every level's weapon and armour is found and worn.
  The first and last bullets make this OPTIMISTIC about gear and
  PESSIMISTIC about tactics; the shape of the curve is the finding.""" %
          (a.turns, a.turns / 6.0 / regen_period(12)))


def cmd_sweep(t, a):
    h1("Sensitivity: does the conclusion survive the guesses?")
    print("""
The run model has to guess three things it cannot read out of the source:
how many turns a level takes to walk, how much of it the player fights, and
whether the dog is still alive.  If the wall moved a lot across those
guesses, the wall would be an artefact of the guessing.  It does not.
""".strip())
    cls = t.cls_by_name(a.cls) if a.cls else t.classes[0]
    n = max(120, a.trials_runs // 3)
    print("\n  %s, %d lives per cell, median death depth:\n" % (cls.name, n))
    print("  %-28s %10s %10s %10s" % ("", "engage .5", "engage .8", "engage 1.0"))
    print("  " + "-" * 60)
    for turns in (100, 200, 400, 800):
        for pet in (False, True):
            label = "%d turns/level%s" % (turns, ", with dog" if pet else "")
            row = "  %-28s" % label
            for eng in (0.5, 0.8, 1.0):
                opts = RunOpts(turns, eng, pet)
                _o, deaths, _asc, _log = run_batch(t, cls, opts, n, seed=5)
                alld = sorted([k for k, v in deaths.items() for _ in range(v)])
                row += "%10s" % (pct(alld, 50) if alld else "survives")
            print(row)
    print("""
  Where the hero dies hardly moves: in every cell with deaths the median
  sits in the 40s, because since 2.0 most deaths come on the first floors
  of the climb, where the Amulet's deeper pool begins ('runs' splits them
  out).  What the guesses move is HOW MANY die, and the one they move most
  is turns per level -- how much regeneration the walk buys.  Its default
  (100) is not measured from play: it was set on 2026-12-03, when the
  per-fight floor came out of the regeneration, where the ten classes'
  sheets needed the fewest changes to keep NetHack's order.  It is also
  the lever 'R' pulls, so a larger --turns reads as a hero who rests --
  generously: the run model sends no wandering monsters, so it books a
  rest's HP without the fights the rest attracts, and below the depth where
  the rest table says LOSES it gets even the sign wrong.""")


def cmd_gauntlet(t, a):
    h1("The Amulet gauntlet: is the climb back out actually harder?")
    print("""
Carrying the Amulet widens the spawn pool by %d floors (src/monster.c:170)
and triples the wandering-monster rate (src/monster_spawn.c:287).  But the
bite bonus keys off the REAL depth, not the pool depth -- so near the
surface the dungeon sends its deep servants with shallow teeth.
""".strip() % t.CLIMB_POOL)
    cls = t.cls_by_name(a.cls) if a.cls else t.classes[0]
    print("")
    print("  %5s %-22s %10s %10s %9s" %
          ("depth", "toughest in pool", "descending", "ascending", "change"))
    print("  " + "-" * 62)
    for d in a.depths:
        hero = _hero_at_depth(t, cls, d, a)
        out = []
        for pool_depth in (d, d + t.CLIMB_POOL):
            pool = [m for m in t.pool(pool_depth) if m.ch not in "@e"]
            meta = random.Random(77)   # one stream per trial (fresh_rng)
            lost = []
            for _ in range(a.trials // 4):
                rng = fresh_rng(meta)
                h = _clone(hero)
                h.hp = h.maxhp
                m = pool[rng.rn2(len(pool))]
                _w, l, _n = fight(rng, h, m, d)   # bite uses the REAL depth
                lost.append(l)
            out.append(mean(lost))
        worst = max(t.pool(d + t.CLIMB_POOL), key=lambda m: m.hp)
        print("  %5d %-22s %8.1f HP %8.1f HP %8s" %
              (d, worst.name, out[0], out[1],
               "x%.1f" % (out[1] / out[0]) if out[0] > 0.05 else "-"))
    print("""
  Read the shallow rows: the pool is full of trolls and dragons, and they
  still cost the hero almost nothing, because a dragon at depth 5 bites for
  rn2(8)+1+1.  The gauntlet is a costume change, not a difficulty curve --
  it only bites once the real depth is deep enough to supply the bonus.""")


def _write_csv(dirname, name, header, rows):
    if not os.path.isdir(dirname):
        os.makedirs(dirname)
    path = os.path.join(dirname, name)
    with open(path, "w", encoding="utf-8") as f:
        f.write(",".join(header) + "\n")
        for r in rows:
            f.write(",".join(str(c) for c in r) + "\n")
    print("")
    print("  wrote %s" % path)


def cmd_report(t, a):
    for fn in (cmd_tables, cmd_curves, cmd_gear, cmd_rest, cmd_duel,
               cmd_gauntlet, cmd_runs, cmd_sweep):
        fn(t, a)


COMMANDS = {
    "tables": cmd_tables, "formulas": cmd_formulas, "curves": cmd_curves,
    "duel": cmd_duel, "gear": cmd_gear, "rest": cmd_rest, "runs": cmd_runs,
    "sweep": cmd_sweep, "gauntlet": cmd_gauntlet,
    "report": cmd_report,
}


def main(argv=None):
    p = argparse.ArgumentParser(
        description="NextHack balance instrument",
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog=__doc__)
    p.add_argument("command", nargs="?", default="report",
                   choices=sorted(COMMANDS))
    p.add_argument("--src", default=DEFAULT_SRC)
    p.add_argument("--csv", default=None, help="directory for raw CSV output")
    p.add_argument("--trials", type=int, default=4000,
                   help="Monte-Carlo samples per duel cell (default 4000)")
    p.add_argument("--trials-runs", type=int, default=600,
                   help="simulated lives per class (default 600)")
    p.add_argument("--class", dest="cls", default=None)
    p.add_argument("--turns", type=int, default=100,
                   help="turns walked per level (default 100)")
    p.add_argument("--engage", type=float, default=0.8,
                   help="fraction of a level's spawns fought (default 0.8)")
    p.add_argument("--pet", action="store_true",
                   help="the dog fights alongside the hero")
    p.add_argument("--twohand", action="store_true",
                   help="the hero drops the shield for a better two-handed "
                        "weapon (the game never does it by itself)")
    p.add_argument("--depths", default="1,2,3,5,8,12,16,20,25,30,40,50")
    a = p.parse_args(argv)
    a.depths = [int(x) for x in a.depths.split(",")]
    a.seeds = 300
    try:
        t = Tables(a.src)
    except ParseError as e:
        raise SystemExit("balance.py: the C tables no longer parse: %s\n"
                         "(the model refuses to run on stale numbers)" % e)
    COMMANDS[a.command](t, a)
    return 0


if __name__ == "__main__":
    sys.exit(main())
