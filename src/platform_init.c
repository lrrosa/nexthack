/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Leonardo Roman da Rosa */
/* platform_init.c - BANKED one-time display setup (runs once from main).
 * __ZXNEXT: tilemap/font/4bpp-tile/palette setup + the const-banked gfx[]
 * table. +zx: build the 27 1-bit UDGs (from udg_src[]) + clear the ULA.
 * The MSX shares the +zx half: its screen takes the same UDGs and font, and
 * msx_boot (platform_msx.c) first gives it the page-0 RAM they live in. */

#include "platform.h"
#include "font_data.h"   /* font_data[]: const in this bank, read once below */

#ifdef __ZXNEXT
#include <arch/zxn.h>

/* Banked (banks.json): one-time init runs from any bank -- it reads resident
 * data + the always-mapped Bank 5, and gfx[] and font_data[] (const-banked
 * with it) live next to their only reader. */

#define TILEDEF_BASE  0x4000u

extern const uint8_t master[16];    /* graphic-tile master palette  (platform.c) */
extern const uint8_t inkcol[16];    /* text ink colours             (platform.c) */

/* The ~3 KB graphic-tile table is read ONCE, here, by load_gfx_tiles(), so
 * it lives in this banked module's own const bank instead of resident rodata.
 * It is reachable because load_gfx_tiles() runs with the same bank mapped in.
 * Each tile: 64 pixels (8 rows x 8 cols), values are master-palette indices --
 * except the tiles tile_pal2() names (platform.h), whose values index pal2[]
 * below: draw_map gives them palette offset 3.
 * Order matches the T_* numbering starting at T_ROCK. */
const uint8_t gfx[NTILES][64] = {
  { /* T_ROCK */
    0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0 },
  { /* T_FLOOR */
    0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0, 0,0,0,1,0,0,0,0,
    0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0 },
  { /* T_WALL (brick) */
    3,3,3,3,3,3,3,1, 3,2,2,2,2,2,2,1, 3,2,2,2,2,2,2,1, 1,1,1,1,1,1,1,1,
    3,3,3,1,3,3,3,3, 2,2,2,1,2,2,2,2, 2,2,2,1,2,2,2,2, 1,1,1,1,1,1,1,1 },
  { /* T_CORR (speckled) */
    0,0,0,0,0,0,0,0, 0,0,1,0,0,0,0,0, 0,0,0,0,0,1,0,0, 0,0,0,0,0,0,0,0,
    0,1,0,0,0,0,0,0, 0,0,0,0,1,0,0,0, 0,0,0,0,0,0,0,0, 0,0,1,0,0,0,0,0 },
  { /* T_DOOR (the 128K's door in colour: a dark arched recess, two brown
     * planks with a pale grain and a dark seam, a brass ring. The old grey
     * frame and brown door sank into the shop's and the mines' browns) */
    0,0,7,6,6,7,0,0, 0,7,6,5,7,6,6,0, 0,7,6,5,7,6,6,0, 0,7,6,5,7,6,13,0,
    0,7,6,5,7,6,13,0, 0,7,6,5,7,6,6,0, 0,7,6,5,7,6,6,0, 0,7,6,5,7,6,6,0 },
  { /* T_SUP (stairs up: a bright stone ziggurat rising toward you --
     * light treads, grey risers) */
    0,0,0,3,3,0,0,0, 0,0,0,2,2,0,0,0, 0,0,3,3,3,3,0,0, 0,0,2,2,2,2,0,0,
    0,3,3,3,3,3,3,0, 0,2,2,2,2,2,2,0, 3,3,3,3,3,3,3,3, 2,2,2,2,2,2,2,2 },
  { /* T_SDOWN (stairs down: treads sinking into a dark pit -- banded like
     * T_SUP's treads/risers so it reads as STEPS, darkening with depth) */
    3,3,3,3,3,3,3,3, 2,2,2,2,2,2,2,2, 0,3,3,3,3,3,3,0, 0,1,1,1,1,1,1,0,
    0,0,2,2,2,2,0,0, 0,0,1,1,1,1,0,0, 0,0,0,1,1,0,0,0, 0,0,0,0,0,0,0,0 },
  { /* T_HERO (an armoured adventurer: helm, face, blue mail with a gold
     * belt, shield on the left arm, sword raised on the right, brown boots) */
    0,0,0,3,3,0,0,4, 0,0,3,3,3,3,0,4, 0,0,15,15,15,15,0,4, 2,0,11,11,11,11,0,4,
    2,3,11,11,11,11,15,6, 2,0,11,13,13,11,0,0, 0,0,11,0,0,11,0,0, 0,6,6,0,0,6,6,0 },
  { /* T_DOG (side view: eared head left, white eye up in the head, body,
     * two legs, thin raised tail -- matches the 128K silhouette) */
    0,0,0,0,0,0,0,0, 0,6,6,0,0,0,0,6, 6,4,6,6,0,0,0,6, 6,6,6,6,6,6,6,6,
    0,6,6,6,6,6,6,0, 0,6,0,0,0,6,0,0, 0,6,0,0,0,6,0,0, 0,0,0,0,0,0,0,0 },
  { /* T_RAT (simple solid rodent, matching the 128K glyph: ear, snout at
     * the left, tail trailing right, two stubby legs; red eye under the ear) */
    0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0, 0,2,0,0,0,0,0,0, 2,8,2,2,2,2,0,0,
    2,2,2,2,2,2,2,2, 0,2,0,0,0,2,0,0, 0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0 },
  { /* T_GOLD */
    0,0,0,0,0,0,0,0, 0,0,13,13,13,0,0,0, 0,13,14,14,14,13,0,0, 0,13,14,13,14,13,0,0,
    0,13,14,14,14,13,0,0, 0,0,13,13,13,0,0,0, 0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0 },
  { /* T_FOOD (drumstick) */
    0,0,0,0,0,0,0,0, 0,0,0,0,0,0,4,0, 0,0,0,0,0,4,4,0, 0,0,0,0,6,6,0,0,
    0,0,0,6,6,0,0,0, 0,0,8,8,6,0,0,0, 0,8,8,8,0,0,0,0, 0,0,8,0,0,0,0,0 },
  { /* T_DOLLAR (green '$', matches the status text colour) */
    0,0,0,9,0,0,0,0, 0,9,9,9,9,9,0,0, 0,9,0,9,0,0,0,0, 0,9,9,9,9,9,0,0,
    0,0,0,9,0,9,0,0, 0,9,9,9,9,9,0,0, 0,0,0,9,0,0,0,0, 0,0,0,0,0,0,0,0 },
  { /* T_WEAPON (dagger: white blade, brown hilt) */
    0,0,0,0,0,0,4,0, 0,0,0,0,0,4,4,0, 0,0,0,0,4,4,0,0, 0,0,0,4,4,0,0,0,
    0,0,6,4,4,0,0,0, 0,6,6,6,0,0,0,0, 6,6,0,6,0,0,0,0, 0,0,0,0,0,0,0,0 },
  { /* T_ARMOR (a mail shirt: sleeves, checkered links, dark belt -- the old
     * shield read as a tombstone once the 80-column mode halved its width) */
    0,0,0,0,0,0,0,0, 0,3,3,0,0,3,3,0, 2,3,2,3,2,3,2,3, 2,0,3,2,3,2,0,2,
    0,0,2,3,2,3,0,0, 0,0,1,1,1,1,0,0, 0,0,3,2,3,2,0,0, 0,0,0,0,0,0,0,0 },
  { /* T_POTION (flask with blue liquid) */
    0,0,0,3,3,0,0,0, 0,0,0,3,3,0,0,0, 0,0,3,3,3,3,0,0, 0,0,3,11,11,3,0,0,
    0,3,11,11,11,11,3,0, 0,3,11,11,11,11,3,0, 0,3,11,11,11,11,3,0, 0,0,3,3,3,3,0,0 },
  { /* T_KOBOLD (short and orange: pointed ears, snout to the left, red eye,
     * a grey spear held upright -- the old one read as a torch) */
    0,0,0,0,0,0,0,3, 0,0,0,0,0,0,0,2, 0,0,14,0,14,0,0,2, 14,14,8,14,14,0,0,2,
    0,0,14,14,14,14,14,14, 0,0,5,5,5,0,0,2, 0,0,14,0,14,0,0,2, 0,14,14,0,14,14,0,2 },
  { /* T_ORC (green brute) */
    0,0,9,9,9,9,0,0, 0,9,10,9,9,10,9,0, 0,9,9,9,9,9,9,0, 0,0,9,8,8,9,0,0,
    9,9,9,9,9,9,9,9, 0,9,9,9,9,9,9,0, 0,9,0,9,9,0,9,0, 0,9,0,0,0,0,9,0 },
  { /* T_SNAKE (an upright S: head with a yellow eye and a red tongue on top,
     * dark scales down the body, the tail flicking out at the bottom -- the
     * old coil sat on a flat base and read as a boot). PAL2: olive, NetHack's
     * brown snake, with a light belly -- no longer one of five greens */
    0,0,9,9,9,0,0,0, 13,9,9,12,9,9,0,0, 0,0,8,10,9,0,0,0, 0,0,0,9,8,10,0,0,
    0,0,0,0,10,8,9,0, 0,0,0,10,8,9,0,0, 0,0,10,8,9,0,0,0, 0,9,9,0,0,0,0,0 },
  { /* T_BAT (dark membranes, grey body, red eyes; no legs -- the old pair of
     * legs under the wings made it a crab) */
    0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0, 1,0,0,2,2,0,0,1, 1,1,0,8,8,0,1,1,
    1,1,2,2,2,2,2,1, 1,0,1,2,2,1,0,1, 0,0,0,2,2,0,0,0, 0,0,0,0,0,0,0,0 },
  { /* T_ZOMBIE (pale head, brown rags, one arm reaching left in its sleeve
     * with only the hand bare -- it was a dark-green twin of the orc) */
    0,0,0,0,3,3,0,0, 0,0,0,0,1,3,0,0, 3,6,6,6,6,6,6,0, 0,0,0,6,6,6,6,0,
    0,0,0,6,5,6,0,0, 0,0,0,5,0,5,0,0, 0,0,0,5,0,5,0,0, 0,0,5,5,0,0,5,0 },
  { /* T_SCROLL (parchment with tan rolled ends) */
    0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0, 7,4,4,4,4,4,4,7, 7,4,3,3,3,3,4,7,
    7,4,4,4,4,4,4,7, 7,4,3,3,3,3,4,7, 7,4,4,4,4,4,4,7, 0,0,0,0,0,0,0,0 },
  { /* T_RING (gold ring with a gem) */
    0,0,0,12,0,0,0,0, 0,0,13,13,13,0,0,0, 0,13,0,0,0,13,0,0, 0,13,0,0,0,13,0,0,
    0,13,0,0,0,13,0,0, 0,0,13,13,13,0,0,0, 0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0 },
  { /* T_AMULET (Amulet of Yendor: gold-set blue gem on a chain) */
    0,0,0,13,13,0,0,0, 0,0,0,13,13,0,0,0, 0,0,13,13,13,13,0,0, 0,13,11,12,11,11,13,0,
    0,13,11,11,11,11,13,0, 0,13,11,11,11,11,13,0, 0,0,13,11,11,13,0,0, 0,0,0,13,13,0,0,0 },
  { /* T_ACIDBLOB (slimy green blob with a wet highlight) */
    0,0,0,9,9,0,0,0, 0,0,9,4,9,9,0,0, 0,9,9,9,9,9,9,0, 9,9,9,9,9,9,9,9,
    9,9,10,9,9,10,9,9, 9,9,9,9,9,9,9,9, 0,9,9,9,9,9,9,0, 0,0,9,9,9,9,0,0 },
  { /* T_SHOPWALL (T_WALL brick recoloured warm: 7 tan / 6 brown / 5 dkbrown) */
    7,7,7,7,7,7,7,5, 7,6,6,6,6,6,6,5, 7,6,6,6,6,6,6,5, 5,5,5,5,5,5,5,5,
    7,7,7,5,7,7,7,7, 6,6,6,5,6,6,6,6, 6,6,6,5,6,6,6,6, 5,5,5,5,5,5,5,5 },
  { /* T_KEEPER (shopkeeper: T_HERO recoloured with an orange 14 robe) */
    0,0,0,15,15,0,0,0, 0,0,0,15,15,0,0,0, 0,0,15,15,15,15,0,0, 0,0,0,14,14,0,0,0,
    0,14,14,14,14,14,14,0, 0,0,14,14,14,14,0,0, 0,0,14,0,0,14,0,0, 0,0,14,0,0,14,0,0 },
  { /* T_LEPRECHAUN (small green sprite with a tan hat) */
    0,0,0,7,7,0,0,0, 0,0,7,7,7,7,0,0, 0,0,0,9,9,0,0,0, 0,0,9,9,9,9,0,0,
    0,9,9,9,9,9,9,0, 0,0,9,9,9,9,0,0, 0,0,9,0,0,9,0,0, 0,0,9,0,0,9,0,0 },
  { /* T_YELLOWLIGHT (an irregular spark: uneven rays around an orange core
     * -- same shape as the 128K glyph, and nothing like the gold coin) */
    13,0,0,0,13,0,0,13, 0,13,0,0,13,0,13,0, 0,0,13,13,13,13,0,0, 0,0,13,14,14,13,13,0,
    13,13,13,14,14,13,0,0, 0,0,13,13,13,13,0,0, 0,13,0,13,0,0,13,0, 13,0,0,13,0,0,0,13 },
  { /* T_TRAP (a red ^ chevron -- a sprung trap) */
    0,0,0,0,0,0,0,0, 0,0,0,8,8,0,0,0, 0,0,8,8,8,8,0,0, 0,8,8,0,0,8,8,0,
    8,8,0,0,0,0,8,8, 0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0 },
  { /* T_HOMUNCULUS (small red imp with horns and yellow eyes) */
    0,8,0,0,0,0,8,0, 0,0,8,8,8,8,0,0, 0,8,13,8,8,13,8,0, 0,0,8,8,8,8,0,0,
    0,0,0,8,8,0,0,0, 0,0,8,8,8,8,0,0, 0,0,8,0,0,8,0,0, 0,0,8,0,0,8,0,0 },
  { /* T_WRAITH (pale grey hooded wraith, dark eyes, wispy below) */
    0,0,3,3,3,3,0,0, 0,3,4,4,4,4,3,0, 0,3,4,8,8,4,3,0, 0,3,4,4,4,4,3,0,
    0,0,3,4,4,3,0,0, 0,0,3,3,3,3,0,0, 0,3,0,3,0,3,0,0, 0,0,3,0,3,0,3,0 },
  { /* T_ALTAR (a pale stone slab resting on a grey pedestal) */
    0,0,0,0,0,0,0,0, 0,4,4,4,4,4,4,0, 0,3,3,3,3,3,3,0, 0,0,2,2,2,2,0,0,
    0,0,2,2,2,2,0,0, 0,0,2,2,2,2,0,0, 0,3,3,3,3,3,3,0, 0,0,0,0,0,0,0,0 },
  { /* T_WAND (brown grip, tan shaft, glowing cyan tip) */
    0,0,0,0,0,12,12,0, 0,0,0,0,0,12,7,0, 0,0,0,0,7,7,0,0, 0,0,0,7,7,0,0,0,
    0,0,7,7,0,0,0,0, 0,7,7,0,0,0,0,0, 6,6,0,0,0,0,0,0, 6,0,0,0,0,0,0,0 },
  { /* T_FEYE (floating eye: blue orb, white sclera, cyan iris, blue pupil) */
    0,0,11,11,11,11,0,0, 0,11,4,4,4,4,11,0, 11,4,4,12,12,4,4,11,
    11,4,12,11,11,12,4,11, 11,4,12,11,11,12,4,11, 11,4,4,12,12,4,4,11,
    0,11,4,4,4,4,11,0, 0,0,11,11,11,11,0,0 },
  { /* T_BOOK (spellbook: red covers, white page edges, gold clasp) */
    0,0,0,0,0,0,0,0, 0,8,8,8,8,8,8,0, 8,4,4,4,4,4,8,13,
    8,4,4,4,4,4,8,13, 8,4,4,4,4,4,8,13, 8,4,4,4,4,4,8,13,
    0,8,8,8,8,8,8,0, 0,0,0,0,0,0,0,0 },
  { /* T_FOUNTAIN (a grey basin on a stem, brimming with cyan water) */
    0,0,0,0,0,0,0,0, 0,2,2,2,2,2,2,0, 0,2,12,12,12,12,2,0,
    0,2,12,12,12,12,2,0, 0,0,2,12,12,2,0,0, 0,0,0,2,2,0,0,0,
    0,0,0,2,2,0,0,0, 0,0,2,2,2,2,0,0 },
  { /* T_TROLL (hulking brown brute, NetHack's troll colour: red eyes, white
     * tusks, arms hanging to the knees -- no longer one of three green
     * humanoids with the orc and the zombie) */
    0,0,6,6,6,6,0,0, 0,6,8,6,6,8,6,0, 0,4,5,5,5,5,4,0, 6,6,6,6,6,6,6,6,
    6,0,6,6,6,6,0,6, 6,0,5,5,5,5,0,6, 5,0,6,0,0,6,0,5, 0,6,6,0,0,6,6,0 },
  { /* T_VAMPIRE (pale face, red eyes, white fangs, spread cape). PAL2: the
     * cape deep purple over its red lining, where it was the bat's grey */
    0,0,15,11,11,15,0,0, 0,0,13,11,11,13,0,0, 0,0,11,14,14,11,0,0, 0,2,11,11,11,11,2,0,
    2,2,13,2,2,13,2,2, 0,2,2,2,2,2,2,0, 0,2,2,0,0,2,2,0, 0,2,0,0,0,0,2,0 },
  { /* T_DRAGON (red dragon on the wing: yellow eyes, orange membranes) */
    0,0,0,8,8,0,0,0, 0,0,8,13,13,8,0,0, 8,0,8,8,8,8,0,8, 8,8,8,8,8,8,8,8,
    8,14,8,8,8,8,14,8, 0,0,8,8,8,8,0,0, 0,0,0,8,8,0,0,0, 0,0,0,0,8,0,0,0 },
  { /* T_PRIEST (the Amulet's keeper: gold mitre, red eyes, a violet robe with
     * a gold clasp and a deep hem). PAL2 -- the 128K's ink for him is
     * magenta; the red robe was the dragon's and the homunculus's colour */
    0,0,0,12,12,0,0,0, 0,0,12,12,12,12,0,0, 0,0,11,13,13,11,0,0, 0,0,11,11,11,11,0,0,
    0,3,3,3,3,3,3,0, 3,3,3,12,12,3,3,3, 0,3,3,1,1,3,3,0, 0,1,1,0,0,1,1,0 },
  { /* T_MIMIC (a revealed mimic: brown chest, yellow eyes, toothy maw) */
    0,6,6,6,6,6,6,0, 6,6,13,6,6,13,6,6, 6,6,6,6,6,6,6,6, 4,6,4,6,4,6,4,6,
    6,4,6,4,6,4,6,4, 6,6,6,6,6,6,6,6, 0,6,6,6,6,6,6,0, 0,0,0,0,0,0,0,0 },
  { /* T_MINEHOLE (a dark pit rimmed with brown earth and grey rubble) */
    0,0,6,6,6,6,0,0, 0,6,2,1,1,2,6,0, 6,2,1,0,0,1,2,6, 6,1,0,0,0,0,1,6,
    6,1,0,0,0,0,1,6, 6,2,1,0,0,1,2,6, 0,6,2,1,1,2,6,0, 0,0,6,6,6,6,0,0 },
  { /* T_GNOME (small: pointed red cap, skin face, blue smock) */
    0,0,0,8,8,0,0,0, 0,0,8,8,8,8,0,0, 0,0,15,15,15,15,0,0, 0,0,11,11,11,11,0,0,
    0,11,11,11,11,11,11,0, 0,0,11,11,11,11,0,0, 0,0,11,0,0,11,0,0, 0,0,11,0,0,11,0,0 },
  { /* T_DWARF (broad: iron helm, skin face, tan beard, brown tunic) */
    0,0,2,2,2,2,0,0, 0,2,2,2,2,2,2,0, 0,0,15,15,15,15,0,0, 0,7,7,7,7,7,7,0,
    0,6,6,6,6,6,6,0, 6,6,6,6,6,6,6,6, 0,0,6,0,0,6,0,0, 0,6,6,0,0,6,6,0 },
  { /* T_LUCKSTONE (a grey stone with a warm gleam) */
    0,0,0,0,0,0,0,0, 0,0,2,2,2,0,0,0, 0,2,3,3,2,2,0,0, 0,2,3,13,3,2,0,0,
    0,2,3,3,3,2,0,0, 0,0,2,2,2,0,0,0, 0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0 },
  { /* T_MINEWALL (rounded cobbles from the user's mock, markup rounds 2+3:
     * every stone staggered and none touching; joints are BLACK like the
     * surrounding dark, so mine rooms stop reading as boxes (his round-3
     * call); a tan fleck inside EACH big stone (the second one added where
     * he marked red). Shape identical to the 128K tile. */
    0,6,6,0,0,6,6,0, 0,6,6,6,0,6,7,6, 0,6,6,0,0,0,6,6, 0,0,0,0,0,0,0,0,
    6,0,6,6,6,0,0,6, 6,0,6,7,6,6,0,6, 6,0,0,6,6,0,0,0, 0,0,0,0,0,0,6,0 },
  { /* T_NYMPH (golden hair, fair face, a pink gown with a magenta hem, arms
     * reaching out). PAL2 -- magenta on the 128K too; green, she was the
     * leprechaun's twin */
    0,0,12,12,12,12,0,0, 0,12,11,11,11,11,12,0, 0,0,11,15,15,11,0,0, 0,0,6,6,6,6,0,0,
    0,6,6,7,7,6,6,0, 0,0,6,6,6,6,0,0, 0,0,6,5,5,6,0,0, 0,0,5,0,0,5,0,0 },
  { /* T_TOOL (1.6: a pick-axe for the whole '(' class -- a curved grey head
     * over a brown handle, upright so it never reads as the diagonal dagger) */
    0,0,3,3,3,3,0,0, 0,3,0,6,6,0,3,0, 3,0,0,6,6,0,0,3, 0,0,0,6,6,0,0,0,
    0,0,0,6,6,0,0,0, 0,0,0,6,6,0,0,0, 0,0,0,6,6,0,0,0, 0,0,0,5,5,0,0,0 },
  { /* T_SINK (1.8: a wall basin -- a grey goose-neck tap over a wide white
     * rim and a shallow bowl with a stroke of blue water, on a waste pipe.
     * Kept apart from the fountain, a grey cup of cyan water on a stem:
     * white, the tap on top, the rim across the whole cell. The first draft,
     * a kitchen cabinet with a dripping tap, did not read as a sink on the
     * Next; the water stroke and the wider pipe are the user's, from
     * sketches) */
    0,0,0,3,3,3,0,0, 0,0,0,3,0,3,0,0, 0,0,0,3,0,0,0,0, 4,4,4,4,4,4,4,4,
    3,4,11,11,11,11,4,3, 0,3,3,3,3,3,3,0, 0,0,0,3,2,0,0,0, 0,0,0,3,2,0,0,0 },
  { /* T_THRONE (1.8: a gold frame with finials round a red cushion) */
    0,13,0,13,13,0,13,0, 0,13,13,13,13,13,13,0, 0,13,8,8,8,8,13,0, 0,13,8,8,8,8,13,0,
    0,13,8,8,8,8,13,0, 13,13,13,13,13,13,13,13, 13,8,8,8,8,8,8,13, 13,0,0,0,0,0,0,13 },
  { /* T_GRAVE (1.8: a rounded grey headstone, a cross cut in it, on a
     * mound of brown earth) */
    0,0,3,3,3,3,0,0, 0,3,3,1,1,3,3,0, 0,3,1,1,1,1,3,0, 0,3,3,1,1,3,3,0,
    0,3,3,1,1,3,3,0, 0,3,3,3,3,3,3,0, 6,6,6,6,6,6,6,6, 0,5,5,5,5,5,5,0 },
  { /* T_UNICORN -- unicorn: a white horse, golden horn (1.9) */
    13,0,0,0,0,0,0,0, 0,13,4,4,0,0,0,0, 2,4,4,4,4,0,0,0, 0,0,4,4,2,0,0,0,
    0,0,4,4,4,4,4,4, 0,0,4,4,4,4,4,2, 0,0,4,0,4,0,0,4, 0,0,2,0,2,0,0,2 },
  { /* T_ROTHE -- rothe: a shaggy brown beast with horns (1.9) */
    3,0,0,0,0,0,0,3, 0,3,6,6,6,6,3,0, 0,6,8,6,6,8,6,0, 0,0,6,5,5,6,0,0,
    0,6,6,6,6,6,6,0, 6,6,6,6,6,6,6,6, 6,0,5,0,0,5,0,6, 5,0,5,0,0,5,0,5 },
  { /* T_QMECH -- quantum mechanic: a cyan lab coat (1.9) */
    0,0,1,1,1,1,0,0, 0,0,15,15,15,15,0,0, 0,0,1,15,15,1,0,0, 0,12,12,12,12,12,12,0,
    12,12,4,12,12,4,12,12, 15,0,12,12,12,12,0,15, 0,0,12,12,0,12,0,0, 0,0,1,0,0,1,0,0 },
  { /* T_RUSTMON -- rust monster: a rust-orange bug (1.9) */
    14,0,0,0,0,0,0,14, 0,14,0,0,0,0,14,0, 0,0,14,14,14,14,0,0, 0,14,8,14,14,8,14,0,
    14,14,14,14,14,14,14,14, 0,14,6,14,14,6,14,0, 14,0,14,0,0,14,0,14, 0,0,0,0,0,0,0,0 },
  { /* T_OGRE -- ogre: a bare-chested brute with a club (1.9) */
    0,0,7,7,7,0,0,0, 0,7,1,7,1,7,0,0, 0,0,7,7,7,0,5,5, 7,7,7,7,7,7,5,0,
    7,0,7,7,7,0,5,0, 0,0,5,5,5,0,0,0, 0,0,7,0,7,0,0,0, 0,7,7,0,7,7,0,0 },
  { /* T_SPIDER -- giant spider: violet, red-eyed; PAL2 (1.9) */
    0,0,0,0,0,0,0,0, 2,0,0,0,0,0,0,2, 0,2,0,3,3,0,2,0, 2,2,3,3,3,3,2,2,
    0,0,3,13,13,3,0,0, 2,2,3,3,3,3,2,2, 0,2,0,3,3,0,2,0, 2,0,0,0,0,0,0,2 },
  { /* T_UMBERHULK -- umber hulk: dark brown, four yellow eyes (1.9) */
    0,5,5,5,5,5,5,0, 5,13,5,13,13,5,13,5, 5,5,5,5,5,5,5,5, 7,0,5,5,5,5,0,7,
    0,7,5,5,5,5,7,0, 5,5,5,5,5,5,5,5, 5,0,5,0,0,5,0,5, 5,0,5,0,0,5,0,5 },
  { /* T_PUDDING -- black pudding: a dark blob (1.9) */
    0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0, 0,0,0,1,1,0,0,0, 0,0,1,1,2,1,0,0,
    0,1,1,4,1,4,1,0, 1,1,1,1,1,1,1,1, 1,1,1,1,1,1,1,1, 0,1,1,1,1,1,1,0 },
  { /* T_HILLGIANT -- hill giant: bearded, a cyan tunic (1.9) */
    0,6,6,6,6,6,6,0, 0,15,1,15,15,1,15,0, 0,15,6,6,6,6,15,0, 12,12,12,12,12,12,12,12,
    15,12,12,12,12,12,12,15, 15,0,12,12,12,12,0,15, 0,0,12,12,0,12,12,0, 0,6,6,0,0,6,6,0 },
  { /* T_LICH -- lich: a crowned skull in a blue robe (1.9) */
    0,13,0,13,13,0,13,0, 0,13,13,13,13,13,13,0, 0,3,3,3,3,3,3,0, 0,3,1,3,3,1,3,0,
    0,0,3,3,3,3,0,0, 0,11,11,3,3,11,11,0, 11,11,11,11,11,11,11,11, 11,0,11,11,11,11,0,11 },
  { /* T_WIZARD -- the Wizard of Yendor: a magenta hat with a yellow star,
     * red eyes over a white beard, a violet robe; pal2 (2.0) */
    0,0,0,0,0,5,0,0, 0,0,0,0,5,5,0,0, 0,0,0,5,12,5,0,0, 0,5,5,5,5,5,5,0,
    0,0,11,13,13,11,0,0, 0,3,14,14,14,14,3,0, 3,3,3,14,14,3,3,3, 0,2,3,3,3,3,2,0 }
};

static void pack_tile(uint8_t tilenum, const uint8_t *px)
{
    uint8_t *dst = (uint8_t *)(TILEDEF_BASE + (uint16_t)tilenum * 32);
    uint8_t i;
    for (i = 0; i < 32; i++)
        dst[i] = (uint8_t)(((px[i * 2] & 0x0F) << 4) | (px[i * 2 + 1] & 0x0F));
}

static void load_gfx_tiles(void)
{
    uint8_t i;
    for (i = 0; i < NTILES; i++)
        pack_tile((uint8_t)(T_ROCK + i), gfx[i]);
}

/* expand the 1bpp font into 4bpp text tiles 0..127: a tile id IS its code.
 * Codes 0..31 are never printed; they get blank tiles (they used to be the
 * ROM code below its font). The font is the game's own (font_data.h), not
 * the ROM's -- which also gives MAME, booting the bare .nex with no ROM font
 * at 0x3C00, readable text. */
static void tm_init_font(void)
{
    uint8_t *dst = (uint8_t *)TILEDEF_BASE;
    uint16_t c;
    uint8_t row, col, b;

    for (c = 0; c < 128; c++) {
        const uint8_t *g = font_data + ((c < 32 ? 0 : c - 32) << 3);
        for (row = 0; row < 8; row++) {
            b = (c < 32) ? 0 : g[row];
            for (col = 0; col < 4; col++) {        /* 2 pixels per byte */
                uint8_t left  = (b & 0x80) ? 1 : 0; b <<= 1;
                uint8_t right = (b & 0x80) ? 1 : 0; b <<= 1;
                *dst++ = (uint8_t)((left << 4) | right);
            }
        }
    }
}

/* The second monster palette: tilemap palette offset 3, entries 2..15 (0 is
 * black paper and 1 the dim-magenta text ink 0x82, a mid purple -- both kept
 * for the text, and both usable). The master palette has no purple, pink or
 * olive; these 14 add them, for the tiles tile_pal2() names. Only monsters:
 * one is drawn only in sight, so it never needs a dimmed twin the way a
 * remembered item or wall does (offset 1). Read once here, so it is const
 * in this bank, not resident. */
static const uint8_t pal2[14] = {
    0x41, 0xA7, 0xD3, 0xE3,   /* 2 dk purple  3 violet  4 lavender  5 magenta */
    0xF2, 0xF7,               /* 6 pink       7 light pink                    */
    0x6C, 0x90, 0xB5,         /* 8 dk olive   9 olive   10 light olive        */
    0xF9, 0xFC, 0xE0,         /* 11 skin      12 yellow 13 red                */
    0xFF, 0x49                /* 14 white     15 dark grey                    */
};

static void tm_init_palette(void)
{
    uint8_t i, o;

    /* reg 0x43: bits 5-4 = layer (11 = tilemap), bit 6 = first/second.
     * Tilemap first palette = 0b0011_0000 = 0x30 (autoinc on). */
    ZXN_WRITE_REG(0x43, 0x30);

    /* offset 0 (indices 0..15): master palette for graphic tiles, full bright */
    ZXN_WRITE_REG(0x40, 0x00);
    for (i = 0; i < 16; i++)
        ZXN_WRITE_REG(0x41, master[i]);

    /* offset 1 (indices 16..31): the master palette with every RGB channel
     * halved, for remembered, out-of-sight terrain. Half is the darkest a grey
     * can go and stay neutral on the Next's 3-3-2 colour (dimmer tints it). */
    ZXN_WRITE_REG(0x40, 16);
    for (i = 0; i < 16; i++) {
        uint8_t c = master[i];
        uint8_t r = (uint8_t)((c >> 5) & 7);
        uint8_t g = (uint8_t)((c >> 2) & 7);
        uint8_t b = (uint8_t)(c & 3);
        ZXN_WRITE_REG(0x41,
            (uint8_t)(((r >> 1) << 5) | ((g >> 1) << 2) | (b >> 1)));
    }

    /* offsets 2..15: black paper + ink colour, for coloured text */
    for (o = 2; o < 16; o++) {
        ZXN_WRITE_REG(0x40, (uint8_t)(o << 4));   /* index o*16        */
        ZXN_WRITE_REG(0x41, 0x00);                /* o*16+0 : black    */
        ZXN_WRITE_REG(0x41, inkcol[o]);           /* o*16+1 : ink      */
    }

    /* ...whose entries 2..15 the font never touches (a glyph's pixels are 0
     * or 1). Offset 3's hold the second monster palette, pal2[]. */
    ZXN_WRITE_REG(0x40, (uint8_t)(PAL2_ATTR + 2));
    for (i = 0; i < 14; i++)
        ZXN_WRITE_REG(0x41, pal2[i]);
}

void tm_init(void) __banked
{
    ZXN_WRITE_REG(0x07, 0x03);   /* 28 MHz turbo for snappy redraws         */
    ZXN_WRITE_REG(0x68, 0x80);   /* disable ULA layer: only tilemap is shown*/
    ZXN_WRITE_REG(0x4A, 0x00);   /* fallback colour = black (border area)   */
    ZXN_WRITE_REG(0x6F, 0x00);   /* tile definitions base -> 0x4000         */
    ZXN_WRITE_REG(0x6E, 0x20);   /* tilemap base          -> 0x6000         */
    /* The tilemap's transparent pixel value. NOT 0x0F (the reset value):
     * master[15] is skin, and a transparent pixel shows the black fallback,
     * so every face -- hero, keeper, vampire, priest, gnome, dwarf, nymph --
     * rendered as a black hole (the keeper had no head). Index 0 is black in
     * every palette here and so is the fallback (0x4A), so making IT the
     * transparent one changes nothing else on screen. */
    ZXN_WRITE_REG(0x4C, 0x00);
    ZXN_WRITE_REG(0x6C, 0x00);   /* default attribute                       */

    tm_init_font();
    load_gfx_tiles();
    tm_init_palette();

    ZXN_WRITE_REG(0x6B, 0xC0);   /* enable: bit7 on, bit6 80x32, attrs kept */
}

#else  /* plain ZX Spectrum 128K */

/* A good tenant for a leftover, contended bank: this module runs ONCE at boot
 * (so speed there is irrelevant), tm_init is already __banked, and its only
 * const (udg_src below) is read solely by build_udgs in this same file --
 * nothing outside reads it cross-bank. Note udg_ink, which the renderers DO
 * read everywhere, lives in the resident platform.c and is unaffected.
 * banks.json says which bank each target uses. */

/* 27 monochrome map tiles (1 byte/row, MSB = leftmost pixel), order matches
 * the T_ROCK.. numbering. Drawn for clarity at 8x8 on a single-ink cell. */
static const uint8_t udg_src[NTILES][8] = {
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 }, /* ROCK     (blank)        */
    { 0x00,0x00,0x00,0x00,0x10,0x00,0x00,0x00 }, /* FLOOR    (centre dot)   */
    { 0xFF,0x88,0x88,0xFF,0x22,0x22,0xFF,0x88 }, /* WALL     (brick)        */
    { 0x00,0x20,0x00,0x04,0x00,0x40,0x00,0x08 }, /* CORR     (speckle)      */
    { 0xC3,0x91,0x91,0x95,0x91,0x91,0x91,0x91 }, /* DOOR (an arched recess,
                                                  * a plank seam and a ring;
                                                  * black ink on red paper) */
    { 0x00,0x0F,0x08,0x38,0x20,0xE0,0x00,0x00 }, /* SUP (UNIFORM steps -- 3px
                                                  * treads, 1px risers -- up
                                                  * to a long top landing)   */
    { 0x00,0x00,0xE0,0x20,0x38,0x08,0x0F,0x00 }, /* SDOWN (the same uniform
                                                  * steps down onto a long
                                                  * bottom floor, aligned
                                                  * flush under its riser)   */
    { 0x19,0x19,0x3E,0x5A,0x18,0x18,0x24,0x66 }, /* HERO (person, raised sword: blade joins the right arm) */
    { 0x00,0x60,0xB1,0x7F,0x7E,0x24,0x24,0x00 }, /* DOG (quadruped; eye up in
                                                  * the head, thin tail up)  */
    { 0x00,0x00,0x40,0xBC,0xFF,0x44,0x00,0x00 }, /* RAT (simple solid blob:
                                                  * ear, snout left, tail
                                                  * right, two stubby legs;
                                                  * eye hole under the ear --
                                                  * safe here: the solid row
                                                  * below keeps the head one
                                                  * piece, unlike round 3)   */
    { 0x00,0x3C,0x7E,0x7E,0x7E,0x7E,0x3C,0x00 }, /* GOLD     (coin)         */
    { 0x00,0x06,0x0F,0x1E,0x3C,0x78,0x30,0x00 }, /* FOOD     (drumstick)    */
    { 0x10,0x7C,0xD6,0x70,0x1C,0xD6,0x7C,0x10 }, /* DOLLAR   ($ glyph)      */
    { 0x18,0x18,0x18,0x18,0x18,0x7E,0x18,0x18 }, /* WEAPON   (dagger)       */
    { 0x7E,0xFF,0xFF,0xFF,0x7E,0x3C,0x18,0x00 }, /* ARMOR    (shield)       */
    { 0x18,0x18,0x3C,0x7E,0x7E,0x7E,0x7E,0x3C }, /* POTION   (flask)        */
    { 0x01,0x01,0x29,0xD9,0x3F,0x39,0x29,0x6C }, /* KOBOLD (ears, snout left,
                                                  * eye hole, upright spear) */
    { 0x3C,0x7E,0x5A,0x7E,0x3C,0x3C,0x66,0x66 }, /* ORC      (brute)        */
    { 0x00,0x06,0x0B,0x19,0x98,0xD0,0x60,0x00 }, /* SNAKE (lying in a wave,
                                                  * head raised right with an
                                                  * eye hole -- the old pair
                                                  * of loops read as an 8)   */
    { 0x00,0xC3,0xE7,0xFF,0xDB,0x99,0x00,0x00 }, /* BAT  spread wings+head   */
    { 0x0C,0x04,0xFC,0x9C,0x1C,0x14,0x14,0x32 }, /* ZOMBIE (arm reaching left,
                                                  * the hand drooping, feet
                                                  * shuffling)               */
    { 0x7E,0x81,0xBD,0x81,0xBD,0x81,0xBD,0x7E }, /* SCROLL   (parchment)    */
    { 0x00,0x3C,0x42,0x42,0x42,0x42,0x3C,0x00 }, /* RING     (hollow ring)  */
    { 0x18,0x24,0x42,0x3C,0x18,0x3C,0x24,0x00 }, /* AMULET   (pendant)      */
    { 0x00,0x3C,0x7E,0xFF,0xDB,0xFF,0x7E,0x3C }, /* ACIDBLOB (blob, two eye
                                                  * holes like the Next's)  */
    { 0xFF,0xA8,0xA8,0xFF,0x2A,0x2A,0xFF,0xA8 }, /* SHOPWALL (denser brick) */
    { 0x18,0x3C,0x18,0x5A,0x18,0x18,0x24,0x42 }, /* KEEPER   (person variant)*/
    { 0x18,0x3C,0x18,0x3C,0x7E,0x18,0x24,0x42 }, /* LEPRECHAUN (sprite + hat)*/
    { 0x89,0x4A,0x3C,0x3E,0xFC,0x3C,0x52,0x91 }, /* YELLOWLIGHT (irregular
                                                  * spark; not the coin disc) */
    { 0x00,0x18,0x3C,0x66,0xC3,0x81,0x00,0x00 }, /* TRAP  (^ chevron)        */
    { 0x42,0x3C,0x5A,0x3C,0x18,0x3C,0x66,0x00 }, /* HOMUNCULUS (horned imp)  */
    { 0x3C,0x7E,0x66,0x7E,0x3C,0x3C,0x5A,0x24 }, /* WRAITH (hooded, wispy)   */
    { 0x00,0x7E,0x42,0x24,0x24,0x24,0x7E,0x00 }, /* ALTAR (serifed top bar,
                                                  * two inner legs, base)    */
    { 0x06,0x06,0x0C,0x18,0x30,0x60,0xC0,0x80 }, /* WAND  (diagonal stick)   */
    { 0x3C,0x42,0x99,0xBD,0xBD,0x99,0x42,0x3C }, /* FEYE  (lidless eye)      */
    { 0x00,0x7C,0x7E,0x46,0x46,0x7E,0x7C,0x00 }, /* BOOK  (closed covers)    */
    { 0x00,0x7E,0x42,0x7E,0x3C,0x18,0x18,0x7E }, /* FOUNTAIN (basin on a stem)*/
    { 0x3C,0x5A,0xFF,0xDB,0x3C,0x3C,0x24,0x66 }, /* TROLL   (hulking brute)  */
    { 0x3C,0x5A,0x18,0x7E,0xFF,0xDB,0x99,0x81 }, /* VAMPIRE (spread cape)    */
    { 0x18,0x99,0xDB,0xFF,0x7E,0x3C,0x18,0x08 }, /* DRAGON  (on the wing)    */
    { 0x18,0x3C,0x24,0x3C,0x7E,0xFF,0xFF,0x66 }, /* PRIEST  (mitred, robed)  */
    { 0x7E,0x5A,0xFF,0xAA,0x55,0xFF,0x7E,0x00 }, /* MIMIC   (toothy chest)   */
    { 0x3C,0x7E,0xE7,0xC3,0xC3,0xE7,0x7E,0x3C }, /* MINEHOLE (a thick rim
                                                  * round an empty pit; it
                                                  * was FEYE's bitmap exactly,
                                                  * told apart by ink alone) */
    { 0x08,0x1C,0x3C,0x18,0x3C,0x18,0x24,0x24 }, /* GNOME   (pointy cap)     */
    { 0x3C,0x7E,0x3C,0x7E,0x5A,0x7E,0x24,0x66 }, /* DWARF   (helm + beard)   */
    { 0x00,0x38,0x7C,0x74,0x7C,0x38,0x00,0x00 }, /* LUCKSTONE (gleaming rock)*/
    { 0x66,0x77,0x63,0x00,0xB9,0xBD,0x98,0x02 }, /* MINEWALL (rounded cobbles
                                                  * from the user's mock,
                                                  * round-2 markup applied --
                                                  * see the Next gfx entry)   */
    { 0x3C,0x7E,0x5A,0x3C,0x7E,0x3C,0x3C,0x24 }, /* NYMPH (haired face, gown,
                                                  * arms out for your pack)  */
    { 0x3C,0x5A,0x99,0x18,0x18,0x18,0x18,0x18 }, /* TOOL (a pick-axe: curved
                                                  * head, upright handle)    */
    { 0x1C,0x14,0x10,0xFF,0xC3,0x7E,0x18,0x18 }, /* SINK (a goose-neck tap over
                                                  * a basin, a short black
                                                  * stroke of water in it, on
                                                  * a pipe)                   */
    { 0x5A,0x7E,0x42,0x42,0x42,0xFF,0x81,0x81 }, /* THRONE (a framed seat: the
                                                  * red paper is the cushion) */
    { 0x3C,0x66,0x42,0x66,0x66,0x7E,0xFF,0x7E }, /* GRAVE (headstone, a cross
                                                  * cut through, on a mound)  */
    /* the 1.9 monsters */
    { 0x80,0x70,0xF8,0x38,0x3F,0x3F,0x29,0x29 }, /* UNICORN */
    { 0x81,0x7E,0x5A,0x3C,0x7E,0xFF,0xA5,0xA5 }, /* ROTHE */
    { 0x3C,0x24,0x3C,0x7E,0xDB,0xBD,0x34,0x24 }, /* QMECH */
    { 0x81,0x42,0x3C,0x5A,0xFF,0x7E,0xA5,0x00 }, /* RUSTMON */
    { 0x38,0x54,0x3B,0xFC,0xBA,0x38,0x28,0x6C }, /* OGRE */
    { 0x81,0x5A,0x3C,0xE7,0x3C,0x5A,0x99,0x18 }, /* SPIDER */
    { 0x7E,0xA5,0xFF,0xBD,0x42,0xFF,0xA5,0xA5 }, /* UMBERHULK */
    { 0x00,0x00,0x18,0x3C,0x6A,0xFF,0xFF,0x7E }, /* PUDDING */
    { 0x7E,0x5A,0x7E,0xFF,0xFF,0xBD,0x36,0x66 }, /* HILLGIANT */
    { 0x5A,0x7E,0x7E,0x5A,0x3C,0x66,0xFF,0xBD }, /* LICH */
    { 0x04,0x0C,0x1C,0x7E,0x24,0x3C,0x7E,0xFF }  /* WIZARD (2.0: a pointed hat
                                                  * with a brim, a face, a
                                                  * robe to the floor)       */
};

/* Copy the hand-drawn tiles into udg_bitmap[] (Bank 5, see platform.h) that the
 * resident blits read; this bank's const udg_src is reachable here in place.
 * udg_bitmap is a flat pointer, so index it tile*8 + row. */
static void build_udgs(void)
{
    uint8_t t, row;
    for (t = 0; t < NTILES; t++)
        for (row = 0; row < 8; row++)
            udg_bitmap[(uint16_t)t * 8 + row] = udg_src[t][row];

    /* the mirrored companions (hero/dog/rat walking right): bit-reversed
     * copies at ids 193..195 -- see platform.h for why they sit past the
     * id range that inv[] blocks */
    {
        static const uint8_t msrc[3] = { T_HERO - T_ROCK, T_DOG - T_ROCK,
                                         T_RAT - T_ROCK };
        uint8_t k, j;
        for (k = 0; k < 3; k++)
            for (row = 0; row < 8; row++) {
                uint8_t b = udg_src[msrc[k]][row], m = 0;
                for (j = 0; j < 8; j++) { m = (uint8_t)((m << 1) | (b & 1)); b >>= 1; }
                udg_bitmap[(uint16_t)(T_HERO_R - T_ROCK + k) * 8 + row] = m;
            }
    }
}

void tm_init(void) __banked
{
    uint16_t i;
#ifdef __MSX__
    msx_boot();     /* page 0 -> RAM (udg_bitmap and font_ram are there), SCREEN 2 */
#endif
    build_udgs();   /* reads udg_src[] (this bank), fills resident udg_bitmap[] */
    for (i = 0; i < 96 * 8; i++)          /* the font, where putcell reads it */
        font_ram[i] = font_data[i];
    tm_cls();       /* blank the ULA screen (resident leaf) */
}

#endif  /* __ZXNEXT */
