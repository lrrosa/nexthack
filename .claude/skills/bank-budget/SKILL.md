---
name: bank-budget
description: Check and manage NextHack's memory budget before growing the game — the resident half, the 16 KB code banks (Next PAGE_20/22/26/28/30, 128K BANK_0/1/3/4/6/7) and the shared Bank-5 data map. Use when adding a feature, module, tile, table or message strings; when a build reports a bank overflow or the resident half nears the stack floor; when changing a Bank-5 tenant's size (NTILES, FOV_SLOTS, MAXINV); or when something works on one target and crashes/corrupts on the other.
---

# Memory budget: check before you grow

NextHack is **code-banked** and the banks are near full. Growth fails in three
ways that all look like something else, so **measure first**:

```bash
python tools/bankmap.py
```

Prints, per target: the resident half's headroom to the stack floor `$BDF0`
(`REGISTER_SP` less the 512 B the stack needs, so 0 means the reserve starts
here — not "you crashed"), every code bank's
free tail, and the **Bank-5 tenant map with overlap detection**. `--check`
exits 1 on any problem (usable as a build guard). Sizes are derived from the
sources (`NTILES`, `FOV_SLOTS`, `MAXINV`, `MAPW/H`, `BFSQ_SIZE`), so the map
follows the code instead of drifting from it.

Run it **before** starting, then again after the build.

## The three budgets, and which one you are spending

| Adding | Spends | Room today |
|---|---|---|
| Cold code, `__banked` entry points | a **code bank** | tens of KB in total, spread **very** unevenly — the tool names the roomy ones, and some sit under 1 KB |
| `static` data, arrays | the **resident half** | **a KB or two** (2026-11-21: 2411 B Next, 1248 B 128K -- the 128K spent 1.7 KB of it on taking `farlook` out of BANK_6, then both paid for the text dictionary: 377 / 168 B) |
| **String literals** (`msg()`, screens) | the **resident half** — unless const-banked | the classic silent sink; since 2026-11-21 one written as a direct `msg("...")`/`print_str` argument is packed to about half by `tools/txtpack.py` (CLAUDE.md, The text dictionary), one in a table is not |
| A Bank-5 array, tiles, the fov pool | the **Bank-5 map** | Next: **full**; 128K: a few small gaps |

Banked code's `static` data and string literals stay **resident** regardless of
which bank the code lives in. A code-bank reclaim does not help resident
pressure, and vice versa.

## When a code bank is full

0. **Ask the packer, don't pick by hand.**
   `python tools/bankpack.py plan <target> --grow <module>=<bytes>` measures every
   module from its `.o` and prints the **fewest moves** that make it fit — swaps
   and chains included — or says plainly that nothing fits, which it says only
   once it has proven it: a budget wall rather than a placement accident. Picking a bank by eye, one full bank at a time, is what left the 128K
   with 21 KB stranded in two banks while two others sat at 26 and 42 free bytes.
   To give a bank headroom BEFORE it overflows -- `plan` stays silent while a
   bank still fits at 627 free bytes -- ask `plan <target> --free BANK_4`: the
   fewest moves, keeping the plan whose tightest TOUCHED bank (the freed one
   and each destination) ends roomiest. It prints every touched bank's before
   and after: read the receiving banks, since relieving one bank by filling
   another is the mistake this rule exists to stop (its first version would
   have left the 128K's BANK_1 at 123 B to free BANK_7).
   Swap `plan` for `apply` to write it into `banks.json`; then fix the moved
   entries' `why` text (it still describes the old bank) and **re-verify in the
   emulator** — every address in those banks changed.
1. **Do not shrink the feature first.** Relocate a module: move a whole,
   self-contained `.c` to a roomier bank by editing its `"code"` (and `"const"`)
   in **`banks.json`** — one edit, and only that module recompiles. A file is
   the unit; there is no way to split one by position.
2. **A module is safe to move only if** every cross-module call it makes is
   `__banked` or resident (a direct intra-bank call crashes once it is
   cross-bank), and its `const` tables are consumed **only** while its own
   bank is mapped.
3. **Coupling traps** (these block the obvious moves — the known ones are
   `colocate` groups in `banks.json`, which the build enforces before compiling;
   **add a group when you create a new coupling**):
   - `item.c`'s catalogue is pointer-coupled to whatever prints item names, so
     it stays with `obj_desc`/`item_name`; `item_use.c` reaches it only by
     value (`item_obj_prop`/`item_obj_cls`, see `item_int.h`).
   - `classes.c` / `spells.c` consts are pointer-coupled to consumers in
     `nexthack.c`'s bank — moving them means moving the consumers too.
   - PAGE_22 (bank 11) must hold **code + const under 16 KB**: `show_layer2`
     reads `title_pal`/`victory_pal` in place. If they spill past `$170000`
     the title colours scramble — visual only, invisible to ZRCP. `bankmap.py`
     checks this.
   - Next bank 12 already holds PAGE_22's const spill: a `PAGE_24` section
     there collides. Use PAGE_26/28.
   - 128K: a new bank must be added to `tools/mktap128.py`'s `BANKS` list, or
     it is simply absent and the first banked call crashes.
   - 128K: banks **1/3/5/7 are contended** — the ULA steals cycles there, so
     per-turn code runs slower. `banks.json` declares `_contended` and marks
     per-turn modules `"hot": true`, and `bankpack` steers a hot unit to an
     uncontended bank when one has room. It is a PREFERENCE, so read the plan:
     asked to relieve BANK_6 it first proposed moving `monster_ai` (the chase
     AI) into contended BANK_7 — the right answer was to move `leveltmpl`,
     which is read once per level entry and does not care.
4. Precedents that worked: `monster_ai.c` → PAGE_26/BANK_6; `item.c` + all its
   consts → PAGE_28/BANK_0 (~3.2 KB resident reclaimed); `monster_spawn.c`
   split out of a full AI bank; `sfx.c` bounced BANK_3 → BANK_1.

### Where the space actually is

**Next:** plenty. Banks 10/11/13/14 hold code, 12 holds PAGE_22's const spill
(so a `PAGE_24` section there collides — `bankmap.py` flags it), 16-21 hold the
Layer 2 images, 15 is PAGE_30 (`item_use`, `nexthack_lvl`, `save`). Banks 22+ are
still free; add a
`SECTION PAGE_nn_CODE` + `ORG 0xnnC000` to `mmap.inc`, then list it in
`banks.json`'s `_pool`.

**128K: the whole machine is 8 banks and 7 of them are spoken for.**

| Bank | Holds |
|---|---|
| 0 | `item.c` + its catalogue, alone -- 708 B free (2026-11-21): 4.4 KB when the use-verbs left (2026-09-21), every item since spent it down to 196 B, and the text dictionary gave 512 back. No module move helps a module alone in its bank; the next lever is packing the catalogue's names (they are a table, so not packed yet) |
| 1 | `levelgen`, `save`, `monster_spawn`, `attract`, `sfx` -- 734 B free (2026-11-21, 608 before the text dictionary) |
| 2 | **the resident half** (0x8000-0xBFFF, not pageable) |
| 3 | `nexthack.c`, `classes`, `spells` — the indivisible group -- and `ascend`; 1489 B free (2026-11-21, 515 before the text dictionary): 1.7 KB when `farlook.c` left (2026-10-25), the third split after `nexthack_lvl` and `save` |
| 4 | `scr` + the two SCRs (7.2 KB LZ-packed since 1.8, one unit), `feature`, `secret`, `throne`, `item_wear` -- 1523 B free (2026-11-21, 602 before the text dictionary) |
| 5 | **the data bank** (0x4000-0x7FFF, always mapped — see the tenant map) |
| 6 | `monster_ai`, `levelfov`, `nexthack_lvl` — UNCONTENDED, kept for per-turn code; `nexthack_lvl` is cold but went here (2026-10-11) as the one destination that left nobody tight. `farlook` came (2026-10-25) and went again (2026-11-21, into the 128K's resident half, nexthack.h's `FARLOOK_ENTRY`) when this bank was down to 91 B -- 2140 B free (1837 before the text dictionary), the room the AI grows into |
| 7 | `platform_init`, `music`, `leveltmpl`, `item_use` — contended, so cold code only; `item_use` is the grower -- 1716 B free (2026-11-21, 257 before the text dictionary) |

(That table goes stale every time a bank fills; `banks.json` is authoritative
and `python tools/bankmap.py` prints what is actually left.)

**Bank 7 is free because the 128K's hardware shadow screen is not used.** That
feature displays bank 7 as an alternate framebuffer (bit 3 of `0x7FFD`); this
game never enables it — the renderer is dirty-cell, repainting ~10-30 changed
cells a turn, so double buffering would cost *more* (a full back buffer every
frame) than it saves, `0xC000` is already the banked-code window, and
`banked_call.asm`'s `or 16` clears bit 3 on every banked call anyway. So bank 7
is plain RAM, and it is where the next 128K module should go.

Claiming a bank takes three edits: `#pragma output CRT_ORG_BANK_n = 0x0nC000` in
`zpragma-zx128.inc`, the module's `"code"` in `banks.json`, and **an entry in
`tools/mktap128.py`'s `BANKS` list** — an unpacked bank is simply absent and
the first banked call crashes. Caveat: banks 1/3/5/7 are **contended** (slower),
so bank 7 suits cold code — a title screen, one-time init, the AY player's
data — not the per-turn AI. (BANK_1 and BANK_3 are already contended and hold
code, so this is no new compromise.)

## When the resident half is tight

In order of preference:
1. **const-bank the strings**: give the module a `"const"` of its own bank in
   `banks.json` and its literals move there. Safe because they are consumed
   while it is mapped. **Never pass a const-banked literal into another bank's
   `__banked` function** — if you must, put both modules in one `colocate` group.
2. **const-bank a read-once table** (`gfx[]` pattern: read only by its
   same-bank reader at startup).
3. **compress it** — but only where the thing it unpacks into ALREADY EXISTS
   and the data is read once. The templates went 8400 B -> 864 B because
   `load_template` was going to write those bytes into `lvl[][]` regardless.
   `python tools/bankpack.py compress <target>` ranks the candidates; the
   next best is the 128K's two SCRs (13.9 KB at ~50%, unpacking into the ULA
   screen they are copied to anyway). Code never qualifies.
4. **data-bank an array into Bank 5** — only if `bankmap.py` shows a gap that
   fits. Give it an `MM_` address in `src/memmap.h`, in each target's block
   that has it, and a flat view where it is used (`#define pool ((uint8_t
   *)MM_POOL)`; SDCC rejects pointer-to-array casts), indexed
   `pool[slot*STRIDE + i]`. `bankmap.py` reads the address from memmap.h --
   and the size from the constants, so add its row to `bank5_map` too.
5. Shrinking `FOV_SLOTS` works but costs remembered levels **and bumps
   SAVE_VER** (the pool is in the save). Last resort — the format is frozen.

## When you change a Bank-5 tenant's size

**Re-audit every Bank-5 `#define` against the new extents — run
`bankmap.py`.** The tenants are hand-picked addresses -- one table per target
in `src/memmap.h` since 2026-11-21 -- and none of them move when a neighbour
grows.

This is not hypothetical: `FOV_SLOTS` 4→12 (0.10.0) grew `fov_pool` over
`PREV_VIS` at `0x6C00`, and for two releases the renderer's repaint copy
silently corrupted two parked levels' fog of war. Until 1.6 `udg_bitmap` ended
**exactly** at `inv[]` (0x6800), so a 49th tile would have corrupted the
inventory; 1.6 moved `inv[]` to the gap under the BFS scratch (0x7360-0x73E2),
which gave the bitmap ids 176-192 -- up to 0x6888, where the mirrored annex
(ids 193-195) begins. A 66th tile needs the annex moved or the bitmap slid.

**Moving `udg_bitmap` moves the annex with it**, because the annex is addressed
`udg_bitmap + (id-128)*8`, not by a fixed address. The 192 B gap above
`VIEW_SHADOW` looks like 24 more tiles; slide `SSHADOW` down into it and the
bitmap after it, and ids 193-195 land in the middle of the new range — about 20
usable tiles, not 24. Work the annex's new address out before claiming any.

## Guards already in the build

Both build scripts run `python tools/bankmap.py <target> --check` after linking
and **abort on any overlap, bank overflow or palette spill** — silent when
clean, and the report names the offender (`PREV_VIS <== OVERLAPS fov_pool`).
Alongside it: `build.ps1` refuses an oversized `PAGE_*.bin` and
`tools/mktap128.py` an oversized bank binary.

**They are load-bearing** — a silent BANK_3 overflow shipped a v1.5.0 `.tap`
that crashed to BASIC on every template level. If a guard fires, relocate;
never bypass it. (On the 128K the guard runs *after* `mktap128.py`, so a
failed build leaves a stale `.tap` on disk: rebuild before running anything.)

## After the change

Rebuild, run `python tools/bankmap.py` again, and quote the real numbers
(`__BSS_END`, the bank tails) when reporting. Then verify behaviour with
[zrcp-verify] — an overflow that the guards miss shows up as a crash to BASIC
(`PC=0038 SP=ff4c IY=5c3a`) on the affected level type.
