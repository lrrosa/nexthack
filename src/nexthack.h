/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Leonardo Roman da Rosa */
/* nexthack.h - entry points into the game module (nexthack.c).
 *
 * nexthack.c holds the shared game-state globals (resident DATA) and the game
 * logic: rendering, the turn step and the screens; level orchestration is in
 * nexthack_lvl.c, save/restore in save.c and the map cursor in farlook.c,
 * whose entry points are declared here too. All of that CODE is banked (see banks.json); only main() stays
 * resident (mainentry.c). The functions main() calls are therefore __banked,
 * reached through the trampoline. Their inner loops touch only resident leaves
 * (terrain/tile_for/FOV in level.c, the platform primitives) and resident DATA,
 * so the per-cell work pays no trampoline cost -- only the once-per-turn entry
 * call does. */
#ifndef NEXTHACK_H
#define NEXTHACK_H

void title_screen(void)   __banked;
int  load_game(void)      __banked;
void load_resume(void)    __banked;   /* after load_game: the level, the dog (save.c) */
int  save_game(void)      __banked;
void build_level(void)    __banked;
void new_game(uint8_t reseed) __banked;   /* 0: keep the world the title seeded */
void victory_screen(void) __banked;
void score_screen(uint8_t victory) __banked;  /* death/win summary + hi-score */
void draw_help(void)      __banked;
void show_help(void)      __banked;   /* '?' key screen (128K); no-op on the Next */
void draw_status(void)    __banked;
void draw_map(void)       __banked;
void upkeep(void)         __banked;
void try_move(int dx, int dy) __banked;
void go_down(void)        __banked;
void go_up(void)          __banked;
void do_pray(void)        __banked;
void do_search(void)      __banked;
uint8_t trap_detect(void) __banked;   /* every hidden trap on the level, shown */
uint8_t dig_start(uint8_t x, uint8_t y) __banked;   /* 'a' a pick-axe: rest_step digs
                                        * (x,y) -- the hero's cell is down; 1 = it
                                        * carries on an interrupted hole */
uint8_t rest_step(void)   __banked;   /* 'R': 1 = spend another resting turn */
void    travel_start(void) __banked;  /* '_': pick a spot (travel.c), then ...  */
uint8_t travel_step(void) __banked;   /* ... rest_step walks a step a turn      */
uint8_t door_locked(uint8_t x, uint8_t y) __banked;  /* a '+' that won't open */
uint8_t door_unlock(uint8_t x, uint8_t y) __banked;  /* 1 = it was locked, now open */
uint16_t door_hash(uint8_t x, uint8_t y) __banked;   /* a door's side hash: (h & 3) == 0
                                        * locked, (h & 7) == 2 secret -- never both */
void do_kick(void)        __banked;   /* 'K': boot the locked door open   */

/* farlook.c is RESIDENT on the 128K and banked on the Next (banks.json), as
 * wizard.c is: the 128K's resident half had room while its BANK_6 -- the
 * chase AI's uncontended bank -- was down to 91 B. FARLOOK_ENTRY is what its
 * entry points are on each, so the two callers are written once for both. */
#ifdef __ZXNEXT
#define FARLOOK_ENTRY __banked
#else
#define FARLOOK_ENTRY
#endif
void do_farlook(void)     FARLOOK_ENTRY;   /* ';': inspect any visible/remembered cell */
uint8_t cursor_pick(uint8_t look, uint8_t *px, uint8_t *py) FARLOOK_ENTRY;
                                      /* farlook.c: a cell picked on the map;
                                       * returns the key that ended it */
#define CUR_PICKED(k) ((k) == 13 || (k) == '.' || (k) == ',')  /* that key chose */
void hero_teleport(void)  __banked;   /* every teleport of the hero comes here  */
void traps_reset(void)    __banked;   /* clear the per-visit sprung-trap set */

/* The trap kinds. trap_type (nexthack.c) hashes one per trap cell -- `% NTRAP`
 * of a side hash, so the order is part of every world: append, never insert
 * -- and trap_spring (trap.c) fires it. The first five are 1.0's; the rest
 * came 2026-12, which moved every trap cell's kind once (never a placement). */
enum { TT_DOOR, TT_DART, TT_GAS, TT_TELE, TT_RUST,
       TT_ARROW, TT_SQUEAK, TT_MAGIC, TT_LEVTEL, TT_FIRE, NTRAP };
void trap_spring(uint8_t t) __banked; /* trap.c: what a sprung trap does */

#endif /* NEXTHACK_H */
