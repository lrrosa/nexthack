/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Leonardo Roman da Rosa */
/* memmap.h - every address the game chose itself instead of letting the
 * linker choose: the big buffers it keeps outside the resident half, and the
 * system variables it reads. One table per target, and nothing else.
 *
 * Why a table: both ZX targets park ~7 KB of scratch and pools in the free
 * tail of Bank 5 (0x4000-0x7FFF, always mapped, untouched by code banking),
 * each at a hand-picked address, so they cost no resident bytes. Those
 * addresses were written where each buffer is used, in eight files; a third
 * target lays the same buffers out somewhere else entirely, so they are
 * gathered here and each user keeps only its typed view, e.g.
 *     #define dist ((uint8_t *)MM_DIST)
 * The views stay in their modules on purpose: a header that defined `dist`
 * or `seen` for everyone would rewrite every local of that name.
 *
 * The values are bare numbers, with no suffix and no cast, because the
 * hand-written Z80 reads them too: inline asm in a .c goes through the
 * preprocessor (FL_DIST equ MM_DIST). The .asm files do not, so
 * puttile_asm.asm repeats its three (UDG_BITMAP, FONT_RAM, DM_CTAB) as equs
 * and tools/bankmap.py reports any that disagrees with this table.
 *
 * tools/bankmap.py reads this file to draw Bank 5 and find overlaps, one
 * `#define MM_<name> <value>` a line inside its target's block, the value
 * hex or another MM_ name: keep that shape. It does not know a size --
 * those come from the constants (MAXINV, FOV_SLOTS, DUG_MAX, BFSQ_SIZE) --
 * so after moving or growing anything here, run it. Where each one sits,
 * and why there, is told beside its user. */
#ifndef MEMMAP_H
#define MEMMAP_H

#if defined(__ZXNEXT)
/* ---- ZX Spectrum Next. Bank 5: tile definitions from 0x4000, NextZXOS
 * system variables from 0x5C00, the 80x32 tilemap 0x6000-0x73FF. ---- */
#define MM_INV          0x5800  /* inv[] (item_int.h): the tile defs' tail   */
#define MM_DIST         0x7400  /* dist[] (monster_ai.c): the BFS field      */
#define MM_BFSQ         0x7A90  /* bfsq[] (monster_ai.c): the BFS ring       */
#define MM_SEEN         MM_DIST /* secret.c's labels borrow dist[]           */
#define MM_RING         MM_BFSQ /* and its ring bfsq[]                       */
#define MM_DUG_POOL     0x7C90  /* dug_pool (levelfov.c): the dug cells      */
#define MM_FRAMES       0x5C78  /* FRAMES: the ROM's 50 Hz count, 3 bytes    */
#define MM_FLAGS        0x5C3B  /* FLAGS: bit 5 latches a new key press      */

#elif defined(__SPECTRUM)
/* ---- ZX Spectrum 128K. Bank 5: the ULA screen 0x4000-0x5AFF, the 48K
 * system variables to 0x5CB5, then everything below is ours. ---- */
#define MM_FONT_RAM     0x5D00  /* font_ram (platform.h): the game's font    */
#define MM_VIEW_SHADOW  0x6000  /* VIEW_SHADOW (nexthack.c): the map on show */
#define MM_SSHADOW      0x6600  /* SSHADOW (nexthack.c): the status rows     */
#define MM_UDG_BITMAP   0x6680  /* udg_bitmap (platform.h): the tile shapes  */
#define MM_FOV_POOL     0x68A0  /* fov_pool (levelfov.c): the fog of war     */
#define MM_PREV_VIS     0x7280  /* PREV_VIS (nexthack.c): the vis on show    */
#define MM_INV          0x7360  /* inv[] (item_int.h)                        */
#define MM_DIST         0x7400  /* dist[] (monster_ai.c): the BFS field      */
#define MM_LW_RING      0x7400  /* secret.c's Z80 ring: byte planes at 0x7400
                                 * and 0x7500, over dist[] -- page-aligned   */
#define MM_SEEN         0x7600  /* secret.c's labels, after the ring         */
#define MM_BFSQ         0x7A90  /* bfsq[] (monster_ai.c): the BFS ring       */
#define MM_DUG_POOL     0x7C90  /* dug_pool (levelfov.c): the dug cells      */
#define MM_MON_MAP      0x7E18  /* MON_MAP (nexthack.c): drawn monsters      */
#define MM_DM_CTAB      0x7F80  /* DM_CTAB (nexthack.c): dm_row's char->tile,
                                 * 128-aligned                               */
#define MM_FRAMES       0x5C78  /* FRAMES: the ROM's 50 Hz count, 3 bytes    */
#define MM_FLAGS        0x5C3B  /* FLAGS: bit 5 latches a new key press      */

#elif defined(__MSX__)
/* ---- MSX1, 64 KB. Page 0 (0x0000-0x3FFF) is RAM while the game runs
 * (platform_msx.c switches it from the BIOS at boot; 0x0000-0x00FF keep the
 * restart vectors, our interrupt handler's jump at 0x0038). The 128K's
 * Bank-5 tenants keep their layout here, every one 0x5B00 lower -- a
 * multiple of 256, so the page-aligned ring planes and the 128-aligned
 * DM_CTAB stay aligned -- which puts them at 0x0200-0x24FF. ---- */
#define MM_FLAGS        0x0100  /* our interrupt handler's key latch: bit 5
                                 * a new press, as the Spectrum's FLAGS;
                                 * bit 0 its own "a key was down"           */
#define MM_FONT_RAM     0x0200  /* font_ram: the font, as on the 128K        */
#define MM_VIEW_SHADOW  0x0500  /* VIEW_SHADOW (nexthack.c)                  */
#define MM_SSHADOW      0x0B00  /* SSHADOW (nexthack.c)                      */
#define MM_UDG_BITMAP   0x0B80  /* udg_bitmap: the tile shapes               */
#define MM_FOV_POOL     0x0DA0  /* fov_pool (levelfov.c)                     */
#define MM_PREV_VIS     0x1780  /* PREV_VIS (nexthack.c)                     */
#define MM_INV          0x1860  /* inv[] (item_int.h)                        */
#define MM_DIST         0x1900  /* dist[] (monster_ai.c)                     */
#define MM_LW_RING      0x1900  /* secret.c's Z80 ring, page-aligned         */
#define MM_SEEN         0x1B00  /* secret.c's labels                         */
#define MM_BFSQ         0x1F90  /* bfsq[] (monster_ai.c)                     */
#define MM_DUG_POOL     0x2190  /* dug_pool (levelfov.c)                     */
#define MM_MON_MAP      0x2318  /* MON_MAP (nexthack.c)                      */
#define MM_DM_CTAB      0x2480  /* DM_CTAB (nexthack.c), 128-aligned         */
#define MM_ATTR_COL     0x2500  /* platform_msx.c: a Spectrum attribute byte
                                 * -> its SCREEN 2 colour byte, 128 entries  */
#define MM_BFX          0x2580  /* sfx.c: the effect being played, rescaled
                                 * for the MSX's M1 waits (128 B)           */
#define MM_KEYS         0x2600  /* platform_msx.c: what each of the 88 keys
                                 * types, plain then with SHIFT (176 B), as
                                 * the machine's own BIOS decodes it         */
#define MM_TX_PTR       0x2700  /* platform.c: where each text-dictionary
                                 * entry begins (128 words), built at boot   */
#define MM_TX_LEN       0x2800  /* ... and its length (128 B)                */
                                /* 0x2880-0x3FFF: free (6016 B)              */
#define MM_FRAMES       0xFC9E  /* JIFFY: the frame count our handler keeps,
                                 * as the BIOS's does (60 or 50 Hz)          */

#else
#error "memmap.h: no memory map for this target"
#endif

#endif /* MEMMAP_H */
