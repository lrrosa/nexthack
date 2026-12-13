# NextHack — a NetHack-inspired roguelike for the ZX Spectrum Next, the 128K & the MSX

A from-scratch NetHack-style roguelike built with **Z88DK** (the `zsdcc`/SDCC C
compiler). **One codebase builds three targets:**

- the **ZX Spectrum Next** ([+zxn](https://www.specnext.com/)) — hardware tilemap,
  full-colour 8×8 tiles, Layer 2 title/victory art; tested on **ZEsarUX**;
- the plain **ZX Spectrum 128K** (+zx) — ULA display, 1-bit UDG tiles, an
  edge-scrolling 32-column viewport over the 80-wide map, and attribute-clash SCR
  loading screens; tested on **ZEsarUX**;
- the **MSX** (+msx, since 2.1) — any MSX with 64 KB, from a 256 KB MegaROM:
  the 128K's game drawn cell for cell on SCREEN 2, saving to disk; tested on
  **openMSX** and **MAME** (see [Run the MSX build](#run-the-msx-build)).

The three share **all** game logic; only the platform/render layer differs,
selected at compile time (`#ifdef __ZXNEXT`; the MSX takes the 128K's side of it).
All are **code-banked** to break the Z80's 64 KB ceiling (the Next via its MMU,
the 128K via port `0x7FFD`, the MSX via its cartridge's ASCII16 mapper).

**Downloads & history:** grab the latest `.nex` / `.tap` / `.rom` from the
[Releases](https://github.com/lrrosa/nexthack/releases) page; see
[CHANGELOG.md](CHANGELOG.md) for what changed in each version.

![NextHack title screen — a pixel-art loading screen: an armoured knight facing a demon in a torch-lit dungeon archway, beneath the NextHack logo.](docs/title.png)

*The title screen, on the Next's Layer 2 framebuffer (256×192); the 128K build
shows the same art as an attribute-clash SCR, and the MSX the 128K's.*

## Strategy

This is a **fresh reimplementation** of NetHack's design in C, sized for the Z80
— not a recompile of NetHack's source. The design reference is the NetHack **5.0
development version** (the branch long known as 3.7; the latest *stable* release is
3.6.7). You cannot just
compile the original: it is ~250k lines of C that assume 32-bit ints and
megabytes of flat RAM (5.0 even depends on Lua), while the Z80 only sees 64 KB at
a time. So the engine is rebuilt on a **platform layer** of its own (display,
keyboard, sound), reusing NetHack's design, key bindings and feel rather than its
code.

**One source tree, two machines.** The same game logic compiles for the ZX
Spectrum Next and for a plain 128K, with `#ifdef __ZXNEXT` picking the platform
layer underneath it. The Next draws on its hardware tilemap — 80×32 colour
tiles, with Layer 2 for the title and victory art; the 128K blits 1-bit UDGs
into the ULA bitmap through a 32-column viewport that scrolls with the hero,
and keeps the whole map in a shadow buffer so it can redraw only the cells that
changed. Both break the 64 KB ceiling the same way, by banking cold code out of
the resident half — the Next through its MMU, the 128K through the `0x7FFD`
latch — and the 128K build is careful to stay compatible with a 48K plus a
RAM-expansion interface, which is how many people actually have 128 KB.
The MSX (2.1) plays the 128K's side of every `#ifdef`: the same viewport,
tiles and shadow buffer, drawn through the VDP onto SCREEN 2, with the code
banked through a MegaROM's mapper and page 0 switched from the BIOS ROM to RAM
for the game's buffers.

## Features

- **Ten classes** — every game asks *who are you?* The Valkyrie fights, the
  Wizard zaps, the Rogue dodges, the Tourist haggles, the Samurai strikes
  first, the Barbarian shrugs off poison, the Priest knows what is cursed,
  the Healer heals, the Archeologist digs and the Caveman grows quick — each
  with its own
  attributes (which really matter: St hits harder, Dx lands blows, Co mends,
  Ch bargains in shops), starting gear, purse and **alignment** (Lawful,
  Neutral or Chaotic — the god your offerings answer to). Each also plays
  its own way: the Wizard's power refills fastest and a force bolt hits for
  2d12; the Rogue is born **stealthy**, so sleepers stay asleep, and
  **backstabs** them for extra damage that grows with experience; the
  Tourist carries an **expensive camera** whose flash blinds a monster for a
  few turns. The **Samurai** is born **Fast** (a free move in four), the
  **Barbarian** swings a two-handed sword from the first turn, the **Priest**
  sees whether anything — in his pack, on the floor, on a shop's shelf — is
  blessed or cursed, and the **Healer** starts with the healing spell, a wand
  of sleep and a full purse. The **Archeologist** is born Fast and stealthy
  with a pick-axe in his pack; the **Caveman** has a Valkyrie's strength and
  turns Fast at experience level 7. The Valkyrie needs no trick — with the
  Samurai, she is still the easiest start, as in NetHack; the Healer and the
  Tourist the hardest.
- A **50-level dungeon**, generated procedurally and **deterministically**: each
  depth regenerates identically from its own seed, while the changes you make
  (gold taken, monsters killed, items picked up, tunnels dug with a
  **pick-axe** through rock and walls) are remembered across revisits
  — plus the **Gnomish Mines**, a four-level side branch off Dlvl 2: chambers
  hewn from rock, winding tunnels, gnomes and dwarves, **Minetown**'s shop in
  the middle of the caves, and the luck-steadying **luckstone** at the bottom.
  Items you drop **stay where you left them** (the last 8 levels' floors are
  remembered), so a stash by the stairs is a real strategy.
- **Field of view** with fog of war — rooms light up on entry, corridors reveal
  around you, and explored-but-unseen terrain is drawn dimmed from memory.
- **Turn-based combat** against a depth-scaled bestiary (rats, bats, kobolds,
  dogs, snakes, orcs, zombies, acid blobs, leprechauns, yellow lights, homunculi,
  wraiths, floating eyes — and deeper down, **trolls** that knit their wounds
  shut, life-draining **vampires**, **mimics** posing as items on the floor,
  the **nymph**, who steals an item from your pack and blinks away with it,
  and the apex **dragon**, which **breathes fire** down a clear corridor) that
  chases you with BFS pathfinding. Many bite with a
  **special attack** — poison, blindness, sleep, theft, life-drain — and
  never melee a floating eye with your eyes open. Hidden **traps** — ten of
  NetHack's kinds: darts, arrows, squeaky boards, sleeping gas, rust traps,
  teleporters, trap doors, magic traps, level teleporters and, deep down,
  fire — lurk from Dlvl 2. Scratch **Elbereth** (`E`) in
  the dust to keep monsters at bay — or burn it in with a wand of fire, though
  a blow struck from it rubs out any engraving; experience levels raise your HP.
- **Monsters that move at their own pace** — each banks its
  speed every turn and acts once for every twelve, NetHack's way: zombies,
  dwarves and puddings plod, bats, snakes, rust monsters and unicorns are on
  you before you know it. A **wand of speed monster** zapped at yourself makes
  you Fast for good. 1.9 brought ten of NetHack's: the **unicorn** (its horn
  is yours when it falls), the **rothe**, the **quantum mechanic** (its touch
  throws you across the level), the **rust monster** and the **black pudding**
  (they eat your gear), the **ogre**, the **giant spider**, the **umber hulk**
  (its gaze confuses), the **hill giant** and the **lich**.
- **A dungeon with NetHack's manners** — half the monsters spawn **asleep**
  (sneak-attack them: a sleeper can't dodge), an awake enemy at your heel
  **follows you up and down the stairs**, kills may leave **death drops**
  where the body fell, and **Minetown is at peace** until *you* draw first
  blood — then the whole town comes for you, and the gods dock your luck.
- **Corpses: you are what you eat** — slain monsters may leave one, and the
  right flesh teaches the body something: poison resistance, sleep resistance,
  a floating eye's **telepathy** (sense every monster while blind), a
  leprechaun's or a nymph's restless **teleportitis** — and a wraith's corpse
  is a whole experience level.
- A **loyal pet dog** starts at your side, fights monsters for you, follows you
  through the dungeon — and **grows with its kills**, biting harder and taking
  more punishment. **Throw** (`t`) a weapon down a corridor for a ranged
  attack — it lands on the floor to be reclaimed — **search** (`s`) the ground for
  hidden traps, **rest** (`R`) to let your wounds close, **kick** (`K`) a locked
  door off its hinges, and **pray** (`p`) to your
  god to haul you out of trouble (best at an altar). Resting is no free lunch:
  it stops the moment anything wakes and comes into view, and the dungeon keeps
  sending wanderers while you sit still.
- **Items and equipment** — weapons, armour worn as a **set** (body suit,
  shield, helmet, boots and cloak, each in its own slot; seven grades of
  suit alone, from leather up to dragon scale), potions, food, scrolls,
  rings and **amulets** — ESP, versus poison, and life saving, which spends
  itself instead of you —
  each with its own enchantment, erosion and **blessed/uncursed/cursed** state;
  potions, scrolls, rings and wands start **unidentified**, each game with its
  own shuffle of looks. Like things **stack** under one letter — *3 potions
  of healing*, *12 daggers* — and you have **two hands for rings**. Wield/wear
  the best you carry, take things off (`T`), quaff/eat/read, watch acid
  blobs corrode your gear, beware cursed items that won't come off — then
  **enchant your gear** with the right scroll, **lift your curses** with
  another, **genocide** a monster you are tired of, **recharge** a wand, map
  the level's gold, drink a **full healing**, **restore** what a cursed
  throne drained, or bottle a whole **experience
  level** — and leave a **scroll of scare monster** on the floor to stand on
  where no monster dares strike. Deep down the weapons go on past the long
  sword the way NetHack's do: the extra damage is in the **two-handers** (a
  two-handed sword, a battle-axe, a mattock), paid for with your shield, and a **silver saber**
  burns vampires. Nine **rings** — protection,
  regeneration, slow digestion, free action, teleport control, stealth, and
  three cursed pieces of junk that make trying on an unknown one a gamble.
  **Wands** (`z`) zap magic in a chosen direction — a striking bolt, a
  freezing or burning ray, magic missiles, sleep, teleport-away, speed, a
  bolt that unlocks doors — or dig straight down a level.
- **Tools** (`a` applies them) — a **skeleton key** for locked doors, a
  **pick-axe** that digs down through the floor or through rock and walls
  (the level remembers your tunnels), a **magic whistle** that calls your dog
  from anywhere, a **blindfold** (no gaze can catch you, and with telepathy
  you see the whole level's monsters), and a **unicorn horn** to cure what
  ails you. Dwarves carry pick-axes.
- **Altars and divinity** — step onto an **altar** (`_`) to reveal the
  blessings on what you carry; drop an item on one and a flash names it, a
  potion taking the altar's own touch (holy water — or worse, on an altar of a
  crossed god). **Offer a corpse** (`d`) to a co-aligned god for real boons
  — even an **artifact**: Sting, Sunsword, Trollsbane, Dragonbane or
  Stormbringer, each deadly to what it hunts — and mind your hidden
  **luck**: pleased gods steady your sword arm, spurned ones stop hearing
  your prayers.
- **Secrets and furniture** — some doors are hidden in the walls and some
  corridors behind rock, waiting for a **search** (`s`) — though never the
  way from stairs to stairs. A door you have walked through stays open, an
  empty doorway on every visit after. **Engrave with a wand** (`E`) and its mark gives
  it away: gravel flies, flames lick, bugs stop moving. **Sinks** (`~`) offer a
  sip of something, rattle when kicked, and swallow a ring — saying, by what
  they do, which ring it was. **Sit on a throne** (`#`): mostly nothing
  happens, but it may heal you, drain you, shock you, summon a court, grant a
  genocide or an insight into your pack — and a third of the time it
  vanishes. **Graves** carry an epitaph, and a pick-axe digs them up: a
  corpse, an angry owner or nothing — and a lawful hero has done wrong.
- **Spells and fountains** — read a **spellbook** (`&`) to learn its spell, then
  **cast** (`Z`) from your **spell power** (Pw): force bolt, healing, sleep, or
  teleport. **Fountains** (`{`) reward a thirsty adventurer with clear water,
  foul water or coins — and a worthy Valkyrie may draw **Excalibur** from one.
- **Shops** with priced goods and a shopkeeper to buy from and sell to — a
  general store, or one of NetHack's specialists by NetHack's odds (an armour
  dealer, a liquor emporium, a jeweler, a rare-books shop...), who buys only
  the shop's own line — plus
  **special levels** — the cavernous Big Room, guarded **treasure vaults** (gold
  and superior gear behind tough monsters), and **hand-drawn maps** like a
  pillared temple, dropped in among the procedural floors.
- Hunger and slow HP regeneration — both turn yellow, then red, on the status
  line as they run low — beeper sound effects, an **AY title theme**
  (sixteen bars in D Mixolydian over a walking bass and a kick-and-snare
  backbeat — a machine with no AY simply shows the title in silence), an
  **attract demo** (left alone, the title alternates with fifteen seconds of
  play: a hero of a random class and his dog walk magic-mapped levels of a
  random dungeon down to the stairs — any key begins the game), and
  **save & quit** to the SD card, NetHack-style (reloaded once on the next
  boot, then deleted — no save-scumming). The file is checked whole before
  anything is loaded: a save cut short or damaged on the card is named and
  left for you to delete or keep, never half-loaded.
- **Death and glory** — a score screen on death or victory sums up your run
  (class, depth reached, turns, gold) and weighs it against the **best run so
  far**, which persists on disk between games — and it honours your
  **conducts**: Pacifist, Vegetarian, Illiterate, Atheist.
- The goal: retrieve the **Amulet of Yendor** from the bottom of the dungeon —
  past the **high priest** who guards it — and climb back out alive, through
  everything **Moloch** sends up after you (and he no longer takes your calls)
  and the **Wizard of Yendor**, who wants it back: he follows you from floor
  to floor, shrugs off Elbereth, snatches the Amulet and runs for the stairs
  with it, and rises again when killed. Out of the dungeon lies the **Astral
  Plane**: three temples, three high priests, three altars — and only one of
  them your god's. Offer the Amulet (`d`) on the right one to ascend; on a
  wrong one, its god answers with a thunderbolt.

![NextHack gameplay: a magically mapped dungeon level drawn in colour 8×8 tiles — grey-brick rooms with arched wooden doors and the corridors between them, a shop with warm brick walls stocked with tools and weapons, and in a lit room the armoured hero beside a fresh breach in the wall, with the dog, a vampire in a purple cape, a nymph in a pink gown and an olive snake, and the full status bar below.](docs/gameplay.png)

*Dlvl 5 after a scroll of magic mapping — rooms light up on entry, corridors reveal as you go, and the shop in the corner sells tools. The hero has just broken through the room's west wall with a pick-axe: the breach stays open, and the level remembers it on every later visit. 1.7 hangs a real door in every doorway — an arch, two planks and a brass ring — and lends the monsters a second palette: the vampire's purple cape, the nymph's pink gown, the olive snake. Every word is in the game's own gothic hand now, not the ROM's, and the status bar carries the whole character sheet, alignment included.*

![The Gnomish Mines: cobblestone chambers and winding tunnels revealed, Minetown's warm-brick shop stocked with wares, and in a lit chamber the hero with the dog, just whistled to heel, meeting a gnome and a dwarf, with the status bar reading Mine:2.](docs/mines.png)

*Minetown (Mine:2): cobblestone caves hewn from the rock with their wooden doors, the shop glowing warm brick, and the hero meeting the townsfolk — a gnome and a dwarf, faces and all — as a magic whistle brings the dog back to heel. Dwarves carry pick-axes; the luckstone waits at the bottom of the branch.*

![NextHack on the Next: a magically mapped level of grey-brick rooms with wooden doors. In a lit room the hero stands on a grave, its epitaph on the message line, with the dog beside; a gold throne with a red cushion and a white wall basin stand along the top wall, an up staircase between them. A second sink stands in a room up the corridor, and a warm-brick shop holds pick-axes, weapons, a helmet and a potion.](docs/furniture.png)

*1.8 furnishes the dungeon: the hero, on Dlvl 7 after a blessed scroll of magic mapping, has just stepped onto a grave and read its headstone, beside a throne waiting for someone to sit on it (`#`) and a sink to drink from, kick, or drop a ring down. The level holds another sink up the corridor, and some of its doors may be secret ones, waiting for `s`.*

![The Astral Plane on the Next: three grey-brick temples along the top, an altar in each, above a wide lit field with pillars. In the gap of the middle temple stands the Wizard of Yendor in a starred hat and a violet robe, the armoured hero just below him with the dog, while a wraith, a homunculus, two floating eyes and a red dragon roam the field. The message line reads: The Wizard of Yendor appears!](docs/astral.png)

*2.0's Astral Plane: the hero has climbed out of the dungeon with the Amulet, and is one step from the middle temple when the Wizard of Yendor appears in its gap. Each temple holds an altar, and only from beside one do you learn whose it is; offer the Amulet on your own god's and you ascend. A wraith, a homunculus, two floating eyes and a red dragon guard the field.*

## Project structure

The code is split into modules with clear responsibilities — the platform
(hardware) layer kept separate from the game logic. Because the engine
is **code-banked**, each module is also either **resident** (hot code
that stays mapped in, R) or **banked** (cold code paged into the `0xC000` window
on demand, B). Headers declare the interface; the `.c` is the R/B half. The
source files live in **`src/`**; the build scripts, `mmap.inc` and `zpragma.inc`
stay at the repo root (the build runs from there, where z88dk looks for `mmap.inc`).

The platform/render layer is **dual-target** via `#ifdef __ZXNEXT`: `platform.c`,
`platform_init.c` and `nexthack.c`'s renderer carry both the Next (tilemap /
Layer 2) and the 128K (ULA / UDG / SCR) code paths in one file, and the build
picks the right one. The 128K target adds `scr.c` (SCR blitter), `title_scr.c` /
`victory_scr.c` (const-banked SCRs) and `banked_call.asm` (the `0x7FFD`
trampoline); the Next target adds the `titlegfx*` / `victorygfx*` Layer 2 images.
The table below describes the **Next** build; the 128K build's modules are the
same minus the Layer 2 images, and the MSX's are the 128K's with
`platform_msx.c` (SCREEN 2, the keyboard matrix, its own frame interrupt) in
place of the ULA's assembly and `title_sc2.c` / `victory_sc2.c` for the SCRs.

| File | R/B | Responsibility |
|------|-----|----------------|
| `mainentry.c` | R | `main()` only: the turn loop / dispatcher (the CRT entry point) |
| `platform.c` / `.h` | R | hot ZX Next hardware: tilemap draw primitives, text/messages, keyboard, file I/O; palette tables |
| `platform_init.c` | B | one-time setup: tilemap/font/tile/palette init and the `gfx[]` graphic-tile table |
| `rng.c` / `.h` | R | random number generator (xorshift16) and the world seed |
| `level.c` / `.h` | R | terrain buffer and the per-cell leaves (terrain / walkable / tile lookup) |
| `levelgen.c` | B | procedural generation, special levels, gold/item persistence |
| `levelfov.c` | B | field of view (fog of war) and save/restore |
| `leveltmpl.c` | B | loader for the hand-drawn special-level templates |
| `monster.c` / `.h` | R | monster arrays, per-monster lookups and the bestiary |
| `monster_ai.c` | B | chase pathing (BFS), combat, spawning, kill persistence, the pet |
| `item.c` / `.h` | B | inventory and items (pick up, wield/wear/put-on, the floor and its stashes, drop and sell) |
| `item_use.c` | B | the verbs that use an item up: quaff, eat, read, throw, zap, apply, engrave |
| `secret.c` | B | secret doors and corridors, and searching for them |
| `feature.c` | B | the furniture: where sinks, thrones and graves stand; sinks and graves |
| `throne.c` | B | sitting down, and the throne's effects |
| `trap.c` | B | what a sprung trap does (which square hides which kind is a hash in `nexthack.c`) |
| `travel.c` | B | `_` travel: the spot picked, then a step a turn down the chase field flooded from it |
| `classes.c` / `.h` | B | the class picker and starting kits |
| `spells.c` / `.h` | B | spellbooks and spellcasting |
| `sfx.c` / `.h` | B | beeper sound effects |
| `attract.c` / `.h` | B | the title's attract demo |
| `nexthack.c` / `.h` | B | game-state globals (resident data), rendering, turn step, level orchestration, screens |
| `save.c` | B | save & restore: the file format, its length+sum check, the prompt for a save that cannot be loaded |
| `game.h` | — | shared player/run state used across modules |

## Build

This repository contains **only the game source**. The toolchain and emulator are
external tools you install yourself; the build/run scripts expect them as sibling
folders of this one. The game is **code-banked** (>64 KB), which needs a recent
z88dk (the `__banked` trampoline, build v24836+):

```
<parent>/
├─ nexthack/        ← this repository
├─ z88dk/           ← z88dk SDK, a recent nightly (https://github.com/z88dk/z88dk)
└─ ZEsarUX/         ← the ZEsarUX emulator        (https://github.com/chernandezba/zesarux)
```

With that layout in place, `build.ps1` is the preferred build — incremental and
parallel, so it skips untouched modules and uses all cores (clean ~75 s, a
one-module edit ~25 s):

```powershell
.\build.ps1          # incremental + parallel build -> nexthack.nex
.\build.ps1 -Clean   # force a full rebuild
```

`build.bat` is the single-shot fallback (recompiles everything in one pass):

```bat
build.bat            REM builds the whole game (all modules) -> nexthack.nex
build.bat foo.c      REM builds a single .c file             -> foo.nex
```

Equivalent direct invocation of the full build:

```bat
set ZCCCFG=..\z88dk\lib\config\
set PATH=..\z88dk\bin;%PATH%
zcc +zxn -subtype=nex -vn -SO3 -clib=sdcc_iy --max-allocs-per-node200000 -startup=1 -pragma-include:zpragma.inc -m src/mainentry.c src/nexthack.c src/platform.c src/platform_init.c src/rng.c src/level.c src/levelgen.c src/levelfov.c src/monster.c src/monster_ai.c src/item.c src/sfx.c src/leveltmpl.c src/classes.c src/spells.c src/titlegfx0.c src/titlegfx1.c src/titlegfx2.c src/titlepal.c src/victorygfx0.c src/victorygfx1.c src/victorygfx2.c src/victorypal.c -o nexthack -create-app
```

The banking layout is configured by `zpragma.inc` (stack at `0xBFF0`, banking
segment 3) and `mmap.inc` (the `PAGE_20`/`PAGE_22`/`PAGE_26`/`PAGE_28`
code-page ORGs).

### Building the ZX Spectrum 128K target

The plain 128K build uses the classic `+zx` target with manual 16 KB bank paging
(port `0x7FFD`). It needs `..\ZEsarUX\` as a sibling folder to run.

```powershell
.\build-zx128.ps1          # incremental -> nexthack128.tap
.\build-zx128.ps1 -Clean   # force a full rebuild
```

It compiles the same modules (taking their `#else` 128K code paths) plus the ULA
SCR screens (`scr.c`, `title_scr.c`, `victory_scr.c` — LZ-packed), the vendored `0x7FFD`
banking trampoline (`banked_call.asm`), the esxDOS-detection probe
(`esxdetect.asm`) and the hand-written ULA blits (`puttile_asm.asm`); the 96 KB
of Next Layer 2 image modules are dropped. Banking comes from `zpragma-zx128.inc` (the `CRT_ORG_BANK_N`
far-bank ORGs); `tools/png2scr.py` regenerates the title/victory SCRs from the
PNG art.

### Building the MSX target

```powershell
.\build-msx.ps1            # incremental -> nexthackmsx.rom (256 KB)
.\build-msx.ps1 -Clean     # force a full rebuild
```

The classic `+msx` target as a MegaROM: the resident half in ROM page 1, the
banked modules in the 16 KB page-2 window (`banks.json`'s `msx` section, which
mirrors the 128K bank for bank), BSS and DATA in page 3. `msx_rom_header.asm` is
the cartridge's header; `src/platform_msx.c` is its platform layer, and
`tools/png2sc2.py` turns the 128K's SCRs into SCREEN 2 pictures.

## Run the Next build

Both targets run in the **ZEsarUX** emulator (kept one dir up, in `..\ZEsarUX`).

```bat
run-next.bat         REM runs nexthack.nex in ZEsarUX (Next)
```

ZEsarUX auto-mounts esxDOS onto the folder holding the `.nex`, so **save/restore
works directly**: in game, `S` writes `nexthack.sav` beside the `.nex` and the
next boot reloads it — no SD card image or `hdfmonkey` needed.

## Run the ZX Spectrum 128K build

**`nexthack128.tap` is the distributable.** It is a standard tape that loads on
real 128K hardware and any accurate emulator (Spectaculator, Fuse, …): open it on
a 128K model and let it load. Its BASIC loader pages each 16 KB bank into place
via `0x7FFD`, then a small boot stub sets the interrupt mode before starting — so
it does not depend on esxDOS just to run.

```bat
run-zx128.bat        REM dev convenience: boots nexthack128.tap in ZEsarUX (--machine 128k)
```

![NextHack on the plain ZX Spectrum 128K: the ULA renderer with 1-bit tiles — a magically mapped level of white-on-blue brick walls and red doors in black arches, and in a lit room the sword-bearing hero beside a fresh breach in the wall, with the dog, a vampire, a nymph, a snake and a fountain, cyan on blue, above the compact status line.](docs/zx128.png)

*The same game on a plain 128K: 1-bit tiles on the ULA, a 32-column viewport that
edge-scrolls over the 80-wide map. 1.7 gives the walls a paper colour — white
bricks on blue, a shop's yellow on red — and every door a red plank in a black
arch; the hero (sword raised) stands by the breach a pick-axe has just opened,
with the dog, a vampire, a nymph and a snake.*

`run-zx128.bat` launches **ZEsarUX** (sibling `..\ZEsarUX\`) for quick local
testing; it inserts the tape with `--tape`, so ZEsarUX auto-loads it straight to
the title (no boot-menu key). It also passes `--noconfigfile` so the shared
ZEsarUX config can't force the Next machine over the 128K.
Save/restore on the 128K needs an **esxDOS/DivMMC** interface, which the game
probes for at startup: with one, `S` writes `nexthack.sav` and it reloads on the
next boot; without one the game runs normally but cannot save. The `.tap` is the
only artifact: a snapshot cannot carry the code-banked RAM banks, so a `.sna`
boots the resident title and then crashes on the first banked call — the build
used to emit one and no longer does.

## Run the MSX build

**`nexthackmsx.rom` is the distributable**: a 256 KB **ASCII16 MegaROM**, for any
MSX1 or later with 64 KB of RAM. It is meant to run from a flash cartridge or,
under Nextor, a ROM loader such as SofaRun; so far it has been tested in
emulators only — openMSX on 36 machines, from C-BIOS to the Gradiente Expert,
and MAME. In **openMSX**, name the mapper:

```powershell
openmsx -machine C-BIOS_MSX1_EU -carta nexthackmsx.rom -romtype ASCII16
```

On a machine with a disk drive the disk ROM boots first, so the title takes a
few seconds longer to appear.

![NextHack on the MSX: SCREEN 2 with the 128K's 1-bit tiles — a magically mapped first level of blue-and-white brick rooms joined by dotted corridors, red doors, the hero in cyan beside the dog on the up stairs' room, gold, a scroll, a piece of armour and a sword on the floors, under "The level map fills your mind!" and above the green status line.](docs/msx.png)

*The MSX build: the 128K's tiles and viewport on SCREEN 2, here just after a
scroll of magic mapping on Dlvl 1.*

**Saving** needs a disk drive, or a Nextor card, as drive A:. `S` writes
`nexthack.sav` there through the disk ROM, and the next start restores it
(and deletes it, as on the Spectrums). It works under MSX-DOS 1 and 2 and
Nextor 3.0.1 or later. Nextor 2.0.1 cannot save in MSX-DOS 1 mode, which is
an MSX1's only mode: it writes the file but not its data, and its own
`BSAVE` fails the same way. In that mode Nextor sees only FAT12 partitions.
With no drive or a write-protected disk, `S` says the save failed and the
game goes on.

**The keyboard** is the machine's own: the game reads its layout out of the
BIOS at start-up, so every key is where its cap says. Where there is no `\`,
`D` does the same. The title theme plays on the PSG, and the sound effects on
the key click, as on the Spectrum's beeper.

## Controls

| Key                       | Action          |
|---------------------------|-----------------|
| cursor keys / `h j k l`   | move ◄ ▼ ▲ ► (hold to keep moving) |
| `y` `u` `b` `n`           | move diagonally |
| `>` `<` or `Enter`        | stairs down / up |
| `.` or Space              | wait a turn |
| `s`                       | search beside you for hidden traps, doors and passages |
| `R`                       | rest until healed, disturbed, or hungry |
| `_`                       | travel: pick a seen spot with the cursor, or `<` / `>` for seen stairs, and walk there |
| `K`                       | kick a locked door in (or a sink) |
| `#`                       | sit down (on a throne, see what happens) |
| `;`                       | look around the map (a cursor describes whatever it rests on) |
| `,`                       | pick up the item under you |
| `i`                       | show inventory |
| `D`                       | discoveries: which potion/scroll/ring/wand looks you have identified |
| `d`                       | drop an item (sells it in a shop; offers a corpse on an altar — or the Amulet, on the Astral Plane) |
| `w` / `W`                 | wield weapon / wear armor (a two-handed weapon and a shield exclude each other) |
| `P`                       | put on a ring or an amulet (asks which; two rings, one on each hand) |
| `T`                       | take off armour, a ring, the amulet, the blindfold or your weapon |
| `q` / `e` / `r`           | quaff a potion (or from a fountain or sink) / eat food / read scroll |
| `t`                       | throw a weapon in a direction |
| `z`                       | zap a wand (strike, freeze, burn, sleep, teleport, speed, unlock, or dig down; `.` aims at yourself) |
| `a`                       | apply a tool (unlock a door, dig through rock and walls or `>` down, call your dog, put on a blindfold, cure with a unicorn horn, flash a camera) |
| `Z`                       | cast a known spell (spends Pw) |
| `p`                       | pray to your god |
| `E`                       | engrave Elbereth (wards off monsters) — with a finger, or with a wand, whose mark may name it |
| `S`                       | save game and quit to the title |
| `?`                       | show the full command list |

Walk into a monster to attack it; walk over gold to pick it up.

![The NextHack inventory screen: a blessed +2 Excalibur (wielded), +1 dragon scale and +1 helmet (worn), the amulet versus poison on the neck and a ring of teleport control on the hand — then a battle-axe, a silver saber, a pick-axe, a magic whistle, a unicorn horn, a blindfold, a scroll of scare monster, a smoky potion still known only by its look and a two-handed sword.](docs/inventory.png)

*The inventory screen (`i`): the weapons past the long sword — the two-handed battle-axe, the silver saber and 1.7's two-handed sword — four of the tools `a` applies, an amulet versus poison and a scroll of scare monster, beside an armour set worn a piece at a time, enchantment, blessed/cursed state and everything in use flagged. A potion you have not learned yet shows only this game's look: that smoky one is a full healing, and nothing yet says so.*

## Map & item tiles

![The ten monsters 1.9 added, side by side on the two machines. Left, the Next: in a grey-brick room around the hero stand a bearded hill giant in a cyan tunic, a white unicorn with a golden horn, a brown rothe with grey horns, a quantum mechanic in a cyan coat, a lich with a gold crown and a blue robe, an orange rust monster, a bare-chested ogre with a club, a violet giant spider, a dark umber hulk with yellow eyes and a grey black pudding. Right, the same room on the 128K, in one ink per cell: the unicorn and the lich white, the rothe, the ogre and the umber hulk yellow, the mechanic and the giant cyan, the rust monster red, the spider magenta and the pudding blue.](docs/monsters.png)

*The ten monsters of 1.9 on the Next (left) and the 128K (right), each drawn twice: four bits a pixel in the Next's palettes, one ink over black on the 128K.*

The world is drawn as colourful 8×8 pixel-art tiles, not ASCII text — on the 128K,
one ink over a paper per cell, so the walls are white bricks on blue, a shop's are
yellow on red and a door is a red plank in a black arch. The tiles and
the entities they depict (the symbol in parentheses is the internal map code, kept
from the roguelike tradition):

- **Terrain:** floor (`.`), corridor (`#`), wall (`-` `|`), door (`+`),
  stairs up/down (`<` `>`), a mine entrance (`v`), altar (`_`), fountain (`{`),
  sink (`~`), throne (`\`), grave (`` ` ``), a sprung trap (`^`)
- **Items:** gold (`$`), weapon (`)`), armor (`[`), potion (`!`), food (`%`),
  scroll (`?`), ring (`=`), wand (`/`), spellbook (`&`), tool (`(`), the
  luckstone (`*`), the Amulet of Yendor (`"`)
- **Creatures:** hero and shopkeeper (`@`), rat (`r`), bat (`B`), acid blob (`a`),
  kobold (`k`), dog (`d`), snake (`S`), orc (`o`), zombie (`Z`), leprechaun (`l`),
  yellow light (`y`), homunculus (`i`), wraith (`W`), floating eye (`e`),
  troll (`T`), vampire (`V`), dragon (`D`), mimic (`m` — hidden ones wear an
  item's tile), nymph (`n`), gnome (`G`), dwarf (`h`), the high priest (`M`),
  unicorn (`u`), rothe (`q`), quantum mechanic (`Q`), rust monster (`R`),
  ogre (`O`), giant spider (`s`), umber hulk (`U`), black pudding (`P`),
  hill giant (`H`), lich (`L`), the Wizard of Yendor (`Y`)

## Technical notes

- **Display**: the Next hardware tilemap (80×32). Glyphs are built at runtime by
  expanding the game's own 1bpp font (`src/font_data.h`, see Credits) into 4bpp
  tiles; the 128K copies the same font into Bank 5 and prints from it; per-cell colour comes
  from the tilemap palette (16 ink colours over a black paper). A text colour
  uses two of its palette's sixteen entries, so the spare fourteen of one of
  them carry a second palette for monsters — the purple, pink and olive the
  first one lacks. The ULA layer is
  disabled so only the tilemap is shown. Tile data lives in Bank 5
  (`0x4000` tiles, `0x6000` tilemap) — free because the program is at `0x8000+`.
- **`int` is 16-bit** in SDCC, so values that can exceed ±32767 (gold, the turn
  counter, bit flags) need care: `long` works but is slow, and 16-bit arithmetic
  must be audited for overflow.
- **Memory / code banking**: the engine outgrew the 64 KB the Z80 sees at once, so
  it is **code-banked** — a resident half (hot code + all data + stack in
  `0x8000-0xBFF0`) plus cold code in 16 KB pages (six on each machine) swapped
  into the `0xC000` window by z88dk's `__banked` trampoline. The BFS scratch arrays live in Bank 5's
  free tail. The resident half — where every module's *data* and string literals
  land by default — is the tightest budget; read-once tables and message strings
  are const-banked next to the code that reads them to stay under it, and the
  C runtime is z88dk's without its text terminal (`-startup=31`), which the
  game never used. Data read once into somewhere that already exists is
  LZ-packed: the level templates (into the map) and the 128K's title and
  victory screens (onto the screen).

## References

- **ZX Spectrum Next dev wiki (primary reference):** <https://wiki.specnext.dev/Main_Page>
  - Memory map (default config has 512 KB RAM): <https://wiki.specnext.dev/Memory_map>
- ZX Spectrum Next — Tilemap mode: <https://www.specnext.com/tilemap-mode/>
- ZX Spectrum Next — Sprites: <https://www.specnext.com/sprites/>
- NetHack: <https://www.nethack.org/>
- z88dk: <https://github.com/z88dk/z88dk>
- ZEsarUX emulator: <https://github.com/chernandezba/zesarux>

## Credits

- **Font**: based on **Byteletter** by DamienG, from the
  [ZX Origins](https://damieng.com/zx-origins) collection — textura lowercase
  under capitals redrawn for NextHack so the status line and scroll labels read
  at a glance, with bolder punctuation for the 128K. The glyphs and the list of
  changes are in [tools/font/nexthack.txt](tools/font/nexthack.txt). The font is
  not under the GPL: its own terms (in the ZX Origins download) allow it in games
  with this credit and forbid redistributing it as a font.

## License

Copyright © 2026 Leonardo Roman da Rosa

NextHack is free software, released under the **GNU General Public License,
version 3 or (at your option) any later version** (SPDX identifier
`GPL-3.0-or-later`). The full text of GPLv3 is in [LICENSE](LICENSE); for later
versions see <https://www.gnu.org/licenses/>.

It is an independent, from-scratch engine *inspired by* NetHack's design. It
contains no NetHack source code and is **not affiliated with or endorsed by** the
NetHack DevTeam; "NetHack" is mentioned only to credit the inspiration. Because the
codebase shares no code with NetHack, NetHack's own licence (the NGPL) does not
apply to it, leaving us free to license NextHack under the GPLv3. The one part
that is not ours to license is the font, which keeps DamienG's terms (see
Credits).
