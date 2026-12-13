/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Leonardo Roman da Rosa */
/* platform.h - hardware layer: display, tile/font graphics, text/messages and
 * keyboard. Three targets share this API: the ZX Spectrum Next (+zxn, hardware
 * tilemap, __ZXNEXT), the plain ZX Spectrum 128K (+zx, ULA + 1-bit UDGs) and
 * the MSX1 (+msx, __MSX__: SCREEN 2 drawn cell by cell as the 128K draws the
 * ULA, platform_msx.c). The MSX takes every narrow-screen #else the 128K does.
 * Nothing game-specific lives here. */
#ifndef PLATFORM_H
#define PLATFORM_H

#include <stdint.h>
#ifdef __ZXNEXT
#include <arch/zxn.h>     /* ZXN_WRITE_REG / ZXN_READ_REG, zx_border */
#elif !defined(__MSX__)
#include <arch/zx.h>      /* ULA: zx_border, screen/attr address helpers (+zx) */
#endif
#ifndef __MSX__
#include <input.h>        /* in_inkey, in_wait_nokey, in_pause       */
#endif
#include "memmap.h"       /* where the fixed buffers and sysvars are */

/* ---- colour offsets (0..15): low 3 bits = hue, +8 = bright ---- */
#define C_BLACK   0
#define C_BLUE    1
#define C_RED     2
#define C_MAGENTA 3
#define C_GREEN   4
#define C_CYAN    5
#define C_YELLOW  6
#define C_WHITE   7
#define C_BRIGHT  8

/* ---- graphic tile numbers (past the 128 font tiles) ---- */
#define T_ROCK   128
#define T_FLOOR  129
#define T_WALL   130
#define T_CORR   131
#define T_DOOR   132
#define T_SUP    133
#define T_SDOWN  134
#define T_HERO   135
#define T_DOG    136
#define T_RAT    137
#define T_GOLD   138
#define T_FOOD   139
#define T_DOLLAR 140
#define T_WEAPON 141
#define T_ARMOR  142
#define T_POTION 143
#define T_KOBOLD 144
#define T_ORC    145
#define T_SNAKE  146
#define T_BAT    147
#define T_ZOMBIE 148
#define T_SCROLL 149
#define T_RING   150
#define T_AMULET 151
#define T_ACIDBLOB 152
#define T_SHOPWALL 153   /* a shop's walls: warm tan/brown bricks (vs grey T_WALL) */
#define T_KEEPER   154   /* the shopkeeper: orange robe, distinct from the blue hero */
#define T_LEPRECHAUN  155  /* small green humanoid; steals gold and flees */
#define T_YELLOWLIGHT 156  /* glowing orb; blinds on contact              */
#define T_TRAP        157  /* a sprung trap (revealed after you step on it) */
#define T_HOMUNCULUS  158  /* small imp; its bite puts you to sleep         */
#define T_WRAITH      159  /* pale wraith; drains your life force           */
#define T_ALTAR       160  /* a stone altar; step on it to reveal item BUC  */
#define T_WAND        161  /* a wand (zappable magic item, class '/')        */
#define T_FEYE        162  /* floating eye: hit it and its gaze freezes you  */
#define T_BOOK        163  /* a spellbook (class '&': 'r' learns, 'Z' casts) */
#define T_FOUNTAIN    164  /* a fountain ('{'): 'q' on it to drink or dip     */
#define T_TROLL       165  /* hulking regenerator of the deeper levels       */
#define T_VAMPIRE     166  /* caped drainer of life (the wraith's big kin)   */
#define T_DRAGON      167  /* the deep dungeon's apex: hits like a furnace   */
#define T_PRIEST      168  /* the high priest guarding the Amulet (Dlvl 50)  */
#define T_MIMIC       169  /* a revealed mimic (hidden ones wear T_POTION)   */
#define T_MINEHOLE    170  /* the mine entrance 'v' on MINES_ENTR_DLVL        */
#define T_GNOME       171  /* mines native: small and quick                   */
#define T_DWARF       172  /* mines native: bearded, hits like his pick       */
#define T_LUCKSTONE   173  /* the mines' prize ('*' at the bottom)            */
#define T_MINEWALL    174  /* mines walls: hewn brown rock (vs built brick)   */
#define T_NYMPH       175  /* the nymph: steals an item and blinks away       */
#define T_TOOL        176  /* a tool ('(', 1.6): a pick-axe for the class     */
#define T_SINK        177  /* a kitchen sink (1.8): 'q' sips, 'K' kicks       */
#define T_THRONE      178  /* a throne (1.8): '#' sits                        */
#define T_GRAVE       179  /* a grave (1.8): a headstone; a pick-axe digs it   */
/* the 1.9 monsters, one tile each */
#define T_UNICORN     180  /* unicorn: a white horse, golden horn (1.9) */
#define T_ROTHE       181  /* rothe: a shaggy brown beast with horns (1.9) */
#define T_QMECH       182  /* quantum mechanic: a cyan lab coat (1.9) */
#define T_RUSTMON     183  /* rust monster: a rust-orange bug (1.9) */
#define T_OGRE        184  /* ogre: a bare-chested brute with a club (1.9) */
#define T_SPIDER      185  /* giant spider: violet, red-eyed; PAL2 (1.9) */
#define T_UMBERHULK   186  /* umber hulk: dark brown, four yellow eyes (1.9) */
#define T_PUDDING     187  /* black pudding: a dark blob (1.9) */
#define T_HILLGIANT   188  /* hill giant: bearded, a cyan tunic (1.9) */
#define T_LICH        189  /* lich: a crowned skull in a blue robe (1.9) */
#define T_WIZARD      190  /* the Wizard of Yendor: a starred hat, a violet
                            * robe; PAL2 (2.0) */

#define NTILES   63      /* T_ROCK..T_WIZARD: the graphic tiles.
                          * 128K: udg_bitmap (0x6680, 8 B/tile) may run to
                          * 0x6888 -- ids up to 192 -- where the mirrored annex
                          * (193..195) begins; inv[] moved out of 0x6800 in 1.6
                          * to make that room. The Next's tile defs end at
                          * 0x4000 + (128 + NTILES) * 32, below inv[] at 0x5800:
                          * 0x57E0 since 2.0, so one tile more fits there. */

/* The Next's second monster palette: tiles drawn with tilemap attribute
 * PAL2_ATTR (palette offset 3) take their colours from pal2[] in
 * platform_init.c -- purple, pink and olive, which the master palette lacks.
 * Monsters only, so draw_map tests this where it draws one (a monster is
 * never drawn dimmed). The 128K's 1-bit tiles take their inks as before. */
#define PAL2_ATTR 0x30
#define tile_pal2(t) ((t) == T_SNAKE || (t) == T_VAMPIRE || \
                      (t) == T_PRIEST || (t) == T_NYMPH || (t) == T_SPIDER || \
                      (t) == T_WIZARD)

/* display dimensions (characters) */
#ifdef __ZXNEXT
#define TM_W 80          /* Next hardware tilemap 80x32 */
#define TM_H 32
#else
#define TM_W 32          /* ULA 256x192 = 32x24 */
#define TM_H 24
#endif

/* one-time display setup (banked; runs once from main) */
void tm_init(void) __banked;

/* drawing */
void    putcell(uint8_t x, uint8_t y, uint8_t ch, uint8_t coff);   /* a font_data glyph */
void    puttile(uint8_t x, uint8_t y, uint8_t tile);               /* graphic/UDG tile */
#ifdef __ZXNEXT
uint8_t *tm_cell_ptr(uint8_t x, uint8_t y);   /* address of a tilemap cell (Next) */
#else
void    puttile_attr(uint8_t x, uint8_t y, uint8_t tile, uint8_t attr); /* UDG + explicit attr */
/* 1-bit map-tile shapes + their base inks, built from udg_src[] at startup.
 * udg_bitmap lives in Bank 5 (0x6680, after the status shadow), which the CPU
 * always sees at 0x4000-0x7FFF on the 128K -- so the resident blits read it in
 * place while it costs 0 resident BSS (232 B reclaimed). Keep 0x6680 clear of
 * VIEW_SHADOW (0x6000), SSHADOW (0x6600) and the BFS scratch (0x7400). SDCC
 * rejects a cast to a pointer-to-array, so it is a flat pointer indexed
 * udg_bitmap[tile*8 + row] (the asm blits use the same base + index*8). */
#define udg_bitmap ((uint8_t *)MM_UDG_BITMAP)
/* The game's font (font_data.h: codes 32..127, 8 B each), copied here by
 * tm_init and read by putcell (puttile_asm.asm: FONT_RAM, which must agree)
 * in place of the ROM's at 0x3D00. 0x5D00-0x5FFF is the BASIC loader's
 * workspace while the tape loads and nobody's once the game runs: the 48K
 * ROM's IM1 keeps to the system variables below 0x5CB6, the game never
 * returns to BASIC or prints through RST 16, and esxDOS works in its own RAM
 * (proven by a save and restore leaving the copy intact). Ends exactly where
 * VIEW_SHADOW begins. */
#define font_ram ((uint8_t *)MM_FONT_RAM)
extern const uint8_t udg_ink[NTILES];
/* Mirrored companions (hero/dog/rat facing RIGHT): bit-reversed copies built
 * by build_udgs at startup. Their ids are NOT consecutive with the base tiles:
 * they sit at 0x6888..0x68A0 (ids 193..195), reached by the same
 * 0x6680+(id-128)*8 formula, ending exactly at fov_pool. Ids 176..192 below
 * them are the base tiles' room to grow (inv[] used to block them at 0x6800).
 * Never index udg_ink[] with these ids (compute the attr from the base tile,
 * as the renderer's face_tile callers do). */
#define T_HERO_R 193
#define T_DOG_R  194
#define T_RAT_R  195
#endif
uint8_t print_str(uint8_t x, uint8_t y, const char *s, uint8_t coff);
                     /* it expands the packed literals of tools/txtpack.py */
extern uint8_t print_lim;   /* the column the NEXT print_str stops short of; 0 = the edge */
uint8_t put_uint(uint8_t x, uint8_t y, uint16_t v, uint8_t coff);
void    clear_line(uint8_t y, uint8_t coff);
void    tm_cls(void);

/* message line (row 0) helpers */
void msg(const char *s);
void msg2(const char *a, const char *b, const char *c);
void msg_num(const char *a, uint16_t n, const char *c);
void msg_more(const char *s);   /* s (0: the line as it is) + --More--, a key */
void lz_expand(const uint8_t *in, char *out, uint16_t size);  /* tools/lztmpl.py's format */

/* keyboard: returns the key currently held (does not wait for release) */
int getkey(void);
/* getkey with typematic repeat: a fresh press acts at once, a held key repeats
 * after a beat -- the turn loop's read, so a tap is exactly one step */
int getkey_rpt(void);
/* slow getkey_rpt's held repeat while a modal cursor is up (farlook); pass 0
 * to restore the walk pace. No-op on the 128K, whose pace already fits. */
void key_rpt_slow(uint8_t on);
/* The two raw reads under those, and what the game calls instead of input.h,
 * which only z88dk's ZX libraries have: key_poll is the key down now (0 for
 * none), key_wait_up waits until every key is up. Both ZX targets take them
 * from the library as they are; the MSX scans its own matrix. */
#ifdef __MSX__
int  msx_inkey(void);
void msx_wait_nokey(void);
#define key_poll()    msx_inkey()
#define key_wait_up() msx_wait_nokey()
#else
#define key_poll()    in_inkey()
#define key_wait_up() in_wait_nokey()
#endif

/* ---- the ROM's frame interrupt ----
 * Its IM1 handler counts frames in FRAMES and latches each new key press in
 * FLAGS bit 5 (MM_FRAMES, MM_FLAGS). The 128K always takes it; the bare .nex
 * runs with interrupts off, so there neither ever moves and whoever times by
 * the clock also counts polls (RPT_GUARD). The MSX's handler is our own
 * (platform_msx.c) and does both, in JIFFY and a page-0 byte. Read them
 * through these names, not by address. */
#define frame_clock       (*(volatile uint8_t  *)MM_FRAMES)       /* low byte  */
#define frame_clock16     (*(volatile uint16_t *)MM_FRAMES)       /* low word  */
#define frame_clock_hi    (*((volatile uint8_t *)MM_FRAMES + 2))  /* top byte  */
#define key_latched()     (*(volatile uint8_t *)MM_FLAGS & 0x20)
#define key_latch_clear() (*(volatile uint8_t *)MM_FLAGS &= (uint8_t)~0x20)

#ifdef __MSX__
/* ---- the MSX's own (platform_msx.c) ---- */
#define zx_border(c)  ((void)0)   /* the backdrop is set once, black, at boot */
void msx_boot(void);              /* page 0 -> RAM with our interrupt handler,
                                   * then SCREEN 2; from tm_init, before
                                   * anything touches a page-0 buffer */
/* ---- keyboard_msx.c ---- */
void kb_build(uint8_t *k) __banked;   /* the machine's layout, from its BIOS:
                                   * 88 keys plain then shifted (176 B), for
                                   * MM_KEYS; while the BIOS is in page 0 */
void vdp_cls(void);               /* every cell blank, black on black */
void msx_blank(uint8_t x, uint8_t y, uint8_t n, uint8_t coff);
                                  /* n blank cells from (x, y), streamed:
                                   * clear_line and the message padding */
void tx_index(void);              /* platform.c: where each dictionary entry
                                   * begins, for tx_entry (MM_TX_PTR/LEN) */
/* A SCREEN 2 picture (tools/png2sc2.py): 6144 pattern bytes and 6144 colour
 * bytes in the cell-by-cell layout the renderer keeps. Called from the bank
 * the picture lives in (title_sc2.c), which stays mapped while this runs. */
void sc2_show(const uint8_t *pat, const uint8_t *col);
#endif

/* ---- save-file I/O via NextZXOS/esxDOS ---- */
#define FILE_ERR 0xFF                        /* handle returned on failure */
uint8_t file_create(const char *name);       /* create/truncate for writing */
uint8_t file_open(const char *name);         /* open an existing file to read */
void    file_write(uint8_t h, const void *src, uint16_t n);
uint16_t file_read(uint8_t h, void *dst, uint16_t n);   /* bytes actually read */
void    file_close(uint8_t h);
void    file_remove(const char *name);
/* What the writes did, for save.c: file_bad latches a short write or a failed
 * close; file_len and file_sum count and add up every byte written. The
 * caller zeroes all three before it starts. file_len counts every byte read
 * too, so a load zeroes it and compares. */
extern uint8_t  file_bad;
extern uint16_t file_len, file_sum;

#endif /* PLATFORM_H */
