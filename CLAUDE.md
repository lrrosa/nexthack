# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

NextHack is a NetHack-inspired roguelike written in C, built with **z88dk** (the
`zsdcc`/SDCC compiler) and tested in the **ZEsarUX** emulator. It is a fresh
engine on NetHack's design, not a recompile of NetHack's source — sized to fit
the Z80.

**One codebase builds two targets**: the **ZX Spectrum Next** (Z80N, `+zxn` —
hardware tilemap, 4bpp colour tiles, Layer 2 art, banked through the MMU) and the
plain **ZX Spectrum 128K** (`+zx` — ULA bitmap, 1-bit UDGs, a 32-column viewport
scrolling over the 80-wide map, banked through port `0x7FFD`). They share **all**
game logic; only the platform/render layer differs, selected at compile time by
`#ifdef __ZXNEXT`. **A change is not done until it is verified on both** — most
of the gotchas below are one target behaving differently from the other.

**A third target is being ported: the MSX1** (`+msx`, `__MSX__`; 64 KB RAM, an
ASCII16 MegaROM, `build-msx.ps1` → `nexthackmsx.rom`). The user chose it and
its base on 2026-11-21; the prototypes that proved the banking, the page-0 RAM
and the BDOS save are in `proto/msx`. It plays the **128K's** game: every
`#else` of an `#ifdef __ZXNEXT` is its code too, drawn on SCREEN 2 cell by cell
the way the 128K draws the ULA (`platform_msx.c`, see its header), so only the
platform layer is its own -- an `#ifdef __MSX__` in a shared file marks a ZX
assumption it does not share (the esxDOS, the ULA, the beeper, the AY's ports).
Phase 2 (2026-11-22) boots it to the title, the attract demo and a game on nine
emulated machines, since 2026-12-10 it plays the Spectrum's sound
effects on its key click (Sound, below), and since 2026-12-11 it saves to
disk through the disk ROM's BDOS (Save / restore, below); since 2026-12-12
it types on each machine's own keyboard layout, read out of its BIOS at boot
(`keyboard_msx.c`). Its renderer's hot paths went to Z80 the same day
(`platform_msx.c`): a turn and the text screens now take what the 128K's
do or less, while a full map redraw -- an overlay closed, a scroll, a new
level -- still costs 1.3 to 1.9 times the 128K's (openMSX against MAME, one
world): 16 VRAM bytes a cell at 29-31 T is the floor of a pattern per
cell. Still to come: a harness and a test on a real Expert. Until then the MSX build is not a release gate, but a
change to shared code should still build there.

**Project status & roadmap:** see `CHANGELOG.md` (one entry per release) and
`git log --oneline` — each commit is one phase. **1.0.0 shipped 2026-07-31** and
**2.0.0**, the Ascension (the Astral Plane and the Wizard of Yendor), on
2026-11-02, so the line is 2.x.y under SemVer now; the 0.x.y tags are the
pre-1.0 history. Start a session from this folder so this file is
auto-loaded.

## Build & run

The z88dk SDK and the ZEsarUX emulator live one directory up (`..\z88dk`,
`..\ZEsarUX`); they are not in this repo. **The build needs a nightly z88dk**
(`..\z88dk`, the v2.5-dev line, 2026-07 or newer; zsdcc base SDCC 4.5.0) for
its `__banked` trampoline — the game is **code-banked** (see Memory budget).
Verified: a nightly swap-in rebuilds clean with identical resident sizes (small
codegen drift in the banked pages is normal). Build/run are scripts run from
this folder:

```bat
build.bat            REM builds the whole Next game (forwards to build.ps1)
build.bat foo.c      REM builds a single .c file -> foo.nex
run-next.bat         REM runs nexthack.nex in ZEsarUX (Next; esxDOS auto-mounted, so 'S' save works)
run-next.bat foo.nex REM runs a specific .nex
run-zx128.bat        REM runs nexthack128.tap in ZEsarUX (128K; auto-loads the tape)
```
```powershell
.\build.ps1          # incremental + parallel Next build -> nexthack.nex (preferred)
.\build.ps1 -Clean   # force a full rebuild
.\build-zx128.ps1    # builds the ZX 128K target -> nexthack128.tap
.\build-msx.ps1      # builds the MSX target -> nexthackmsx.rom (in progress)
```

**Both targets run in ZEsarUX** (`..\ZEsarUX`, ZRCP on TCP :10000) -- CSpect and
the SD-image dance are gone. The 128K MUST be the **`.tap`**: appmake's `.sna`
boots the resident title but crashes on the first banked call (it doesn't carry
the code-banked RAM banks). ZEsarUX auto-mounts esxDOS onto the .nex's folder, so
save/restore works with no SD image (the old `run-sd.bat`, now removed).
**The MSX runs in openMSX**, headless, through the zrcp-verify skill's
`openmsx.ps1` (`F:\jogos\emuladores\MSX\openmsx`; system ROMs for the real
machines under `%TEMP%\nexthack-openmsx\share\systemroms`): it types keys or
presses matrix positions, then dumps VRAM, memory and a `screen.png`. Give a
machine with a disk drive ~14 s to reach the title -- its disk ROM boots first.
**openMSX 21 opens its window even with `renderer none`**, in front of the
user's work, so every openMSX starts on a hidden desktop of its own (the
skill's `hiddendesk.ps1`, 2026-12-12): launch it through that, never with
`Start-Process`.

The scripts set `ZCCCFG`/`PATH` (to `..\z88dk`), write each stale module's
text-packed copy into `src/txt/<target>/` (`tools/txtpack.py encode-dir`, see
The text dictionary -- so **the builds run Python 3**; the Next's falls back to
the plain sources without it, the 128K's needs it anyway), compile each copy to
a `.o` and then link:

```
zcc +zxn -clib=sdcc_iy -SO3 --max-allocs-per-node200000 -pragma-include:zpragma.inc <bank flags> -Isrc -c src/txt/next/foo.c -o src/foo.o
zcc +zxn -subtype=nex -vn -clib=sdcc_iy -startup=31 <CLIB heap sizes 0> -pragma-include:zpragma.inc -m <objs> -o nexthack -create-app
```

**The runtime is `-startup=31`, not 1** (1.8): startup 1 is the same CRT plus
z88dk's stdin/stdout terminal drivers, which the game never used -- it draws its
own tilemap/ULA cells and reads keys through `in_inkey`. With them went the stdio
and malloc heaps (`-pragma-define:CLIB_*=0`; file I/O is `esx_f_*` direct and
nothing allocates): 3.8 KB of the resident half on both targets. So `printf`,
`getchar` and `malloc` do not work in this game -- nothing is wired to them.
Those flags live on the link line in the build scripts, not in `zpragma.inc`,
because an edit there recompiles every module for a link-only setting.

`zpragma.inc` (`REGISTER_SP=0xBFF0`, `CRT_APPEND_MMAP=1`, `CLIB_BANKING_SEGMENT=3`)
and `mmap.inc` (the `PAGE_20/22/26/28_CODE` section ORGs) drive the banking;
`<bank flags>` are the per-module `--codeseg`/`--constseg` read from `banks.json`
(below). `build.ps1` **skips untouched modules and parallelises** across cores:
clean ~75s, one-module edit ~25s, no-op ~2s. `build.bat` forwards the full build
to it — per-module segment flags mean the old single zcc pass can no longer
express the banking — and keeps its own single-file `build.bat foo.c` mode.

### Bank assignment lives in `banks.json`
Which bank a module's **code** and **consts** go in is declared once per target
(`next`, `zx128`, `msx` -- whose bank n is two sections, `CODE_n` and `RODATA_n`)
in `banks.json` at the repo root, with the reason for each placement. `banks.ps1`
turns it into zcc's `--codeseg`/`--constseg`, and both build scripts read it. The
sources therefore carry **no `#pragma codeseg/constseg`** — an in-file pragma
silently *overrides* the command line (verified), so re-adding one takes that
module out of the manifest's control.

- Moving a module between banks is **one edit in `banks.json`**. A `.seg` stamp
  written next to each `.o` records the flags it was built with, so exactly the
  re-banked module recompiles (~25 s), not the tree.
- No `code`/`const` key = **resident**. `code` alone banks the code and leaves
  the string/const literals resident; adding `const` banks those too.
- The build **refuses an undeclared module** (it would land resident and silently
  eat stack-floor headroom) and checks the `colocate` groups: modules that hand
  consts or literals to each other's code must share one bank. That is the one
  bank mistake no size check can catch — it compiles, links, passes the 16 KB
  guards, then reads garbage at runtime with the bank paged out.

When adding a new `.c` module, put it in `src/`, add it to `$srcs` in `build.ps1`
and/or `$csrcs` in `build-zx128.ps1`, declare it in `banks.json` for each target
that builds it, and decide resident vs banked (see Memory budget).

### Where a module should go: `python tools/bankpack.py`
`banks.json` made *moving* a module one edit; `bankpack.py` decides **which bank**
instead of choosing by hand under pressure (that is how the 128K got two banks at
26 and 42 free bytes while two others held 21 KB between them). It reads the
`.o` files with `z88dk-z80nm`, so every size is what the linker will actually
place — build first; a missing `.o` makes it refuse rather than estimate.

```bash
python tools/bankpack.py plan zx128 --grow monster_ai=2000
```

- `measure` — per-module banked footprint. `report` — the current packing + slack.
- `plan` — the **fewest moves** that make everything fit (each move costs a
  recompile *and* a fresh emulator verification, so minimising moves beats
  minimising banks). `--grow mod=BYTES` asks the real question: a bank is about to
  overflow, what is the smallest fix? `--free BANK_4` asks the other one: give that
  bank headroom *now*, before it overflows -- and it keeps the plan whose tightest
  **touched** bank (the freed one and every destination) ends roomiest, so it never
  just moves the shortage. Its first version took the first bank with room and,
  asked to free the 128K's BANK_7, would have left BANK_1 at 123 B. Hot code still
  goes uncontended first. `--consolidate` packs into the fewest banks and prints
  the churn it costs. After 1.8.0 the search is exact: a move may come out of a
  bank that fits, to make room (its first version only emptied the full banks,
  and called a two-move swap a wall, #17); "NO PLACEMENT FITS" now means proven,
  and a search that runs out of nodes says so instead. `bankpack.py selftest`
  (CI) checks it against brute force.
- `compress` ranks every module by how well its banked bytes pack, using the
  game's own LZ. A **hint, not a plan**: only data read once into a destination
  that already exists can spend it — code never can, so a well-packing
  `code only` row is a mirage. It is what found the templates at 13%.
- On the 128K it also knows the **contended** banks (1/3/5/7, where the ULA steals
  cycles): `banks.json` marks per-turn modules `"hot": true` and a hot unit is
  steered to an uncontended bank when one has room. A preference, not a rule —
  `nexthack` itself sits in contended BANK_3 because its group has nowhere else.
- `apply` — writes that plan into `banks.json`, and is the only subcommand that
  writes anything. The edit is surgical (one line per moved module), so the
  hand-written `why` text survives — which the tool then tells you to fix, since
  it now describes the old bank. **Rebuild and re-verify in the emulator after
  applying:** every address in the touched banks moves, so a latent
  bank-discipline bug surfaces there and nowhere else.
- `tools/mktap128.py` derives the tape's bank blocks from `banks.json` too, so a
  repack that empties a bank drops that block by itself. The two failure modes it
  closes are opposite: a bank holding code but missing from the tape is absent at
  runtime (the first `__banked` call into it crashes), and a bank on the tape that
  no module was assigned to has no `.bin` for the loader to find.
- Colocate groups are packed as one indivisible unit, **including groups that share
  a module**: on the Next, `nexthack`+`classes`+`spells` and `nexthack`+the two
  Layer 2 palettes overlap, so all five move together or not at all.

**What it found (2026-08-30), and what was done about it.** Nothing was badly
packed: everything fitted, and the binding constraint was not free space. The wall
was the `nexthack` colocate group — one **indivisible** 16358 B unit on the 128K,
26 B under a full bank. No packing can help a unit that already sits alone in its
bank, so the only lever left was the other one: **`nexthack_lvl.c` was split out of
`nexthack.c`** (2026-08-31), taking the cold level half. BANK_3 went 26 B → 2229 B
free and PAGE_22 414 B → 2592 B. On the Next the new module took its own bank 15
(PAGE_30) instead of PAGE_20, which it would have squeezed to 344 B — the Next has
spare banks, so the split buys headroom on both targets instead of moving the
shortage from one bank to another. That is the shape of the next such fix too:
when a colocate group fills a bank, split a module or break the group (reach the
data through a `__banked` accessor instead of a pointer); never relocate.

**`item.c` was the second (2026-09-21)**: alone in its bank at 163 B (Next) and
240 B (128K), it gave up the use-verbs to `item_use.c` and went to 4376 / 4465 B
free. It is the first split that needed the accessor half of that rule. Its
catalogue is const-banked in `item.c`'s bank, so `item_use.c` may never hold a
pointer into it: what crosses is **values** -- `item_obj_prop(otyp)`,
`item_obj_cls(otyp)`, a slot, a class char. The item menu is the instructive
case. Its callers passed their prompt as a string, which after the split would
have been a pointer into `item_use.c`'s bank read with `item.c`'s mapped; since
each class had exactly one prompt, `select_item(cls)` now derives it itself and
only the char crosses. Two more habits worth keeping: the shared definitions
went into a private `item_int.h` rather than `item.h` (a `#define inv` in a
header half the game includes would rewrite any local of that name), and the
helpers `item.c` calls a lot got thin `__banked` wrappers instead of becoming
banked themselves -- a `__banked` call is the long trampoline form even inside
one bank, and `recompute_gear` alone has 14 internal callers.

**And again (2026-10-23)**: back at 157 / 37 B with a take-off command, a
second ring hand and stacks still to come, it gave the equipment verbs (`w`
`W` `P` and the amulet of life saving) to `item_wear.c` -- 2130 / 2046 B free.
Same rule, four more accessors (`item_obj_slot`, `item_gear_eff`,
`item_worn_with`, `item_obj_desc`; the last hands back obj_desc's buffer,
which is resident BSS). It cost 109 B of trampoline on the 128K and left
BANK_4 there at 277 B, which `T` then overflowed by 18. bankpack's fixes all
moved a module into BANK_0 (the room just made for item.c) or the AI's
BANK_6, so the split's line moved instead: the two choices that *scan* the
catalogue (`item_find_best`, `item_find_best_gain`) went back beside it,
where each item weighed is an array read rather than three trampolines, and
BANK_4 kept 596 B against BANK_0's 1409. The verbs act; item.c answers
questions about the catalogue. `balance.py` reads the `SL_*`
slots out of `item_int.h` now, and refuses to run without them.

**`nexthack.c` a third time (2026-10-25)**: three small features in one day
(the 128K dog's heel, the coloured HP, the passed doors) took the 128K's
BANK_3 from 283 to 132 B. The map cursor went to **`farlook.c`** --
`look_at`, `cursor_pick`, `do_farlook`, 1684 B on the 128K and 1623 on the
Next -- and BANK_3 has 1748 B, PAGE_22 1954. It was picked over the help and
score screens because nothing it touches points into the group: its literals
go to the resident `msg`, `floor_item_desc_at` hands back obj_desc's resident
buffer, and the three-word `align_name` was copied rather than shared. The
screens both print `class_name()`, a pointer into classes.c's consts, so each
would have needed a printing accessor left behind in the group. `hero_teleport`
stayed -- every teleport's one door -- and calls `cursor_pick` `__banked` with
pointers to its own locals: those may cross, because the stack is resident.
The 128K paid for it: BANK_6, the only bank with 1.7 KB to give, fell from
2083 to 399 B, and `bankpack --free BANK_6`'s one answer is farlook straight
back into BANK_3. Its six banks hold ~4.9 KB between them now, so the next
split there has to find its room before it can be made.

**And then into the resident half, on the 128K only (2026-11-21)**: 2.0 and
its fixes left the 128K's six banks with 2265 B between them, none over
610, and BANK_6 -- the uncontended bank the chase AI grows in -- at 91 B,
while the resident half had 3154 B. The user chose to make room before the
next features, so `farlook.c` went resident there as `wizard.c` had
(`FARLOOK_ENTRY` in `nexthack.h`, `__banked` only on the Next): BANK_6 went
to 1837 B free, the resident half to 1416 B, and the Next's `.nex` came out
byte for byte what it was. It could, because every call it makes out is to
resident code or to a `__banked` entry -- a plain call from it into a banked
module's static helper would run whatever bank was mapped, so keep it that
way. The resident half is now the smaller reserve on both machines (1416 B
here, 2788 on the Next): the next room has to come from somewhere else.

**And the text packed, on both (2026-11-21)**: the same day the string
literals got a 128-entry token dictionary (`tools/txtpack.py`, *The text
dictionary* below). The 128K's six banks went from 4015 B free between them
to 8310 -- BANK_0 196 → 708, BANK_1 608 → 734, BANK_3 515 → 1489, BANK_4
602 → 1523, BANK_6 1837 → 2140, BANK_7 257 → 1716 -- and the Next's by about
5 KB (PAGE_20 +90, PAGE_22 +932, PAGE_44 +1150 measured; PAGE_26/28/30 about
+220/+710/+1870 by the report). The dictionary and its decoder are resident:
168 B net on the 128K (1248 B left), 377 on the Next (2411 left), which has
fewer resident literals to pack. It is the lever that item.c's BANK_0 had
none of, alone in its bank. `txtpack.py report`'s per-bank figures are an
**upper bound**: it does not read `#ifdef`, so a module with text in both
targets' branches (save.c's prompts, item.c's screens) is counted twice --
BANK_0 gained 512 B of the 711 it promised and BANK_1 126 of 279. Ask
`bankmap.py` for the fact.

**The room was then spent (2026-12)** on the additions the user chose: `_`
travel (`travel.c`, 821 B, BANK_7 on the 128K) and the traps (`trap.c`,
~1.45 KB with the five old effects moved out of `nexthack.c`). The traps
went to the 128K's BANK_6 by `bankpack --free BANK_4` -- BANK_4 would have
kept 86 B and BANK_3, which the classes need, 225 -- so BANK_6 holds 593 B
for the chase AI now, not 2 KB. Both modules took nothing from the
resident half on either Spectrum: a `char` product in `trap.c` had linked
`__mulschar` there (15 B), so its sums are `int`. Watch for that one: a new
library helper lands resident.

There are no automated *behaviour* tests, and CI does not add any. Verification is
manual: build, then run in ZEsarUX and observe. The build agent **can** drive
ZEsarUX itself over ZRCP (read memory, inject keys) to verify most behaviour; the
human confirms the wall-clock *feel* (which ZRCP's CPU-pausing reads distort).

`.github/workflows/checks.yml` guards the **invariants** instead — no toolchain,
no emulator, seconds to run: the generated sources in `src/` still match their
tools, `banks.json` still matches what the builds compile (declared modules,
intact colocate groups, real bank names), `balance.py` can still parse the C
tables, the LZ streams still round-trip, and `cgcheck.py` still knows the
compiler's silent fault when it sees it (Gotchas). Run any of them locally the same
way. What CI cannot catch is the failure this architecture actually produces --
*the bank loaded garbage* -- which is why a bank change is still re-verified in
the emulator.

**Two skills in `.claude/skills/` carry the procedures this repo keeps needing:**
- **`zrcp-verify`** — the emulator harness (`zrcp.ps1`: launch per target,
  symbol lookup from the `.map`, read/poke, key injection, message-line decode
  on both renderers) plus the trap list. Use it to prove any change; do not
  hand-roll the plumbing. It also carries `mame.ps1`, a headless MAME harness
  (scripted steps, both targets): the second emulator, and the one that loads
  the real `.tap` through the 128 ROM and reads memory without stretching time.
- **`bank-budget`** — `python tools/bankmap.py` prints the resident half, every
  code bank's free tail and the **Bank-5 tenant map with overlap detection**;
  the skill holds the relocation procedure for a full bank. Run it *before*
  adding code, data, tiles or strings, and after any change to `NTILES`,
  `FOV_SLOTS` or `MAXINV`.

### Balance: measure it, don't guess it
`python tools/balance.py report` models the difficulty curve offline (a minute,
no emulator). It exists because 1.0 shipped without the balance pass and the
questions it answers -- how much HP a fight costs at depth N, how many fights a
full HP bar buys, where runs actually die -- cannot be answered by playing.

Three rules make its numbers trustworthy, and any change to the tool must keep
them: (1) `montypes[]`, `objtypes[]` and `classes[]` are **parsed out of the C**,
never retyped, and a table that stops parsing makes the tool refuse to run
rather than report stale numbers; (2) every formula carries the `file:line` it
mirrors (`balance.py formulas` prints them side by side) -- line numbers, so they
rot whenever code above them moves (by 1.4, 37 of the 40 pointed at the wrong
line); re-point them in the commit that moves the code; (3) the dice are the
game's own xorshift16 and item hashes, bit-exact -- **one stream per simulated
life** (`fresh_rng`): until 1.6 a batch ran 600 lives on one stream, which at
~3700 draws a life wrapped the 65535-step period ~33 times, so lives were
phases of one cycle and the Valkyrie's wins read 58% instead of 67%. So **after
tuning a table, re-running the tool measures the change immediately** -- that
is the point of it.

The model plays every class the way the game lets it: since 1.6 it casts the
kit's force bolt when that beats the blade, flashes the Tourist's camera at the
big hitters from Dlvl 20, and -- the other 1.6 correction -- a sleeper is still
asleep at the first blow only for a stealthy hero, as `still_asleep` rules;
it used to grant every class a free sneak attack in half its fights. The class
targets set 2026-10-05 (NetHack's order, measured with the dog over 5 seeds):
Valkyrie ~59%, Wizard ~43%, Rogue ~35%, Tourist ~19%. Before the signatures the
three were at 0-1%; without the dog every class is under 3%. The 1.9 four were
set to NetHack's order around them (2026-10-24, same measure): Samurai ~66%,
Barbarian ~61%, Priest ~51%, Healer ~17%. Two model corrections came with
them: a Fast hero's free turn runs on a clock across fights (`hero.clock`, as
the game's `turns` does -- counted per fight it almost never came round, and
Fast was worth 0.5 points instead of 16), and a hurt hero with the healing book
casts it between fights before drinking a potion. Wisdom 14 is a cliff for a
healer-caster: it is the Pw-regen threshold, 12 turns a point against 18 (the
Priest wins 47% at Wi 14 and 17% at Wi 13, measured 2026-12-03).
Since 2.0 the climb ends on the Astral Plane (`do_astral`): its field at the
engage fraction, from the Amulet's pool at depth 50, then none, one or both of
the wrong altars' priests, a third of the time each -- an altar shows its god
only from beside it. Measured as above (2026-11-01) it costs the Tourist 3.4
points (19.4 -> 16.0%), the Priest 1.2 and no other class anything. `runs`
reports deaths there apart from the depth bins. The **Wizard of Yendor**
(`wiz_level`, 2.0) follows the game's timers turn for turn across the climb:
each coming is a fight at the engage fraction's odds, which ends in his
flight under `WIZ_FLEE`, his death, or a theft -- and a theft costs the walk
back to the up stairs and a fight to the death there. The plan was to pay
for him by softening the climb's pool, and the model said no: the bite keys
off the real depth, so `CLIMB_POOL`'s +15 is worth under 1.5 points. The user
chose a Wizard who steals more than he kills over one too mild to matter
(2026-11-01): with the plane, every class is 1.4-3.5 points under its 1.9
rate and the Tourist 5.5 (Valkyrie 61, Wizard 40, Rogue 35, Tourist 14,
Samurai 64, Barbarian 60, Priest 47, Healer 16%); he kills 0.1-1.8% of runs
himself. His first draft (90 HP and a bite of 8, back every few hundred
turns) killed nearly every run.
The 2026-12 two were set the same way, into NetHack's order: the Caveman
between the Wizard and the Rogue, the Archeologist above the Healer and the
Tourist. Speed is what their sheets pay for.
**Since 2026-12-03 regeneration runs on the game's timers** (`Hero.tick`):
`heal_timer` and `pw_timer` count every turn, walked or fought, across
fights and levels, as `upkeep` does. Until then `do_level` mended
`(turns_per_level // n) // regen_period` after each fight and dropped the
rest -- the Fast clock's mistake again. From Dlvl 6 that kept 84% of a Co 16
hero's regeneration, 51% of a Co 13-15 one's and 60% of the rest's: a
cliff at Co 16 the game does not have, and **every figure above was
measured on it**. Mended at 200 turns a level every class won 70-98%, so
the default went to **100 turns a level** -- the value where the class
order needed the fewest sheet changes (summed distance from the targets
150 points, against 198 at 120 and 471 at 200; it is a calibration, not a
measurement of play) -- and eight sheets moved to put NetHack's order back
(`classes.c` says which): Samurai 67, Valkyrie 65, Barbarian 63, Priest 47,
Wizard 44, Caveman 37, Rogue 35, Archeologist 24, Healer 17, Tourist 14%
(5 seeds x 600 with the dog). Co 16 still counts (the Valkyrie at Co 15:
48%), now as a period of 14 turns against 17, not as a cliff. Wanderers
stay outside the model: added at the engage share (measured at 200 turns
a level) they took every class under 15%, nearly all on the climb, where
they come one turn in 25 -- but the model also leaves out wands, Elbereth,
prayer and the rest on the hero's side.

Subcommands: `tables curves duel gear rest gauntlet runs sweep report`
(`--class`, `--depths`, `--turns`, `--engage`, `--pet`, `--csv`). `sweep` exists
to show how much a conclusion depends on the three things the model has to guess
(turns per level, fraction of a level fought, whether the dog lives) -- quote it
whenever quoting a death depth. The 2026-08-29 findings are in the *Armour
cliff* report: defence plateaus at `armor_def` 7-8 by Dlvl 10 while the bite's
`+eff_depth()/4` grows forever, so absorption falls from 86% of blows to zero by
Dlvl 28; no monster can kill a full-HP hero one-on-one at any depth, and
nothing converted time into HP. `R` (rest, `rest_step` in `nexthack.c`) answered
that the next day, and `balance.py rest` prices it: it mends no faster than
waiting, and every rested turn rolls a wanderer, so it pays only while an
average fight costs under `wander_period / regen_period` (3.5-5 HP by Co). That
holds through Dlvl 25 for every class and fails by Dlvl 30 (Wizard, Tourist) or
40 (Valkyrie, Rogue): deeper, the wanderers a rest attracts cost more HP than
it heals.

### The 128K target must also run on RAM-expansion interfaces
The `.tap` is expected to work not only on a real 128K but on a **48K + external
RAM interface** (e.g. `tkmem128-ii`), which is how many people get 128K RAM.
Those boards implement the `0x7FFD` latch but *not* the machine around it. Two
standing rules, both already satisfied — do not regress them:
1. **Never enable the shadow screen (bit 3 of `0x7FFD`).** An external interface
   physically cannot do it (the ULA's display RAM is inside the machine), so it
   is the one documented incompatibility of such boards. We are immune because
   the renderer is dirty-cell and draws to the normal ULA bitmap; the only
   runtime writer of the port is `banked_call.asm`, whose `or 16` leaves bits
   3/5/6/7 clear. Bank 7 is therefore plain RAM to us (see `bank-budget`).
2. **Never depend on 128K-ROM system variables.** Such a board usually has no
   128K ROM, so `BANKM` (23388) is just the printer buffer full of garbage. The
   tape loader reads it to preserve the ROM-select bit and now masks it to
   **bit 4 only**: letting bit 5 through would hit the *paging lock* and freeze
   the latch before the banks finish loading. When writing `0x7FFD`, write the
   bits you need (banks 0-2, ROM 4) and force the rest to 0.

### Gotchas that waste time
- **128K: the `.tap` is the only artifact.** A `.sna` (appmake can still make one
  by hand) boots the resident title then crashes on the first banked call — it
  doesn't carry the code-banked RAM banks — so the build no longer emits one.
  `run-zx128.bat` needs `--noconfigfile` or
  the shared `.zesaruxrc` (left by `run-next.bat`) forces the Next machine and
  reloads the last `.nex` over the tape (see the `zesarux-zrcp-debugging` memory).
- SDCC's `warning 110 ... "EVELYN the modified DOG"` is a **harmless** peephole-optimizer
  message; ignore it.
- SDCC `int` is **16-bit**. Watch for overflow; `long` works but is slow.
- **A pointer plus a negative constant can assemble WRONG, with only a warning.**
  SDCC sometimes writes `p[-81]` as `ld a,+((0xffffffaf) & 0xFF)` /
  `ld a,+((0xffffffaf) / 256)`, and this z80asm clamps any literal above
  `0x7FFFFFFF` to 2147483647 -- so the offset came out as -1, not -81 (and a
  plain `(-81)/256` divides signed, giving 0 for the high byte). The BFS flood
  read the wrong wall byte and leaked through rock until ZEsarUX caught it
  (2026-09-27). The assembler's warning names `2147483647`; both build scripts
  now refuse a module whose log has one. Write such offsets from a lower base
  pointer (`base + 0/1/2`, see `FLOOD_TRY`) instead of a negative index.
- **SDCC miscompiles an equality test against a GLOBAL byte, with no warning at
  all** (found 2026-12-26). `tab[k] == g` comes out as `ld hl,_g` / `sub a,(hl)`,
  and the code after it believes A and HL still hold what they did: so
  `tab[k] == g || tab[k] == 3` tests the difference against 3, and
  `if (p->x == g) p->x = 0;` writes the 0 into `g`. On both Spectrums through
  2.1.1 that made `stash_store` hand out a level's taken items again on every
  visit, and `art_gift` keep two artifacts from every hero but the lawful; the
  MSX's generator reaches a global through IY and was right. Copy the global
  into a local first, or test the constant before it. All three builds compile
  with `--list` and refuse a module `tools/cgcheck.py` finds the shape in (its
  header says exactly what it looks for; `selftest` runs in CI).
- In PowerShell, `Set-Location` does **not** change .NET's cwd: `[IO.File]::ReadAllBytes`
  needs an absolute path.
- **A byte >= 128 in a string `print_str` draws is a token, not a tile**
  (2026-11-21, The text dictionary): the decoder expands it. A string meant to
  show a graphic tile goes through `puttile`, or through `sd_str`, which is not
  a sink. And **the compiler reads `src/txt/<target>/foo.c`**, the packed
  copy: its lines are `src/foo.c`'s, so errors and the `.map` point the right
  way, but never edit the copy -- the next build overwrites it.

## Architecture

Strict split between the **Next hardware platform layer** and **game logic**:

All source modules live in **`src/`**; the build scripts, `mmap.inc` and
`zpragma.inc` stay at the repo root (the build runs from root, where z88dk's
`CRT_APPEND_MMAP` looks for `mmap.inc`). `tools/` holds the asset converters
(title art, level templates), `docs/` the README images.

Modules are also split by **resident vs banked** (see Memory budget). Header `.h`
files declare the interface; the `.c` is resident (R) or banked (B):

| File | R/B | Responsibility |
|------|-----|----------------|
| `mainentry.c` | R | `main()` only: the turn loop / dispatcher (CRT entry — can't be banked) |
| `platform.c/.h` | R | hot Next hardware: tilemap draw primitives, text/messages, keyboard, file I/O; `master`/`inkcol` palette tables. The game reads keys only through `key_poll`/`key_wait_up`/`getkey*` and the ROM's clock and key latch only through `frame_clock*`/`key_latched` -- never `input.h` or a system-variable address, which a third machine would not have |
| `memmap.h` | — | every address the game picked itself, one table per target (2026-11-21): the Bank-5 buffers (`MM_DIST`, `MM_INV`, ...; each module keeps its own typed view, `#define dist ((uint8_t *)MM_DIST)`) and the system variables it reads. Bare numbers, so inline asm uses them too; `bankmap.py` reads it. The MSX's block puts the 128K's buffers in page 0, each 0x5B00 lower, so every alignment holds |
| `platform_init.c` | B | one-time setup: tilemap/font/tile/palette init (`tm_init`) + the `gfx[]` tile table (const-banked) |
| `rng.c/.h` | R | xorshift16 PRNG + `world_seed` |
| `level.c/.h` | R | terrain buffer + the per-cell leaves `terrain`/`walkable`/`tile_for`; `.h` declares the whole level interface |
| `levelgen.c` | B | procedural generation + gold/item persistence (owns room table + masks) |
| `levelfov.c` | B | field of view + save/restore (owns the fog-of-war pool) |
| `leveltmpl.c` | B | loader for the hand-drawn special-level templates (generated `leveltmpl_data.h`, LZ-packed and const-banked beside it) |
| `monster.c/.h` | R | monster arrays + per-monster leaves (`monster_at`, `mon_find`, `mon_tile`, `pick_mon`); catalogue |
| `monster_ai.c` | B | BFS chase and combat (the per-turn half) |
| `monster_spawn.c` | B | the cold third: level-entry spawning + the killed-monster mask and its save (split off when `monster_ai`'s bank filled) |
| `classes.c` | B | the class picker; banked *including* its consts and literals |
| `spells.c` | B | spellbooks and casting (`r` learns a book, `Z` casts) |
| `music.c` | B | the AY title theme — a 3-voice sequencer, not a tracker replayer; the title plays it twice through before the demo |
| `attract.c/.h` | B | the title's attract demo: ~15 s of magic-mapped levels walked to the stairs by a random class (see Title & victory screens) |
| `item.c/.h` | B | the inventory, the object catalogue and its names, the worn set's effects (`recompute_gear`), the floor and its stashes, pick up/drop |
| `item_use.c` | B | the verbs that activate or consume an item: quaff (and fountains), eat (and corpses), read, throw, zap, and `E` (engraving with a wand) |
| `item_wear.c` | B | the verbs that put gear on and take it off: `w` wield, `W` wear, `P` put on (two ring hands), `T` take off, and the amulet of life saving |
| `secret.c` | B | secret doors and corridors (1.8): hidden by side hash after `gen_level`, never cutting `<` off `>`; found by `s` |
| `feature.c` | B | the furniture (1.8): where sinks, thrones and graves stand; drinking from, kicking and dropping rings down a sink; graves' epitaphs and digging one up |
| `throne.c` | B | `#` (1.8): sitting, and NetHack's thirteen throne effects (no wish) |
| `trap.c` | B | what a sprung trap does (`trap_spring`, 2026-12): the five old kinds and five of NetHack's more -- arrow, squeaky board, magic trap, level teleporter, fire. Which cell hides which kind stays `trap_type`'s (`nexthack.c`) |
| `travel.c` | B | `_` travel (2026-12): a spot picked with the map cursor, or `<`/`>` for the seen stairs, then a step a turn down the chase field flooded from it (`dist_map_travel`) -- the rest loop's third occupation |
| `item_int.h` | — | item.c's internals, shared only with the modules split off it (`item_use.c`, `item_wear.c`) and the furniture's: `obj_t`, `inv`, the `O_*` ids and `SL_*` slots, and the `__banked` value API |
| `sfx.c/.h` | B | beeper sound effects; on the MSX, its own BeepFX player for the key click (see Sound) |
| `titlegfx0/1/2.c`, `victorygfx0/1/2.c` | B | the Layer 2 title / victory images (generated): 3×16 KB framebuffer thirds const-banked into banks 16/17/18 and 19/20/21 (see Title & victory screens) |
| `titlepal.c`, `victorypal.c` | B | each image's 9-bit palette, const-banked in `PAGE_22_CODE` next to the code that streams it |
| `scr.c` | B | **128K only** — unpacks the title/victory SCR screens onto the ULA (resident `lz_expand`); must sit in the same bank as their consts |
| `title_scr.c`, `victory_scr.c` | B | **128K only** — the generated SCR images (`tools/png2scr.py`), 6912 B each LZ-packed to ~4 and ~3 KB (1.8), banked consts |
| `puttile_asm.asm` | R | **128K only** — the ULA cell blits in hand-written Z80 |
| `esxdetect.asm` | R | **128K only** — probes for a DivMMC/esxDOS before a save is attempted |
| `platform_msx.c` | R | **MSX only** — SCREEN 2 cell blits in Z80 (the 128K's `puttile_asm.asm` through the VDP, `dm_row` included; a cell's 8 pattern bytes at 29 T, the TMS9918's floor with the display on, which openMSX enforces -- its `too_fast_vram_access_callback` flags a faster write, 0 in every test), `dist_clear`, `msx_blank` (clear_line's streamed run), the keyboard matrix (read through `MM_KEYS`, the layout table `keyboard_msx.c` builds), our own frame interrupt (JIFFY, the key latch and the disk ROM's timers), the page-0 RAM switch (`msx_boot`), and the save files through the disk ROM's BDOS |
| `keyboard_msx.c` | B | **MSX only** — the machine's own keyboard layout (2026-12-12): `kb_build`, from `msx_boot` while the BIOS is still in page 0, finds the BIOS's 48+48-byte table for rows 0-5 by its shape (the 26 letters with their capitals 48 on, the ten digits among the first 16 keys) and its keypad bytes after the codes of rows 7-8, and keeps their printable ASCII; a Japanese BIOS (the Korean ones too) works the Latin keys out in code, so the ID byte's JP nibble gives the JIS layout. The ID byte alone cannot choose: the Expert and the Russian Yamaha call themselves international. Proven on 36 openMSX machines of every keyboard type: the table types, key for key, what each BIOS types (but the Arabic machines, which boot in Arabic, and the Hotbits' boot-time CAPS LOCK: the game reads SHIFT alone) |
| `title_sc2.c`, `victory_sc2.c` | B | **MSX only** — generated (`tools/png2sc2.py`) SCREEN 2 pictures: the 128K's SCRs cell for cell (`png2scr.to_scr`), each ZX attribute's ink and paper through `zx2tms` -- the user's choice over a conversion of the art itself, which tinted the stone pink (2026-11-22). 12 KB raw each, with the `__banked` `show_*_scr` that shows each from its own bank |
| `banked_call.asm` | R | **128K only** — the vendored banking trampoline (the Next uses the SDK's) |
| `nexthack.c/.h` | B | game-state globals (resident DATA) + rendering, turn step, screens; `.h` declares its `__banked` entry points for `mainentry.c` (and `save.c`'s and `farlook.c`'s) |
| `save.c` | B | save & restore, split off it (2026-09-27): the file format, its length+sum trailer, the two-pass load and the prompt for a save that cannot be loaded |
| `nexthack_lvl.c` | B | the cold level half split off it: `build_level`, the altar/fountain/pet/follower placement, and the stairs |
| `farlook.c` | R/B | the map cursor, split off it (2026-10-25): `;` farlook (`look_at`) and `cursor_pick`, which teleport control (`hero_teleport`, still in `nexthack.c`) and `_` travel ask too -- it returns the key that ended it (`CUR_PICKED`, `nexthack.h`). **Resident on the 128K, banked on the Next** (2026-11-21) -- `FARLOOK_ENTRY` is `__banked` only there |
| `ascend.c/.h` | B | the end of the game (2.0): the Astral Plane's map (generated `astral_data.h`, from `tools/astral.txt`), its priests, and `d` the Amulet on an altar -- the win |
| `wizard.c/.h` | R/B | the Wizard of Yendor (2.0): his coming and going (`wiz_tick`, from `upkeep`), the theft (`wiz_steal`, his `ATK_AMU`) and his death (`wiz_died`, from `drop_held`). **Resident on the 128K, banked on the Next** -- `WIZ_ENTRY` is `__banked` only there |
| `game.h` | — | shared player/run state (`extern`s defined in `nexthack.c`) |
| `font_data.h` | — | the 8x8 font, generated by `tools/txt2font.py` from `tools/font/nexthack.txt` (see The font) |
| `txt_dict.h` | — | the text dictionary (resident consts, included by `platform.c` only), generated by `tools/txtpack.py` from `tools/txt_dict.json` (see The text dictionary) |

Shared mutable state (`hero_x/y`, `dlvl`, `php`, `gold`, `ac`, `xp`, `nutrition`, …)
is declared `extern` in `game.h` and **defined once in `nexthack.c`** (as resident
DATA — banked code's data is resident too). Modules include `game.h` to read/write it.

### Display (the tilemap)
- Renders on the Next **hardware tilemap, 80×32 chars** (`TM_W`×`TM_H`). The ULA layer
  is disabled (NextReg 0x68); only the tilemap shows. Runs at 28 MHz (NextReg 0x07).
- Tile/map data lives in **Bank 5** (fixed at CPU `0x4000-0x7FFF`, free because the
  program is at `0x8000+`): tile definitions at `0x4000`, tilemap at `0x6000`
  (NextReg 0x6F/0x6E). **Tile definitions must stay below `0x5C00`** (NextZXOS sysvars).
- **Tiles 0..127 = the game's font** (`font_data[]`, expanded at boot by
  `tm_init_font`; a tile id IS its code, 0..31 blank), used for text and coloured
  per cell via the attribute's palette **offset** (see palette below). Tiles 128+
  (`T_*` in `platform.h`) are **4bpp colour graphic tiles** (`gfx[]` in `platform_init.c`,
  const-banked) for map cells. Adding a graphic tile: add a `T_*` number, an entry in
  `gfx[]`, and bump the count in `load_gfx_tiles()`. In 80-column mode every pixel is
  **half-width**, so a tile shows 1:2 (a tall cell, like a text glyph): judge art at
  that aspect -- a shield drawn square read as a tombstone. The 128K draws its own
  1-bit `udg_src[]` at 1:1, so each tile is designed twice.
- **The tilemap's transparent pixel value is 0** (NextReg 0x4C in `tm_init`). A
  transparent pixel shows the fallback colour (NextReg 0x4A, black), and index 0 is
  black in every palette offset, so that is invisible. It was the reset value 0x0F
  until 2026-10-04 -- and index 15 is skin, so every face rendered black (the
  shopkeeper had no head). Don't move it back to 15 or give index 0 a colour.
- **Palette offsets** (tilemap palette, NextReg 0x43=0x30):
  - offset 0 (indices 0..15) = full-colour **master palette** for graphic tiles in view.
  - offset 1 (indices 16..31) = **dimmed master** (channels halved) for remembered,
    out-of-sight terrain. Half is the dimmest a grey stays neutral on 3-3-2 colour.
  - offsets 2..15 = black-paper/ink pairs for **coloured text** (`inkcol[]`).
    A glyph's pixels are only 0 or 1, so entries 2..15 of each are free: offset
    3's hold the **second monster palette** (`pal2[]` in `platform_init.c` --
    purple, pink and olive, which the master palette lacks; entry 1 is the
    dim-magenta ink, a usable purple). A tile drawn there is listed in
    `tile_pal2()` (`platform.h`) and its pixel values index `pal2[]`, not
    `master[]`; `draw_map` gives it attribute `PAL2_ATTR` in the two branches
    that draw a monster. **Monsters only**: a monster is never drawn dimmed,
    while an item or a wall needs offset 1's dimmed twin, which `pal2` has not.
    Recolouring a tile into it is a `gfx[]` edit plus a `tile_pal2` entry.
  - Gold in the status bar draws a graphic `T_DOLLAR` tile instead of the ROM `$`.
    That started as a workaround for CSpect, whose ROM had no `$` glyph; the ROM
    ZEsarUX loads does have one (checked), so the tile is now only a colour choice.
    Don't repeat the claim that the glyph is missing.
- **Rendering is a single full redraw per turn** (`draw_map` in `nexthack.c`) using a
  running tilemap pointer and inline FOV bit-tests for speed; writing each cell exactly
  once (rather than clear-then-fill) is what keeps it flicker-free. Status/message
  lines follow the same write-once-then-pad rule.
- **The 128K's `draw_map` is three paths over a 32-column viewport**, each writing a
  cell only where it differs from `VIEW_SHADOW` (what is on screen): fast (only the
  hero and monsters moved), mid (repaint the cells whose vis bit flipped, by XOR
  with `PREV_VIS`) and full. The full path's terrain sweep is `dm_row`
  (`puttile_asm.asm`), a row at a time, after `draw_map` has painted the monsters and
  the hero and marked them in `MON_MAP`. Only `map_dirty` (an overlay closed, a new
  level) **forces** every cell; an edge-scroll keeps the shadow and repaints what the
  new origin changed -- forcing it, and the C sweep, made each scroll a 0.6 s stall
  (now ~0.1 s). A new way to write over the map without setting `map_dirty` would
  leave the shadow lying, on every path.
- **`udg_ink[]` (`platform.c`) is each 128K tile's whole attribute, not just an
  ink**: `ink | paper<<3`, and every map path ORs BRIGHT (0x40) for a cell in
  sight. Since 2026-10-11 four tiles have a paper -- walls white on blue (15),
  doors black on red (16), shop walls yellow on red (22), the fountain cyan on
  blue (13); the mines' walls stay yellow on black so Minetown's shop stands
  out. A new path that draws a map tile must take the byte whole (never `& 7`),
  and a door's colours must read in all three walls it can sit in.

### The font (1.7)
Both machines print with one 8x8 font, not the ROM's: **Byteletter** from
DamienG's ZX Origins collection, modified. Its glyphs are art in
`tools/font/nexthack.txt` (each `@ <hex code> <char>` then 8 rows of `#`/`.`,
the changes listed in its header); `python tools/txt2font.py` writes
`src/font_data.h`, and CI checks it is current. `platform_init.c` reads it once:
the Next expands it into tiles 0..127, the 128K copies it to `font_ram`, where
`putcell` (`puttile_asm.asm` `FONT_RAM`, exported as `_font_ram`) reads code c at
`FONT_RAM + (c-32)*8`.
- **Credit and licence**: "Font based on Byteletter by DamienG", in the README's
  Credits. Free in games; its licence forbids redistributing it *as a font*, so
  never publish the glyphs as a font file (a `.ch8`, a TTF) -- the game's own
  sources are fine.
- **Legibility is the test, on both machines**: an 8-pixel glyph is half-width on
  the Next and square on the 128K. Byteletter's own Fraktur capitals, its `l`/`1`
  and `i`/`j` pairs and its hairline punctuation failed that test and were
  redrawn; preview a change on real screens (dumped over ZRCP, re-rendered).
- **The 128K's text is read through the font**: `zrcp.ps1`'s `Get-MsgLine`,
  `mame.lua`'s `msg` and the fuzzer's cursor check match screen cells against
  `_font_ram` (or the ROM's `0x3D00` for a build without it). A test that compares
  text against hard-coded ROM bytes is wrong now.
- `0x5D00-0x5FFF` was proven free by a save and restore through esxDOS leaving
  the copy intact; the 48K ROM's IM1 keeps to the system variables below
  `0x5CB6`, and the game never returns to BASIC or prints through RST 16. A new
  use of a ROM routine that touches the BASIC workspace would overwrite the font.

### The text dictionary (2026-11-21)
Every message reaches the screen through one resident function, `print_str`
(`platform.c`), so it can expand a token as it draws: the screen is the
destination, the rule that made the templates' LZ pay. `tools/txtpack.py`
stores the game's literals with their common words as single bytes.
- **The code**: bytes `0x80..0xFF` are tokens (id = byte & 0x7F), the font is
  32..126, so nothing is ambiguous. An entry may hold tokens itself
  (byte-pair merges), at most 3 deep -- that bounds the decoder's recursion
  (`tx_ch`), a few stack bytes. Entries are laid out by length (`txt_cnt[]`
  counts, `txt_dict[]` the bytes), so there is no offset table: 349 B in all.
- **Which literals pack -- the safety of the whole scheme**: only one written
  as a text argument of a sink (`SINKS` in `txtpack.py`: `print_str` arg 2,
  `msg`, `msg2`'s three, `msg_num` 0 and 2, `msg_more`, item.c's
  `print_upto`), directly or as an arm of a `?:` there, and not followed by
  `[` or `+`. Its value goes nowhere else, by construction. Tables (the
  catalogue's names, the looks, the prompt tables), key lists, file names and
  `sd_str` (the 128K status line draws a byte >= 128 as a UDG) stay as
  written: 555 literals pack, 320 (4.2 KB) do not. Those 320 are the next
  lever, and need their readers taught first -- `obj_desc` copies names, the
  `name + 10/8` skip in item.c, farlook's vowel test on `nm[0]`.
- **The dictionary is frozen** (`tools/txt_dict.json` → `src/txt_dict.h`): a
  new message packs with it as it is, so editing one module rebuilds one
  module. `python tools/txtpack.py train` retrains it from the text as it is
  now (every module then recompiles) and `report` says what that would win.
  The trainer charges a dictionary byte 3 bank bytes (`DICT_WEIGHT`), because
  it is resident and a literal is banked.
- **The build** packs each stale module into `src/txt/<target>/` (git-ignored,
  a folder per target so the two builds can run at once) and compiles that
  copy with `-Isrc`; a copy keeps every line where `src/` has it.
  `txtpack.py check` (CI) proves the header current, every literal
  round-tripping and the packed copy lexing to the same tokens on the same
  lines. The decoder itself was proven on the host (gcc, every packed literal
  and a clip mid-token) and on both machines (one message from every bank,
  the inventory, the 128K's help).
- `print_lim` is how `print_upto` clips: the column the **next** `print_str`
  stops short of, reset by every call. A clip has to stop inside a token,
  which is why it is the decoder's own and not a loop outside it.
- **The MSX finds an entry through an index** (`tx_index`, 2026-12-12):
  `tx_entry` steps over every entry before the one it wants, ~0.7 ms a
  token at 3.5 MHz -- 7 ms of a turn's status and message lines, 113 of
  the help screen's (openMSX). `tx_index` writes each entry's start and
  length into page 0 at boot (`MM_TX_PTR`/`MM_TX_LEN`, 384 B), which the
  Spectrums have no room for; theirs still walk. A retrained dictionary
  needs nothing: the index is built from `txt_dict.h` at every boot.

### Title & victory screens (Layer 2)
The **only** use of the Next's **Layer 2** framebuffer (256×192, 8bpp); everything
else is the tilemap. `title_screen()` shows the loading image; `victory_screen()`
shows the win image (both in `nexthack.c`), then the game switches back to the
tilemap.
- The images are **generated**: `tools/png2layer2.py` (Pillow) converts each
  source in its `IMAGES` table — `tools/title.png` → `titlegfx0/1/2.c` (framebuffer,
  row-major `y*256+x`, three 16 KB thirds) + `titlepal.c`, and `tools/victory.png`
  → `victorygfx0/1/2.c` + `victorypal.c`. `python tools/png2layer2.py [name]`
  regenerates one or all. It picks the path by source size: a **256×192** source
  (hand-edited final-res art) is packed **pixel-exact** (each pixel snapped to the
  nearest Next 9-bit RGB333 colour, palette = the distinct colours — no resampling);
  a larger render is resized to 256×192 and quantized (`MAXCOVERAGE`, so small
  saturated areas keep a slot). To edit the art, edit a 256×192 PNG in the Next
  palette and re-run the tool; the generated `.c` files **are** committed.
- The thirds are **const-banked** (title 16/17/18, victory 19/20/21) so the `.nex`
  loader writes them where Layer 2 reads them **in place — no runtime copy, zero
  resident cost** (banks outside the CPU window). The shared `show_layer2(pal,bank)`
  streams the palette (NextReg 0x43/0x40/0x44), points Layer 2 at the image's first
  bank (NextReg 0x12), turns the tilemap off (0x6B=0) + Layer 2 on (0x69 bit7);
  `hide_layer2()` reverses it (0x69=0, 0x6B=0xC0). Each palette **must** live in
  `PAGE_22_CODE` (bank 11) because the code that streams it runs from there.
- **The attract loop** (`title_screen`, both targets): the title plays the
  whole theme `TITLE_PLAYS` (2) times (`music_title_wait(plays)` returns 0 when
  it runs out), then `attract_demo()` (`attract.c`) shows about 15 s
  (`DEMO_FRAMES`) of consecutive levels of a random world -- magic-mapped, a
  random class with its kit on, the dog at heel, walking to `>` down
  monster_ai's own chase field flooded from the stairs, under a blinking DEMO
  line -- then the art returns. The 128K times the showing by FRAMES; the Next,
  which has no frame clock the code trusts, by a count of the frames it waited
  plus a per-step estimate calibrated under ZEsarUX. A key at either begins the
  game and seeds the world; the demo also reads the ROM's key latch (FLAGS
  bit 5), so a tap during a slow redraw is not lost. The
  demo draws with the real `build_level`/`fov_update`/`draw_map` on the real
  globals, which is safe only because the title is never reached with an
  unsaved run in RAM (boot, or after `S`); it never calls
  `try_move`/`monsters_turn`/`upkeep`, so no mask, pack or conduct moves, and it
  puts back `dlvl`, `max_dlvl`, `turns`, `hero_face` and `st_blind`. Since
  2026-09-27 `main()`'s fresh start is a whole `new_game(0)`, so a failed
  restore after `S` (or after the demo) can no longer begin a "new" game on
  the saved run's depth with its gold and kill masks; `hero_face` is the one
  value there that `new_game` does not set.
- **Two banking gotchas this exposed:** (a) a translation unit gets **one** const
  section, so each bank's array needs its **own `.c`** (hence three files); which
  bank that is comes from `banks.json`, not from a pragma in the file. (b) z88dk
  **predefines** `BANK_nn` sections already ORG'd at `0x__C000` (bank 16 = 0x20C000,
  i.e. `(page8k<<16)|0xC000`), so reference them from `constseg` but do **not**
  re-`ORG` them in `mmap.inc` (that errors "ORG redefined").

### Level generation, persistence & FOV (`level.c`)
- The map is a `char lvl[MAPH][MAPW]` grid (`'.'` floor, `#` corridor, `-`/`|` wall,
  `+` door, `<`/`>` stairs, `$`/`)`/`[`/`!`/`%`/`?`/`=`/`"` items, `' '` rock). Monsters are
  **not** in this buffer (they live in `monster.c` arrays and are drawn on top).
- **Persistence is deterministic**, not stored maps: `gen_level()` calls
  `rng_set(level_seed(dlvl))` so a given depth always regenerates identically. Player
  changes (gold taken, monsters killed, items picked up) are kept in tiny per-depth
  **bitmasks** and re-applied after regeneration -- and the pick-axe's tunnels as a
  list of cells (`dug_pool`, see Items), re-opened last. **Do not change the order/number of
  `rn2()` calls inside generation casually** — it changes every level and can desync
  the persistence bit indices.
- `build_level()` (in `nexthack_lvl.c`) orchestrates: `gen_level()` → the
  door list → the secrets (1.8) → spawn monsters → altar, fountain and
  furniture → apply gold/monster/item persistence → the dug cells → the passed
  doors → the floor stash. Gold/items are placed before monsters so spawning sees
  the same map each visit, and anything that decides by looking at the map must
  run before the persistence: until 2026-10-10 the altar and fountain came after
  it, so a pile taken from the room's centre made one appear on the next visit.
- **Special levels** (Phases 22-24, `levelgen.c`): certain depths are landmark
  levels, decided by **side hashes** (never `rn2`, so ordinary levels stay
  byte-identical and persistence stays in sync). `special_gen()` at the top of
  `gen_level` fully *replaces* a level — the **Big Room** (every 11th depth) is one
  giant lit chamber filling the playable area (`rcount=1`, room in `r_*[0]`), and a
  **hand-drawn template** (≈1/9 of depths ≥ 3) stamps a fixed map. The **treasure
  vault** (some depths ≥ 4, in the loot block, precedence over shops) instead
  *augments* a normal level: it packs a **leaf room** (one door, never a
  through-route, holds no stairs — so filling it never splits the map) with gold +
  items, `monster_ai.c` posts tough guards in it (the first few spawns, kept ≤
  `MAXMON`), and `item.c` resolves its loot at a deeper effective depth (`dlvl +
  VAULT_DEPTH_BONUS`) for richer gear. `level_vault_room()` / `in_vault_room()`
  expose it to the spawner and to `item.c`.
- **Secret doors and corridors** (1.8, `secret.c`): one door in eight
  (`door_hash` `(h & 7) == 2`, nexthack.c) and about one straight corridor
  square in 64 are hidden as wall or rock, on ordinary levels from Dlvl 2. One
  four-way flood from `<` per level marks a way to `>` (the Amulet's cell on
  50) and to the mine entrance on Dlvl 2, and nothing on that way hides -- so
  the stairs stay joined by construction. The user chose that over NetHack's
  rule, which can wall you in; the fuzzer's walk check and the attract demo
  rely on it. It costs the 128K ~80 ms a level entry (0.24-0.29 s became
  0.32-0.39 s, MAME, one seed); a flood per candidate had cost up to 0.75 s,
  and a C loop over all 1482 cells 70 ms, which `memchr` (CPIR) replaced. The
  flood itself cost 50 ms in C and 23 in the 128K's Z80 (`lw_run`, inline in
  `secret.c` so it stays in that module's bank; 5.6 ms of it is clearing the
  field). The Z80 is the Next's C `label_way` step for step and leaves the
  same labels byte for byte -- proved on 3000 generated maps under
  z88dk-ticks and on 60 real levels in MAME -- so **a change to the flood's
  rules must be made in both**. For its length the targets carry a 0 in
  `lvl[]` (a char no map holds), put back before `label_way` returns. A door
  is locked where `(h & 3) == 0`, so none is both and the locked doors'
  map-order index never shifts when one is found. The flood borrows
  `dist[]`/`bfsq[]`, which no reader trusts without reflooding; the 128K
  lays that scratch out its own way (the ring as byte planes at 0x7400 and
  0x7500, the labels at 0x7600). `s` finds one in five tries (luck 3 or 9); found ones ride the
  dug pool (below).
- **Passed doors** (2026-10-25, `levelgen.c`): a door the hero has walked
  through is drawn as an empty doorway (`CH_DOORWAY`, the floor tile) on every
  visit after, as NetHack's opened doors stop looking shut. Only the drawing
  changes: it stays opaque and a door to every rule, so **a door test is
  `IS_DOOR(c)` (`level.h`), never `c == '+'`** -- `'+'` alone only where a door
  can still be shut (locked, kicked, keyed, the wand of opening). The locked
  doors' map-order index counts both (`door_hash_locked`), or a passed door
  would shift every later locked door onto another's forced bit. Remembered as
  the gold is: `door_note` lists the doors in map order straight after
  `gen_level`, before `secrets_hide` walls any up, so a secret door keeps its
  index found or not; `door_passed[dlvl]` holds a bit per listed door
  (`DOOR_MAX` 16 -- every ordinary level measured has 14, a template 8-10; past
  it a door just stays shut); `door_pass` (from `try_move`) sets one, and
  `door_restore` reopens them after `dug_restore`, so a found secret door is a
  `+` again first. 143 B resident; saved last before the trailer
  (`SAVE_VER` 39), so a 38 save loads with every door shut.
- **Furniture** (1.8, `feature.c`/`throne.c`): a sink (`~`, one level in 7), a
  throne (`\`, one in 10 from Dlvl 5) and a grave (`` ` ``, likelier deeper),
  each on a fixed interior cell of a hashed room if it is plain floor outside a
  shop -- placed beside the altar and fountain, before the persistence, and not
  on special levels or in the mines. Those chars exist only in `lvl[][]`: every
  renderer draws `tile_for`'s tile. `floor_drop` accepts them, so an item can
  rest on one as on an altar -- and then hides it: the item's class is
  written over the cell, the terrain kept in its `och`. So "am I on an
  altar / a sink?" is asked of `item_hero_floor()` (`item.c`), never of
  `terrain()`: until 2026-11-10 a corpse fallen on the Astral altar refused
  the Amulet's offering. The offering, the sacrifice, the prayer, the drop's
  flash, a ring down the sink and, since 2.1.2, digging down ask it (it answers
  `.` for the level's own items, which lie on plain floor); sitting on a throne,
  quaffing from a sink and the altar's sense on stepping still read
  `lvl[][]`. **A cell under the hero is made plain floor by
  `item_floor_plain()`**, never by writing `lvl[][]`: with an item on it the
  floor goes into its `och`, where the write erased the item from the map and
  picking it up brought the grave back. What changes for good rides the dug pool:
  a vanished throne or sink and a dug-up grave are `DUG_FLOOR`, and a sink that
  gave up its ring a `DUG_MARK`. Two-part news uses `msg_more` (`platform.c`),
  NetHack's --More--; the 128K borrows the right end of row 1 for the prompt
  and repaints it from `VIEW_SHADOW`.
- **Shops are specialised** (1.8, `levelgen.c` `kind_of_shop`): NetHack's ten
  kinds by its odds, a side hash of world and depth (Minetown keeps a general
  store). A general store stocks exactly what it did; a specialist buys only
  its own classes (`shop_buys`), and walking in names it.
- **Templates** (Phase 24): hand-drawn 21×80 ASCII maps in `tools/templates/*.txt`
  (with a `;rooms:` metadata line) are packed by `tools/txt2template.py` into the
  generated `src/leveltmpl_data.h` — `const` grids + room rects, const-banked with
  the loader (`banks.json` says which bank; `load_template()` runs from that same
  one, so it reads the const in place). It stamps the grid into `lvl[][]`, finds
  `<`/`>`, and fills `r_*[]`/`rcount` from the metadata so FOV lights the chambers.
  To add or edit a template: edit a `.txt`, re-run the tool; the generated `.h` is
  committed. There are 6 templates (cavern/crypt/fortress/maze/temple/oracle).
  The Astral Plane's map (`tools/astral.txt`, 2.0) goes through the same tool
  into its own `src/astral_data.h`, kept out of `templates/` so the random
  pool -- and with it every existing world -- never sees it. The tool checks
  the plane's rules and refuses a map that breaks one: one arrival `@`, three
  altars one per third of the width, no stairs or doors, four rooms (the
  temples, then the field) and every room's centre taken (below).
- **The grids are LZ-packed** (`tools/lztmpl.py`): 8400 B of ASCII becomes 864 B,
  because `lz_expand()` unpacks each stream straight into `lvl[][]` — the 1680
  bytes `load_template` was going to write anyway, so the destination is free and
  the bank keeps the difference. `leveltmpl` costs 1459 B instead of 8801. That is
  the general rule for compressing anything here: **only where the thing it
  unpacks into already exists and the data is read once** (`python
  tools/bankpack.py compress` ranks the candidates, with the same caveat).
  The generator refuses to emit a stream that does not round-trip, and a 6th
  template now costs ~170 B rather than a bank. **`lz_expand` is resident**
  (`platform.c`, 1.8) so it reads its stream from whichever bank the caller runs
  in: the 128K's title and victory SCRs took up the same format then (unpacked
  straight onto the screen, which is their window), and that freed the 6.7 KB
  of BANK_4 the furniture needed. `tools/lztmpl.py`'s `expand()` is its model.
  **Any early-returning special level must rely on `gen_level` resetting
  `shop_room`/`vault_room` at the top** — `special_gen` skips the loot block, so
  without that reset a special level inherits the previous level's shop/vault.
- **Win condition**: the deepest level (`DLVL_AMULET`, currently 50) has no
  down-stairs — the Amulet of Yendor (`"`) sits on that cell instead. Picking it up
  sets `has_amulet` *and* `amu_taken`; climbing `<` on Dlvl 1 while carrying it
  leads to the **Astral Plane** (2.0, below), and offering it there on your own
  god's altar sets `won` (victory screen, then restart). The amulet is placed **without RNG** (on the
  would-be down-stairs cell), so it cannot desync the deterministic per-depth
  generation. **Two flags since 2.0**: `has_amulet` is "in the pack now" (the win,
  the prayer, the score) and `amu_taken` is "gone from Dlvl 50" (that floor stops
  growing one; the `CLIMB_POOL` spawn pool, the faster wanderers and the Wizard of
  Yendor). Before, one meant the other; a way for the Amulet to leave the pack
  must clear `has_amulet` only. **`gen_level` lays the prize whether it was taken
  or not** -- the Amulet, and the mines' luckstone, which lies the same way -- and
  `apply_item_persistence` takes it off once the spawns, the altar, the fountain
  and the furniture have read the map (2.1.2): with plain floor in its place the
  level came out another one, its kills charged to the wrong monsters.
  **Once taken there is exactly one Amulet**, in the
  pack or in the Wizard's hands (`wiz.amu`) -- never on a floor, where a stash
  could forget it: his death puts it straight back in the pack (with all 26
  letters taken it goes with him, and he rises holding it). The fuzzer checks
  that (`amulet`).
  **No way down may exist on `AT_BOTTOM` levels** (Dlvl 50, Mine:4 and the Astral
  Plane, `game.h`): no `>`, digging is refused, and a trap door hashes into a dart
  trap there (the plane has no traps at all). A trap door on Dlvl 50 used to drop the hero into internal level 51 =
  Mine:1, one climb from Dlvl 2 with the Amulet. **Level ids**: 1..50 the main
  shaft, 51..54 the mines (`IN_MINES`, bounded since 2.0), `DLVL_ASTRAL` 55 the
  Astral Plane -- past `MAXLVL`, so no per-level mask has a slot for it (every
  writer refuses `dlvl > MAXLVL`; keep that true of any new one), and it plays
  as Dlvl 50 (`eff_depth`). Never id 0: it means "free" in the fog, stash and
  dug pools. Any new way to change `dlvl` must land inside 1..55.
- **Traps** (`trap_type` in `nexthack.c`, `trap_spring` in `trap.c`): a side
  hash hides one in about 47 floor cells from Dlvl 2, never in a shop or on
  the plane, and its kind is `(h >> 6) % NTRAP` over the `TT_*` list
  (`nexthack.h`) -- **append-only**, since the order is part of every world.
  NTRAP went from 5 to 10 in 2026-12, which moved every trap cell's kind once
  (never a placement, never a save). Depth is kept by swapping kinds in
  `trap_type`, as the bottom's trap door becomes a dart: a level teleporter
  only from Dlvl 5 and never in the mines (an arrow there), fire only from
  Dlvl 25 (a dart above). `maybe_trap` marks the cell, disarms it for the
  visit and ends `_` travel before the effect runs. The level teleporter
  lands in 1..dlvl+3 of the main shaft (the bottom sends you up 1-3), on a
  random floor square with the dog, as NetHack's does -- and refuses a hero
  carrying the Amulet, as NetHack's `level_tele` does, or it would cut the
  climb short.
- **The Astral Plane** (2.0, `ascend.c`): a special level -- `special_kind`
  answers `SP_ASTRAL` for id 55 before anything else, so the furniture, the
  secrets and the loot all skip it. No stairs (`up_x`/`dn_x` both name the
  arrival), no traps (`trap_type`), no digging sideways either. Three temples
  stand along the top, an altar in each: on the plane `altar_align` (`level.c`)
  deals the gods by `x / 27`, in an order `world_seed` shuffles, and
  `altar_seen` tells the god only from a square beside it -- farlook asks that,
  so from afar every one is "An altar.", and it hides a priest's peace the
  same way (your god's is the plane's one peaceful): from afar all three
  read "A sleeping high priest." Until 2026-11-10 yours read "peaceful"
  through the temple's gap, twelve squares off. `astral_populate` takes over
  `spawn_level_monsters` there: a high priest above each altar (flat 45 HP,
  asleep until you come near, yours peaceful) and up to five from the Amulet's
  pool in the field only. Asleep, none of the three may move: until
  2026-11-12 the 128K's no-enemy path (`monsters_phase`) strolled every
  peaceful, asleep or not, so yours walked off his altar and named your
  god -- a peaceful's stroll asks `still_asleep` first, on both paths. No mask has a slot for 55, so `m_track` names
  nobody: a kill there, or an angered priest, is back after a save and
  restore. `d` the Amulet (`offer_amulet`): anywhere but an altar it stays in
  the pack; on an ordinary altar the god is far away; on the wrong altar of the
  plane the bolt leaves a quarter of your HP (never under 1), costs the turn
  and the Amulet stays; on your own the choir sings and `won` is set,
  turnless. `place_altar`/`place_fountain` still run there: they put theirs on
  a hashed room's centre when it is plain floor, and every centre of the plane
  is taken (the field's by its middle pillar), which `txt2template.py` checks.
- **FOV** remembers explored cells in an **LRU pool** (`fov_pool`: the `FOV_SLOTS`
  most recently visited levels' 1-bit-per-cell maps; entering a new level evicts and
  forgets the least-recently-used one) plus a recomputed-each-turn `vis_now` bitmap.
  Visibility = the hero's room (lit on entry)
  + radius 1 + line-of-sight rays down corridors (walls/rock/**doors are opaque**, so
  rooms are only revealed on entry). `draw_map` shows unseen=black, in-sight=full,
  seen-but-not-visible=dimmed.

### Save / restore (`save.c` + per-module `*_save`/`*_load`)
- **Model**: NetHack-style *save & quit*. `S` writes the whole game to
  `nexthack.sav` (a magic+version header, the player struct, then each module's
  state, then a 4-byte trailer: the count and 16-bit sum of every byte before it)
  and returns to the title; the boot path calls `load_game()`, which restores and
  then **deletes** the file (no save-scumming), else starts fresh.
- **Nothing is trusted until the whole file is.** `load_game` first reads the file
  through once (`save_check`) and compares length and sum with the trailer; only
  then does a second pass read into the live globals. A short or damaged file
  gets the same y/n as another version's (`save_refused`), and on `n` stays on the
  card. The second pass must read exactly the payload the first counted
  (`file_read` adds to `file_len`): short, the card misread this time; off
  either way, the bytes are not the layout their version says. Then the file
  is kept, the player asked as for a damaged one, and the title's
  `world_seed` and RNG put back -- `main`'s `new_game(0)` resets the rest of
  a half-loaded game. Until 2026-10-27 that pass ignored its counts and
  deleted the file. On the save side `file_write` latches a short write and `file_close` a
  failed flush (`file_bad`, `platform.c`); a failed save deletes its stump and
  reports, and the run in RAM plays on. There is no temp-file+rename: the load
  consumes the file, so at `S` time there is no older good save to protect.
- The **play RNG** is saved (`SAVE_VER` 30) and `build_level` sets it aside
  around the deterministic part (`gen_level` reseeds per depth; the spawns that
  follow draw from that stream). Before, every level entry and every restore left
  the play dice at the same per-level point.
- The *current* level is **not** saved: `build_level()` regenerates it
  deterministically from the restored `world_seed` + persistence bitmasks, exactly
  as a revisit does. Saved state = `world_seed`, the player globals, the inventory
  (`item.c`), and the per-depth `gold_taken`/`item_taken`/`mon_dead` masks plus the
  `fov_pool` LRU fog-of-war, the pick-axe's `dug_pool` and the genocide mask
  (`level.c`/`monster.c`), the passed doors (`door_passed`, 39), the
  engraving (`el_x`/`el_y`/`el_life`, 40), `amu_taken` (41) and the Wizard
  (`wiz`, 42: his state, HP, the Amulet if he holds it, and his timer -- never
  his slot, which every visit rebuilds).
- **A restore is a level change that must not act like one.** `load_resume`
  (`save.c`) runs what follows `load_game`: `build_level`, which wipes the
  engraving as any level change must, so the saved one is put back after it
  (#25: a burned Elbereth vanished on save and restore); then any monster the
  level spawned on the hero's square steps aside, by position only, so neither
  the generation nor `mon_dead` notices (#24: save on a lured-away monster's
  spawn square and it came back on top of you) -- to the nearest free square
  ring by ring, as far as it takes (the first fix looked two squares out and,
  with all 24 taken, left it on you); then the dog. Anything else
  `build_level` resets for a new visit and a save should keep belongs there.
- **Any save-format change bumps `SAVE_VER`, and an older save gets the
  incompatible-save prompt** (1.3.1): name it, ask, and leave it on `n`. The
  identification bitmap is `(NUMOBJ+7)/8` bytes, so appending catalogue types
  breaks the format every time `NUMOBJ` crosses a multiple of 8. A change that
  keeps the bytes but writes something an older binary cannot read -- a new
  `otyp` in the pack, which it would look up past its catalogue -- still bumps
  `SAVE_VER` and leaves `SAVE_VER_MIN` where it was: the older save loads, and
  the older binary sees another version and asks (36, the two-handed sword).
- File I/O lives in the **platform layer** (`file_*` in `platform.c`, wrapping
  esxDOS `esx_f_*`). It needs a mounted writable filesystem, which **`run-next.bat`**
  gives for free: ZEsarUX auto-mounts esxDOS onto the .nex's folder, so `S` saves to
  `nexthack.sav` there and the next boot restores it. (No SD image / `hdfmonkey`.)
- **The MSX saves through the disk ROM's BDOS** (2026-12-11, `platform_msx.c`):
  the FCB functions at `0xF37D`, page 0 back on the BIOS around each call. A
  file is gathered in page 2's RAM (`RAMAD2`, behind our banks) and goes out
  in one block write, comes in with one block read: 3.4 s to save on a
  floppy, where a sector at a time took 6.6. Two things the disassembled
  disk ROMs showed and the books do not: **a disk error never returns** to
  the caller under Disk BASIC (its `DISKVE` handler raises a BASIC error), so
  `dsk_ready` installs its own, which leaves the kernel as BASIC's does and
  makes the call fail; and **the disk ROM's motor and disk-change timers run
  on `H.TIMI`**, which our interrupt handler replaces, so `msx_isr` calls it
  for 255 frames after every call -- without that, a disk swapped after the
  boot was written with the first disk's FAT (proven in openMSX: the second
  disk's files vanished). Proven on DOS1 (Expert DD Plus) and MSX-DOS 2.2
  (NMS 8245 with its cartridge, 1.4 s to save): save, restore, a damaged
  file's prompt and a swap; a write-protected disk, an empty drive and a
  machine with no drive each give "Save failed (disk writable?)" and the
  game goes on. **Nextor 2.0.1 cannot do it; 3.0.1 can** (openMSX, Sunrise
  IDE, 2026-12-12). In MSX-DOS 1 mode -- always on a 64 KB MSX1, and on an
  MSX2 too when a cartridge starts from `H.STKE` -- 2.0.1's kernel reads
  and writes the FAT and the directory, but hands every file-data sector to
  the driver with DOS1's `DSKIO` registers untranslated (drive 0 as the
  device, the media byte F0h as the LUN). A save there says "Save failed"
  and leaves a 0-byte file, which the next boot offers to delete (the
  damaged-file prompt), as it does a good save carried onto the card. Not
  ours: Disk BASIC's own `BSAVE` writes a 0-byte file there too, and
  smaller pieces change nothing. The same build and the same steps on
  3.0.1 save and restore on the Expert GPC-1 and the NMS 8245 (0.4 s to
  save on the IDE), and `BSAVE` writes its 4148 B; no issue or release note
  says which version between them fixed it. In that mode Nextor maps only
  FAT12 partitions, 3.0.1 too: a FAT16 one is skipped and the first FAT12
  one is A:, so a card needs one (up to 32 MB) to save on. Watch HIMEM
  there: 2.0.1 with its IDE beside the NMS 8245's floppy put it at
  `0xD23C`, 3.1 KB under the `0xDE77` that `build-msx.ps1`'s RAM guard
  assumes -- the stack still had ~320 B past its 512 B reserve. 3.0.1 put
  it at `0xD7D8` there and `0xE40C` on the Expert.
- Memory budget: the cheap per-level masks scale to every level (`MAXLVL` = 54,
  the 50 floors plus the four mine levels, ~5 bytes/level), but the fog-of-war does **not** — it is a fixed
  `FOV_SLOTS`-entry LRU pool, so RAM is independent of dungeon depth. esxDOS itself
  adds ~1.5 KB of BSS (sector buffers), so `FOV_SLOTS` (12) is kept below the RAM
  max (~18) to reserve headroom for future features.

### Items (`item.c`)
- The inventory is an `obj_t[]` (an `otyp` into the `objtypes[]` catalogue, an
  `ench` enchantment, an `ero` erosion level, a `worn` flag, the BUC bits and,
  since 1.9, a `qty`) — up to `MAXINV` (26, one per menu letter a..z), drawn in
  two columns on the inventory screen.
- **Stacks** (1.9, `stacks_with` in `item.c`): potions, scrolls, food (a
  corpse only with the same monster's) and daggers merge when otyp, ench, ero
  and the whole BUC byte match -- a blessed potion you know is blessed stays
  apart from one you have not looked at -- up to `STACK_MAX` (99). `inv_add`
  merges before it checks for a free letter, so a full pack still takes a
  potion it holds; `floor_drop` merges too, so daggers thrown one way pile up.
  Using one (`item_use_one`: quaff, eat, read, throw, offer) shrinks the stack;
  `d`, a sale (`qty` x half price) and a nymph take the whole entry. **Every
  `obj_t` built anywhere must set `qty`** -- an uninitialised stack local is a
  garbage count -- and the floor still resolves one object per cell. `obj_t`
  is 6 bytes now, and `tools/bankmap.py` counts it out of `item_int.h`: the
  128K's `inv[]` ends 4 B under `dist[]`, so its next byte moves `inv[]`.
- The floor only stores an item's **class char** (`)` `[` `!` `%` `?` `=`), so
  generation/persistence stays untouched. The *specific* object (which weapon,
  what enchantment) is resolved when the cell is looked at or picked up,
  deterministically from `(dlvl, x, y, world_seed)` via a side hash that does
  **not** touch the RNG stream — so a floor item is always the same thing and
  stays in sync with the deterministic generation. Better/enchanted items appear
  deeper (`mindep` per catalogue entry).
- **Generation is weighted** (`prob` per catalogue entry; `resolve_otyp` draws in
  proportion within the class). A class whose types all weigh 1 resolves exactly
  as `h % n` — weapons and armour stay that way, so the combat ladder is
  untouched by new types elsewhere. **When you add a type, choose its weight so
  the existing ones keep their share, and measure it** with `tools/balance.py`:
  the healing potions weigh 3 against 2 because equal weights cut their share
  from a third to a quarter, which alone halved the Valkyrie's wins. A type
  stronger than everything it joins needs the measuring most: full healing
  (1.6) refills the whole bar, and at one potion in 19 from Dlvl 10 it took
  the Valkyrie's modelled wins with the dog from 25% to 94%. So the older
  potions' weights were tripled (9 and 6, every ratio kept) to give it weight
  1 from Dlvl 15 -- one in 55 there, 25% -> 49%. A rarer thing needs the
  others multiplied, never a weight below 1. Quote a modelled win rate as the
  mean of several seeds (`run_batch(..., seed=)`): one seed of 600 lives
  wanders +-4 points, and a catalogue change reshuffles every draw.
- **The weapon ladder** (1.6) climbs in TWO-HANDED weapons (`slot` =
  `SL_TWOHAND`): the two-handed sword (6, Dlvl 16, appended after 1.6.2), the
  battle-axe (6, Dlvl 20) and the mattock (7, Dlvl 28);
  one-handed blades stop at 5 as NetHack's do (the silver saber, 5 from Dlvl
  24, doubles on V and i via `AF_SILVER`). A two-hander and a shield exclude
  each other -- `w` passes the two-hander over while a shield is worn, `W`
  the shield while one is wielded, and `blocked` turns the refusal into a
  reason. Measured: a one-handed 6 from Dlvl 14 alone took the Valkyrie with
  the dog from 53% to ~85%. Trading the shield costs little once `ARMOR_CAP`
  is reached, so `balance.py runs --twohand` (the player takes the shield off) is
  the number to watch: in the corrected model ~84% against ~59% for the game's
  own choosing. Adding the sword moved neither by more than the noise; a 7
  from Dlvl 24 instead would have put the trader at 88%.
- **Four classes wear per-game looks** (`!` `?` `=` `/`): a Fisher-Yates shuffle
  seeded off `world_seed` with its OWN xorshift (never `rn2`, which would shift
  the game's stream every time an item is named). The pools hold only the word
  ("ruby"; `obj_desc` adds the noun), must stay at least as long as their class
  and at most `SHUF_MAX`, and the per-class ordinal is counted, not hand-kept.
  A type is learned by use, by watching it work (a wand that hit something, a
  ring that acted — `ring_noticed`), or by a scroll of identify.
- `w`/`W` equip the **best** carried weapon/armour (highest
  `prop + ench - ero`). `w` takes a weapon you know is cursed only when there is
  no other, and `W` passes over a slot whose piece is welded on (2.1.2): it used
  to insist on that slot's best and leave the helm and boots in the pack for
  ever. `P` **asks** which ring or amulet — choosing for the
  player would reveal an unknown ring's worth. The combat globals (`weapon_dmg`,
  `armor_def`, `ac`) are recomputed by `recompute_gear()` from the worn items;
  only the ring of protection adds to them. The other rings are pure effects,
  read through the resident `ring_fx` (`RF_*` bits, whose order IS the order of
  `O_RSLOWDIG..O_RTPORT`), recomputed with the worn set and never saved.
- **Artifacts** (1.6) are unique and never generated (`mindep` 255): Excalibur
  from the fountain, and five sacrifice gifts (`art_gift` in `item.c`: a pleased
  god on your own altar, from XL 3 with luck >= 0, one in 4, then 12, 20 --
  always one of your alignment or unaligned). `art_given` (resident, saved)
  names those this game holds; any new way to make one must set its bit. The
  wielded one's powers are `art_fx` (`AF_*`), recomputed like `ring_fx` and read
  by `monster_ai.c`: double damage to its quarry, Stormbringer's drain, drain
  resistance, Trollsbane stopping troll regeneration, Sting's glow. `w` ranks
  any artifact above every ordinary weapon -- it chooses for the player, and a
  bare number would let a +2 long sword shadow the god's gift for good. Acid
  never erodes one (`corrode_worn`).
- **Rules other code must keep asking** (1.6): poison resistance is
  `poison_res()` (the flesh's intrinsic OR the worn amulet versus poison) --
  a new poison source must ask it, not `INTR_POISON_RES` alone. Teleportitis
  is the ring's `RF_TPORT` OR the fey-flesh `INTR_TPORT`. No monster strikes
  a hero on a live Elbereth or on a scroll of scare monster lying underfoot:
  both chase paths read `ward`, worked out once per `monsters_turn`. That
  scroll's `ench` is its "picked up before" mark (dust on the next pickup).
  Stealth is `stealthy()` (`game.h`): the ring's `RF_STEALTH` OR the Rogue's
  birth `INTR_STEALTH` -- test the macro, never the ring bit alone.
  Elbereth (1.8): `E` writes with a finger or a wand (`do_engrave`), a wand's
  mark naming it; fire burns it for the visit (`EL_BURNED`, which `upkeep`
  never ticks), so a melee blow struck from any engraving rubs it out
  (`try_move`), as in NetHack 3.6 -- any new way to attack from the
  engraved square should do the same.
  Attributes have peaks (1.8, `at_peak[]`, saved, NetHack's AMAX): the class
  sets them, a gain past one carries it up (`at_gain`, `item_use.c`), and the
  cursed throne's drain lowers the attribute but never its peak -- which is
  what a potion of restore ability puts back. A new way to raise an
  attribute goes through `at_gain`; a new drain leaves the peak alone.
- **The 1.9 classes** (`classes.c`, appended so no saved `pclass` shifts): the
  Samurai is born Fast (`classes[].intr`), the Barbarian poison-resistant
  with a two-handed sword, the Healer carries the healing book, a wand of
  sleep and 200 gold, and the Priest sees every object's B/U/C -- `obj_desc`
  prints it for him whatever the known bit says, and `inv_add` sets the bit
  on what he takes, because the welds and the stack merging read it.
- **The 2026-12 classes**, appended the same way (`SAVE_VER` 43, the bytes
  42's: a 2.0 binary would read `class_name()` past its table): the
  Archeologist is born Fast and stealthy (`classes[].intr` holds both bits)
  with a pick-axe, a dagger and leather; the Caveman, a mace (NetHack's
  club) and leather, turns Fast at experience level 7 in `gain_xp`
  (`monster_ai.c`) -- its welcome held by a `--More--` -- as NetHack's
  `adjabil` makes him. There is no level drain, so nothing takes it back
  but a quantum mechanic. The picker lists ten classes one to a row.
- **Class signatures** (1.6, `PC_*` in `game.h` name the `classes[]` rows): the
  Wizard regains Pw every 8 turns (`upkeep`) and force bolt is d(2,12); the
  Rogue is born stealthy and backstabs a sleeper for `rn2(xlvl)+1+xlvl/4` more
  (`hit_monster`); the Tourist's kit holds the **expensive camera**, a `(` with
  charges in `ench` like a wand's (charging reloads it, `obj_desc` prints
  them). Its flash sets `m_blind[]` 5..14: a blind monster ambles, cannot
  dodge, never breathes, and is out of the flood. `m_blind` is not saved and
  NOT cleared by `m_alive = 0`: `spawn_level_monsters` zeroes the array and
  the summon and wanderer sites zero their slot -- a new spawn site must too,
  or the newcomer inherits a dead monster's blindness.
- **Tools** (`(`, 1.6) are applied with `a` (`do_apply`, `item_use.c`): the
  skeleton key (70 + Dex in 100 per try, `door_unlock`), the pick-axe, the
  magic whistle, the blindfold and the unicorn horn; a slain dwarf leaves a
  pick-axe one time in three. Two of them borrow machinery instead of adding
  it. Digging is the rest loop's occupation: `resting == 2`, with `dig_left`
  turns of work on `dig_x/dig_y` in `rest_step`, so a monster in view stops it
  as it stops a rest and `mainentry.c` (resident) did not grow. A stop costs
  no work, and `a` at the same spot carries on ("You continue digging").
  The blindfold makes `upkeep` keep
  `st_blind` topped up while `blindfolded` is set, so every blind test in the
  game works unchanged; taking it off clears blindness only when no potion
  added to it (`st_blind <= 2`).
- **The pick-axe digs where it is pointed** (`apply_pick`): `>` down (five
  turns, the wand of digging's hole), a direction through rock or a wall
  (three). Refused, at no cost: a door, a shop's walls (`shop_in_room` covers
  the rect's walls), the map's outer ring (the generator never digs it, and
  nothing should) and Dlvl 50. Every dug cell becomes `#`, a wall's breach
  too -- never `.`, where `trap_type`'s position hash would hide a trap in one
  in 47 of them. **A level remembers its tunnels by cell**, unlike every other
  persistence here: `dug_pool` (`levelfov.c`) is a count and 3-byte records
  (level, `y*MAPW+x`) in Bank 5's free tail, re-opened by `dug_restore` at the
  end of `build_level` -- after gen, spawns, persistence, altar and fountain,
  so all of those see the level as it was born, and before `floor_restore`,
  because a stash may lie in a tunnel. Full (`DUG_MAX` 128), it forgets the
  oldest record of another floor; if every record is this floor's, the new
  hole opens but is not remembered. `fov_reset` empties it (new game, the
  attract demo), and it rides the level block of the save. **A dried fountain
  is the same kind of record** (`DUG_FLOOR`, 2026-10-10): `place_fountain`
  puts the `{` back on every visit, so until then a fountain that "dried up"
  was full again on the next one -- endless gold and healing. Its record
  reopens the cell as `.`, and the mark is bit 7 of the record's *level* byte,
  not of the cell index, so an older binary loading the save skips the record
  instead of writing 32 KB past `lvl[]`; the format and `SAVE_VER` are
  unchanged. Anything else the hero changes for good on a regenerated level
  belongs in this pool too -- and 1.8 put two more kinds there the same way,
  in bit 6 of the level byte (levels end at 54): `DUG_DOOR`, a found secret
  door reopened as `+`, and `DUG_MARK` (bits 6+7), which writes nothing and is
  found by `dug_marked`. A 1.7 binary masks only bit 7, so it reads both as a
  level above 54 and skips them.
- **A new floor class char must be taught to six places**, and nothing checks
  the list: `tile_for` (`level.c`), `do_pickup`'s accepted classes and
  `resolve_floor`'s BUC rule (`item.c`), `describe` and `lookable`
  (`nexthack.c`), the farlook switch (`farlook.c`), plus generation (`levelgen.c`'s loot blocks
  and `SHOPCLS`). Missing the pickup list makes the item visible, describable
  and impossible to take.
- `q`/`e`/`r`/`P`/`T` use `select_item()`: silent when exactly one entry
  matches, a letter menu for two or more -- of one type too (#19: two wands of
  striking, one empty, or a second ring like the first, were unreachable when
  the menu waited for two *different* types) -- and derives its
  prompt from the class (pseudo-classes: `'P'` rings + wearable amulets not
  already on, `'C'`
  wands for charging, `'T'` whatever is worn or wielded). These, and since 2.1.2
  `,` `w` `W`, set `acted`/`turns` themselves, so a cancel or a
  no-op costs no turn -- `main()` charges nobody. **A choice made, the list is
  taken off the screen there and then** (`menu_done`; `do_cast` does the same):
  what the verb asks next, a direction or a spot, is asked over the map.
- **Every teleport of the hero goes through `hero_teleport()`** (`nexthack.c`):
  the scroll, the trap, the spell and teleportitis. It is where teleport control
  asks; assigning `hero_x/y` from `level_random_floor` anywhere else would
  silently bypass the ring. `level_random_floor` only returns a square `tele_ok`
  accepts -- ground, no door, nobody there -- because a room rect is FOV metadata,
  not a promise: the cavern/crypt/temple rects hold rock and walls, and the mines
  scatter pillars. Twelve refused rolls fall back to a map sweep. Asking, it
  draws the map first (2.1.2): a teleport comes in the middle of a turn, with
  the last step, or the new floor, not on the screen yet.
- **Items the hero owned never just vanish.** `floor_drop` says no to a taken
  cell or a full floor (`MAXFLOOR` 8); for a thrown weapon or a nymph's loot use
  `floor_place` (`item_floor_place` from `item_use.c`), which tries the
  neighbours and evicts the oldest corpse before failing -- and callers keep the
  object until it is down. Corpses and death loot stay on plain `floor_drop`.
- **A cursed piece the hero has on stays on.** Every way an item comes off or
  leaves the pack is a way out of a curse: `T` (take off, 1.9) and `d` (drop
  and sell) ask `cursed_on()` in `item.c`, and `t` checks the weld itself in
  `item_use.c`. A new verb that parts with an item must ask too. From BUC's
  arrival until the 1.4 bug hunt, `d` did not, and every curse was a formality.
  `P` fills a free place only -- two ring hands, one neck -- so a swap is `T`
  then `P`, and the cursed one cannot be the one that makes way.
- **Any 128K list goes through `list_row()`.** The ULA has 23 rows under a
  header and the pack holds 26: the inventory and drop lists used to stop at
  the 23rd item, and an item menu with no stop drew below row 23, into the
  printer buffer and the system variables. `list_row` pages with `--More--`.
  The Next's one-per-row menus run past the status bar into rows 24-31, which
  nothing repaints, so they end with `menu_tail_clear()`.

### Monster AI (`monster.c`)
- Monster types are a table (`montypes[]`: char, hp, damage, xp, min depth, tile,
  `corr`, `atk`, `spd`, `freq`, `maxdep`, name); `spawn_level_monsters()` draws from the depth-appropriate pool.
  HP/damage scale with depth. A `corr` (corrosive) monster — the acid blob — calls
  `corrode_worn()` (in `item.c`) to rust the hero's armour when it bites and the
  wielded weapon when struck; erosion raises `obj_t.ero`, capped at 3.
- **Speed** (1.9): `MonType.spd`, banked per slot in `m_mv[]` each turn
  (`monsters_turn`, `monster_ai.c`): a monster acts once per `NORMAL_SPEED`
  (12) it can pay, so the old body is now `monsters_phase()`, run at most
  twice for the slots in `act` -- **every per-monster loop in it must test
  `ACTS(i)`, on both target paths**, or a monster acts on points it does not
  have. A Fast hero (`INTR_FAST`, from a wand of speed monster zapped at
  yourself with `.`) denies them the points one turn in four; the wand at a
  monster sets its `m_haste` bit (+6), cleared with `m_blind` at every spawn
  site. NetHack's own speeds made the game far easier (balance.py: Valkyrie
  96%, Tourist 79%), mostly through the pet `'d'` at 16 and the slow dragon,
  so the table keeps the flavour at half the spread -- the reasoning and the
  numbers are in the comment above `montypes[]`. `balance.py`'s `fight`
  banks points the same way for the monster and the dog.
- **Weights and windows** (1.9): `pick_mon` draws a depth's eligible types in
  proportion to `MonType.freq`, and a type spawns only from `mindepth` to
  `maxdep` (255 = for ever) -- still one `rn2`, and `balance.py`'s `pool()`
  repeats each type `freq` times so the model draws exactly what the game
  does. The old roster weighs 2 with no limit; the ten 1.9 types (unicorn,
  rothe, quantum mechanic, rust monster, ogre, giant spider, umber hulk,
  black pudding, hill giant, lich) weigh 1 and spawn for ten levels from
  their first. **Add a monster that way, and measure it**: every bite grows
  by `eff_depth()/4`, so a sturdy type that stays eligible for ever
  lengthens every deeper fight -- added plainly the ten took the Valkyrie to
  4% and the Tourist to 0, even when each was tuned to cost no more than its
  strongest peer at its own depth (`balance.py duel`). The fuzzer checks the
  windows (`mon-window`, the level's own spawns only: summons and wanderers
  are not tracked). New attacks: `ATK_TELE` (the mechanic: `hero_teleport`,
  so teleport control asks, and `ward` is recomputed for the new square) and
  `ATK_CONF` (the hulk). The touch moves you in the middle of a pass, so the
  Next's `monsters_phase` refloods for the monsters still to act when the hero
  is not where the field was flooded from: they went on stepping toward the
  empty square (proven in ZEsarUX: a rat stepped away from where you had
  landed), and the dog could step onto you. Any new way a monster moves the
  hero is caught by the same test. The 128K's `blocked` loop floods after the
  pass, from where you are by then, but a boxed-in monster may find you beside
  it: every enemy's turn there begins with `strikes()` (2.1.2), for
  `step_to_hero` minds monsters and not the hero, and put it on your square.
  **A bite that costs you turns must not land again while it lasts**: the
  homunculus's `ATK_SLEEP` added 3-6 turns one bite in three against the one
  that passes, and held a hero under for 132 turns, so it skips a sleeper
  (2.1.2; the fuzzer's `stall` found it, and it is how the next one will show).
  A kill's tool is
  `kill_tool(x, y, mch)` (`item_use.c`): the dwarf's pick-axe, one in three,
  and the unicorn's horn. Corpses: the spider poisons, the pudding burns, the
  mechanic toggles `INTR_FAST`. **Tile space is nearly gone**: since the
  Wizard of Yendor (2.0) the Next's tile defs end 32 B under `inv[]` (one
  tile), the 128K's UDGs 16 B under the mirrored annex (two) -- the next
  monsters need room made first.
- **Genocide** is a resident 8-byte mask by monster char (`mon_geno`, saved with
  the kill masks), and it has two filters in `monster_spawn.c` -- NOT inside the
  resident `pick_mon`, where three expansions of the mask test cost the Next
  150 B of a resident half that had 285. A **transient** spawn (wanderer) goes
  through `pick_living()`, which re-rolls a genocided draw. The **level's own**
  spawns must not: they draw exactly as with no genocide, and
  `strike_genocided()` then empties the genocided slots. A re-roll shifts the
  stream, so through 1.8.0 a revisited level grew other monsters in other places
  and an old `mon_dead` bit struck the wrong one off (#15). A new spawn site
  takes the filter that matches what it is.
- **The Wizard of Yendor** (2.0, `wizard.c`) comes 50-150 turns after the
  Amulet leaves Dlvl 50, and from then on he lives in `wiz` (`wizard.h`,
  saved), not in a slot: a level's slots are rebuilt on every visit, so
  `wiz_tick` (`upkeep`, once a turn) puts him back beside you wherever you
  are, with the HP he had -- he mends a point a turn. With no free square
  beside you (`summon_near` refuses doors and shops, and needs a slot) he
  tries again the next turn; on a level whose ten slots are all alive he
  waits until one dies. He is announced only once he stands there: his
  first draft said "appears!" and placed nobody. His `montypes[]` row
  (`'Y'`, `mindepth` 255: never in a pool) gives his HP and bite. He ignores
  Elbereth and the scroll of scare monster (both `ward` tests skip
  `WIZ_CH`), steps out of nowhere to your side when more than four squares
  off, summons now and then, and one landed blow in `WIZ_STEAL` takes the
  Amulet (`ATK_AMU`, `wiz_steal`): he carries it to the up stairs, the way
  you must go, and dozes there until the fight comes to him -- you beside
  him, or anything that hurts him (a bolt, a dagger, the dog). Then he is
  up for good: no flight and no summons while he holds it, but he still
  steps to your side, and fights to the death as `balance.py` has him do.
  Until 2026-11-10 the doze was put back every turn you stood off, so a
  wand or the dog killed him at no risk; `roused` (`wizard.c`, unsaved,
  cleared by `to_stairs`) is what keeps him up now. Under `WIZ_FLEE`
  HP he vanishes for 1000-2000 turns; killed (`drop_held` calls `wiz_died`,
  which gives the Amulet back) he rises 1500-2500 turns later and says so.
  Genocide refuses him as it refuses the shopkeeper. The numbers are
  `wizard.c`'s `#define`s, which `balance.py` reads: a thief more than a
  killer, by the user's choice (below). His code is resident on the 128K,
  whose banks were all within a few hundred bytes of full, and banked on the
  Next, whose resident half is the tight one.
- Pathfinding is a **per-turn BFS "Dijkstra map"** from the hero (`compute_dist_map`)
  over walkable cells; each monster steps to the lowest-distance neighbour. One search
  serves all monsters. The frontier queue `bfsq` is a **ring** of 256 (`BFSQ_SIZE`,
  uint8_t slot) -- a flood only ever holds about two distance layers, at most 67
  cells on any shipped map, where the old linear 696-entry queue counted every cell
  ever enqueued and stopped: 101-578 walkable cells of the maze, the cavern and the
  Big Room never got a distance. The flood takes a mask of the monsters that will
  READ it this turn (`who`), marks their cells `TARGET` and **stops when the last is
  labelled** -- every closer layer is complete by then, so the moves are exactly a
  whole-map field's; no reader, no flood. The eight neighbours are unrolled
  (`FLOOD_TRY`) -- the dx/dy loops kept their ints in IX memory. Measured on the
  128K Big Room, a wall-boxed chaser 10 squares off: 0.9 s of flood before,
  ~0.25 s after (FRAMES-timed under ZEsarUX); 20 squares off, 0.5 s where the old
  flood never reached it at all. On the 128K the loop itself is hand-written Z80
  (`flood_run`, inline asm in `monster_ai.c` so it stays in that module's bank) and
  stops at `MAXDIST` (`fl_max`; none when the dog alone reads it); it mirrors
  `FLOOD_TRY` test for test, so **a change to the flood's rules must be made in
  both**.
- **The 128K's dog follows its nose, then the field** (`pet_heel_greedy`,
  `pet_route`). With no enemy near it heels by line of sight and floods only when a
  wall boxes it, and from then on it keeps to the field until it is back at heel
  by the path (2026-10-25). Handed back to its nose after every routed step, the
  two fought and the dog was lost for good: a user's Samurai left a room by one
  door, and the dog ran along the inside wall, left by the other door and parked
  against the wall nearest the hero, 54 steps round and past `MAXDIST`. Proven in
  ZEsarUX on both halves -- a walk out of a room that left the old dog bouncing
  between two cells 21 steps back, and a dog 39 steps off that never moved -- and
  timed in z88dk-ticks: a flood to a dog past `MAXDIST` costs 35-47 ms a turn
  while it catches up, where the old one cost 23 ms every turn, for good. The
  Next never had the bug: its dog reads the whole field every turn. A flood
  the dog **shares** with a wall-boxed enemy has the chase's horizon, so a dog
  it leaves unlabelled gets a second flood of its own (2026-10-27): until
  then a dog more than `MAXDIST` back stood still for as long as any boxed
  enemy within `MON_WAKE` stayed boxed -- for good if that enemy was past
  `MAXDIST` too, which a teleport makes easy (ZEsarUX: 119 steps back, six
  turns without moving).
- **Kill persistence names spawn identities, not slot numbers.** `m_track` (bit i:
  slot i holds the monster the level spawned there) gates every `mon_dead` write:
  keeper, pet and followers are appended above the spawns, and a wanderer or summon
  that moves into a dead slot clears its bit. A new spawn or kill site must keep it.
  A stair follower that was one of its level's own spawns is struck off there
  (`mon_dead`) once it is placed beside you (`place_follower`, after 1.8.0):
  its home regenerates it, so a follower killed abroad used to be back on the
  next visit, its XP to be had again (#13). The Amulet's high priest never
  follows.

### Turn loop & input (`nexthack.c main`)
- Loop: read key (`getkey_rpt`) → act → if the action took a turn, `upkeep()`
  (hunger/regen) then `monsters_turn()` → recompute FOV → redraw → handle death.
- Held keys pace via **typematic repeat** in `getkey_rpt` (`platform.c`): a tap is
  exactly one step, a hold repeats after a first beat then a steady one. Do NOT try
  to throttle with `in_pause` — it returns immediately while any key is down. The
  128K times by the FRAMES sysvar, and counts each beat from the moment the last
  step was **handed out** (`given`), so the turn's own work spends the beat instead
  of adding to it: a held key steps every max(turn, beat) -- 220 ms, then 100 ms.
  Counted from the redraw's end (through 1.6.0), the 128K walked at turn + beat,
  140-180 ms a step against the Next's ~107 (MAME). The bare `.nex` runs
  with interrupts off (FRAMES dead), so there the bounded poll loop itself is the
  ~20 ms clock (`RPT_GUARD`) and the beat still follows the turn.
- Movement: cursor keys **and** vi-keys (`hjkl`+`yubn`). Commands are NetHack-style
  single letters (`,` `i` `w` `W` `P` `T` `q` `e` `r` `S`, `>`/`<`/Enter for stairs). Uppercase
  is **not** folded to lowercase (so `w` wield vs `W` wear are distinct).
- **Occupations** run through `rest_step` (`nexthack.c`), which `main()` calls
  each iteration while `resting` is set: 1 `R` rest, 2 digging (`dig_left`), 3
  `_` travel (`travel.c`, 2026-12). Each is stopped by a key, by hunger and by
  a hostile coming into view, in that one place; travel then takes its turn as
  a `try_move`, so every rule of a step is the walk's own, and `main()` redraws
  on each of its turns where a rest or a dig draws only at the end. Its way is
  the chase field flooded from the goal with the hero as the one reader
  (`WHO_HERO`, bit 15 of `compute_dist_map`'s `who`, past every slot; no
  `MAXDIST` horizon on the 128K) -- the true map's, so it may lead through a
  corridor not yet seen; the goal must have been. It never steps onto a found
  trap or into a monster it would strike, and a blow, confusion, sleep or a
  step that lands elsewhere ends it. The 128K's dog refloods before it reads
  the field, so travel's flood never misleads it. **A blow ends a rest or a dig
  too** (2.1.2): a blind hero sees nobody coming, and rested until he was dead.
  `rest_step` keeps the HP its last turn left (`rest_hp`) and marks in `resting`,
  with a bit of its own (`RESTED`, 4), that there was one -- so test 1 and 2
  through `resting & 3`. The point a turn that poison takes is no blow, and a
  rest goes on through it; but neither starts under a poison that would outlast
  his HP, as neither does at Weak.
- **A message must fit 32 columns** on the 128K and the MSX, whose row 0 has no
  more: `print_str` clips the rest. The longest monster names are 16 ("quantum
  mechanic", "Wizard of Yendor"), and every message with one was cut to fit it
  in 2.1.2, a last stop apart. An object's name can pass the row by itself
  ("blessed corroded +3 dragon scale"), so the verb before it is short, and a
  scroll's look goes without "labeled" there.

### Sound (`sfx.c`)
- Beeper effects via z88dk's `bit_beepfx`. The effects are cycle-timed for 3.5 MHz, so
  `sfx_*` drops the CPU to 3.5 MHz for the effect and restores 28 MHz after.
- **The MSX plays the same `BEEPFX_*` tables on its key click** (bit 7 of
  port 0xAA, 2026-12-10), but through its own copy of the player in
  `sfx.c`, not the library's. z88dk's MSX build toggles mask 158 (0x9E)
  where its `games.inc` comment says "bit 7 and 5": that is bits 7, 4, 3, 2
  and 1, and bit 4 is the cassette motor relay, which would chatter at the
  effect's pitch on a real machine. Its noise also reads the first 8 KB of
  memory, which on the MSX is our page-0 RAM, so ours reads the resident
  code at 0x4000-0x5FFF, as the Spectrum's reads its ROM. And the MSX puts
  a wait state on every M1 cycle: a tone pass is 92 T at 3.58 MHz where the
  Spectrum's is 79 at 3.5, which would play two semitones flat and 14%
  long. `play` copies the effect into `MM_BFX` (page 0, 128 B) with every
  frequency x73/64 and every pass count x7/8 (`bfx_fit`), then plays it
  with interrupts off. Measured in openMSX on the Expert: 25.70 us a tone
  pass (92 T exactly), pitch within 0.3% of the Spectrum's nominal and
  lengths within 2.5%; only bit 7 moves, and the click ends at rest.

## Memory budget — the constraint to respect (CODE-BANKED architecture)
The game **broke the 64 KB ceiling by code-banking**. Layout:
- **Resident** (`0x8000-0xBFF0`, one 16 KB bank): hot code + **all** data/BSS + the
  512 B stack (`REGISTER_SP=0xBFF0`). This is the tight half.
- **Banked** (`0xC000-0xFFFF`, `CLIB_BANKING_SEGMENT=3`): cold code in six pages on
  the Next — `PAGE_20/22/26/28/30/44_CODE` (banks 10/11/13/14/15/22; 22 opened in
  1.8, the first past the Layer 2 images) — and six on the 128K
  (`BANK_0/1/3/4/6/7`), mapped in on demand by the z88dk `__banked` trampoline. They
  are **not** interchangeable free space: `banks.json` says which module goes where,
  and some are full while others are half empty. **Ask `bankmap.py`, never guess.**
- **Bank 5** (`0x4000-0x7FFF`, always mapped; every address below is in `src/memmap.h`): tilemap + tile defs, and its free tail
  holds the BFS scratch `dist[]`+`bfsq[]` (`0x7400-0x7C90`, data-banked out of
  resident) and, above it, the pick-axe's `dug_pool` (`0x7C90-0x7E11`, 1.6) --
  persistent and saved, unlike the scratch below it. `0x7E11-0x8000` (495 B) is
  free on the Next; on the 128K the renderer's full path took `MON_MAP`
  (`0x7E18`, 210 B) and `DM_CTAB` (`0x7F80`, 128 B), leaving ~150 B. The 128K
  also keeps **the font** at `0x5D00-0x5FFF` (`font_ram`, 1.7): the tape
  loader's BASIC workspace while it loads, nobody's once the game runs.

**The resident half is the constraint.** Everything resident (code+data+BSS) must end
below `0xBDF0` — `REGISTER_SP` is `0xBFF0` and the stack wants the 512 B under it — or
the stack corrupts and the machine resets to BASIC.

**Do not trust a number written here: run `python tools/bankmap.py`.** It reads both
`.map` files and prints the resident half, every bank's free tail and the Bank-5
tenant map. Any figure in this document is a snapshot of the commit that wrote it, and
this is the one place where a stale number costs a debugging session. Its headroom
figure is measured to `$BDF0` and reaches 0 exactly where the stack reserve begins,
so it is the number you can spend directly. As of 2026-09-27 the Next sat at
`__BSS_END=$BCFE` — 242 B — and the 128K at `$B4E9`, ~2.3 KB; dropping the
unused terminal runtime (1.8, `-startup=31`) took them to `$AE5C` (3988 B) and
`$A798` (5720 B).

**Adding a feature:**
- **New code → make it banked** (there is room, though not in every bank): declare the
  module in `banks.json` and mark its entry points `__banked`. `python
  tools/bankpack.py plan <target>` picks the bank for you — that is what it is for.
  Cold/per-turn code banks freely (the trampoline cost is negligible off the per-cell
  path).
- **New resident DATA is still the scarce resource.** Banked code's `static` data —
  **and its string/const literals (resident rodata)** — stay resident, so data/text-heavy
  features eat the few hundred bytes fast (the shops' message strings did). Levers when it overflows:
  (a) **const-bank read-once tables** — `gfx[]` (~3 KB, read only by `load_gfx_tiles` at
  startup) lives in `platform_init.c`, whose `const` `banks.json` puts in `PAGE_20_CODE`,
  so it sits next to its reader (which runs with that page mapped); (b) data-bank scratch
  arrays into Bank 5's free tail (like `dist`/`bfsq`); (c) trim strings.
- **A message written as a direct `msg("...")` argument packs** (The text
  dictionary) to about half its length, in whatever bank holds its module's
  consts; one built in a table or a variable does not. Prefer the first, and
  retrain (`txtpack.py train`) when a batch of new text has gone in.
- **`--max-allocs-per-node200000` is load-bearing for resident code size** (the SDCC
  allocator's thoroughness shrinks code); don't lower it.

**Partitioning rules (how the split is done — see `nextzxos-banking-findings` memory):**
1. Split a mixed module into wholly-hot/wholly-cold **files** — the assignment is
   per-module (one `banks.json` entry per `.c`), and an in-file `#pragma codeseg` does
   NOT partition by position either (it scrambles sections). A file is the unit.
2. A module containing `main()` → bank the module, move only `main()` to a tiny resident
   file (`mainentry.c`); the CRT jumps straight to main, so it can't be banked.
3. Keep the per-cell/per-move **leaves** resident (`platform.c` draw primitives,
   `level.c` terrain/walkable/tile_for, `monster.c` monster_at/mon_find/…) so banked
   callers reach them by direct calls; banked entry points are `__banked`, intra-page
   static helpers stay plain. (Read-once tables like `gfx[]` are *not* leaves — bank them.)
4. Data shared across a split is defined in one file, `extern` in the other (DATA is
   resident regardless of which file's code is banked).
5. Resident modules: `mainentry.c`, `platform.c`, `level.c`, `monster.c`, `rng.c`
   (they carry no `code`/`const` key). Everything else is banked — **`banks.json` is
   the authoritative list**, per target, with the reason for each placement; read it
   rather than a list here, which goes stale every time a bank fills up.
