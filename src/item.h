/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Leonardo Roman da Rosa */
/* item.h - inventory and items: pick up, list, wield/wear/quaff/eat.
 * Floor items live in the terrain buffer as single chars:
 *   ')' weapon   '[' armor   '!' potion   '%' food
 *
 * The verbs that activate or consume an item (quaff/eat/read/throw/zap) are
 * defined in item_use.c, split off when item.c's bank filled, and the ones that
 * put gear on (wield/wear/put on) in item_wear.c; they are declared here all
 * the same, since that is where their callers look.
 *
 * item.c is a BANKED (cold) module with a bank of its own (banks.json), mapped
 * into the 0xC000 window on demand, so every entry point is __banked (called via
 * the
 * trampoline from resident code). Banked code may only touch RESIDENT data. */
#ifndef ITEM_H
#define ITEM_H

#include <stdint.h>

void item_reset(void) __banked;     /* empty inventory and unequip (new game)   */
int8_t eff_luck(void) __banked;     /* luck + 2 while the luckstone is carried */
void give_item(uint8_t otyp, uint8_t worn) __banked; /* class kit: add one item  */
void floor_reset(void) __banked;    /* clear loose floor items (per level entry) */
void floor_restore(void) __banked;  /* re-lay this level's stash (end of build) */
void do_pickup(void) __banked;      /* pick up the item under the hero          */
const char *floor_item_desc(void) __banked; /* describe the item under the hero */
const char *floor_item_desc_at(uint8_t x, uint8_t y) __banked; /* ...at any cell */
void show_inventory(void) __banked; /* full-screen inventory list (blocks)      */
void show_discoveries(void) __banked; /* '\': identified potion/scroll looks    */
void do_wield(void) __banked;       /* wield the first weapon                   */
void do_wear(void) __banked;        /* wear the first armor                     */
void do_quaff(void) __banked;       /* drink the first potion                   */
void do_eat(void) __banked;         /* eat the first food                       */
void do_puton(void) __banked;       /* put on a ring or an amulet (asks which)  */
uint8_t life_saved(void) __banked;  /* the amulet spends itself to save you     */
void do_takeoff(void) __banked;     /* 'T': take off one thing you have on      */
void do_read(void) __banked;        /* read the first scroll                    */
void do_throw(void) __banked;       /* throw a weapon in a chosen direction     */
void do_zap(void) __banked;         /* zap a wand (magic, ranged)               */
void do_drop(void) __banked;        /* drop an item on the floor (sells it in a shop) */

void corrode_worn(char cls) __banked; /* acid/rust corrodes the worn item       */
void corpse_drop(uint8_t x, uint8_t y, char mch) __banked; /* leave a corpse    */
void steal_item(uint8_t mi) __banked; /* the nymph lifts an item + blinks away  */
uint8_t item_scare_here(void) __banked; /* a scroll of scare monster underfoot */
void do_apply(void) __banked;           /* 'a': use a tool (item_use.c)       */
void do_engrave(void) __banked;         /* 'E': Elbereth, by finger or wand   */
void kill_tool(uint8_t x, uint8_t y, char mch) __banked;  /* a dwarf's pick, a unicorn's horn */
void drop_held(uint8_t mi) __banked;  /* a slain thief drops its stolen loot    */
void death_drop(uint8_t x, uint8_t y) __banked; /* a kill may leave random loot */
void item_spawn(uint8_t x, uint8_t y, char cls, uint8_t cursed) __banked;  /* a new one */
void altar_sense(void) __banked;      /* an altar reveals carried items' BUC    */
void ring_noticed(uint8_t rf) __banked; /* a worn ring gave itself away (RF_*)  */
uint8_t pray_uncurse(uint8_t all) __banked; /* a prayer lifts curses (worn/all) */
void    item_at_gain(uint8_t k) __banked;  /* +1 to attribute k (at_peak order), peak too */
char item_hero_floor(void) __banked;  /* the terrain under the hero, under any item:
                                       * ask it "am I on an altar?", not terrain() */

void item_save(uint8_t h) __banked; /* serialise inventory + equipment          */
void item_load(uint8_t h) __banked; /* restore them from a save file            */

#endif /* ITEM_H */
