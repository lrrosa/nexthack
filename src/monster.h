/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Leonardo Roman da Rosa */
/* monster.h - monsters: spawning, chase AI and combat.
 * Monsters are kept in parallel arrays (not in the terrain buffer) so they
 * can move and carry HP independently of what is drawn.
 *
 * The module is split for code banking: monster.c is the RESIDENT half (the
 * monster arrays + the small per-monster lookups the renderer calls every
 * cell: monster_at/mon_find/mon_name/mon_tile/pick_mon). monster_ai.c is the
 * BANKED half (BFS chase, combat, spawning, persistence) -- its entry points
 * are __banked; it reaches the resident lookups by direct (resident) calls. */
#ifndef MONSTER_H
#define MONSTER_H

#include <stdint.h>

#define MAXMON 10         /* the level's own spawns first (at most 8, which the uint8_t
                          * mon_dead can track), then the keeper, the pet, followers,
                          * wanderers and summons -- see m_track for which is which */
#define MON_KEEPER '@'   /* the shopkeeper (drawn as the hero tile, stationary) */
#define CLIMB_POOL 15    /* with the Amulet the pool runs this many floors deeper
                          * (pick_mon). A costume change, not a difficulty:
                          * the bite keys off the real depth, so balance.py
                          * finds it worth under 1.5 points of wins (2.0). */

extern uint8_t mcount;
extern uint8_t m_x[], m_y[], m_alive[], m_hp[];
extern uint8_t m_sleep[];    /* >0 = asleep: 255 sleeps until disturbed (spawn
                              * sleepers), less is a turn countdown (wand/spell) */
extern uint8_t m_peace[];    /* 1 = peaceful: ambles, never attacks; striking
                              * it angers the town (try_move swaps past them) */
extern uint8_t m_blind[];    /* >0: blinded by the Tourist's camera (1.6) -- it
                              * cannot find you, so it wanders and never
                              * strikes, and cannot dodge. Counts down a turn
                              * at a time; cleared on death and on every
                              * spawn into its slot. Not saved: monsters are
                              * rebuilt with their level. */
extern uint8_t m_mv[];       /* movement points banked toward the next action
                              * (1.9, monster_ai monsters_turn). Zeroed for a
                              * new level; a newcomer in a used slot inherits
                              * at most 11 -- under one action, so no other
                              * site clears it. Not saved. */
extern uint16_t m_haste;     /* bit i: slot i was hasted by a wand of speed
                              * monster -- +6 speed. Cleared with m_blind at
                              * every spawn into the slot. */
extern uint8_t m_face[];     /* 1 = last stepped right: directional art (dog/
                              * rat) draws mirrored; set via mon_face_to      */
extern char    m_type[];
extern uint8_t mon_dead[];   /* per-depth kill bitmask (bit i: slot i slain);
                              * shared by monster_ai.c (combat sets bits) and
                              * monster_spawn.c (applies/saves it) */
/* Bit i: slot i still holds the monster the LEVEL spawned there -- the only
 * kind a mon_dead bit may name, because only it is spawned again, in that
 * slot, when the level is rebuilt. The deterministic spawns set it
 * (spawn_level_monsters); a wanderer or summon moving into a dead slot
 * clears it; keeper, pet and followers are appended above them and never
 * have it. A kill writes mon_dead only through it -- before, the slot NUMBER
 * was the identity, so a transient killed in a low slot could mark a
 * different monster dead on the next visit. Rebuilt each level, not saved. */
extern uint8_t m_track;

/* The pet's live monster slot this level, or -1 if none is placed. Re-derived
 * every level by place_pet (the pet is never a persisted map monster), so it is
 * not saved. It is appended after the level's spawns, so m_track never names
 * its slot and no kill mask can remember it. */
extern int8_t  pet_idx;

/* The genocided types, one bit per monster char from '@' up (8 bytes cover
 * '@'..DEL; every monster char is in that range, and '@' -- the shopkeeper
 * -- is never set). Resident because pick_mon reads it; saved with the kill
 * masks by monster_save. */
extern uint8_t mon_geno[8];
#define mon_gone(c)     ((mon_geno[((uint8_t)(c) - '@') >> 3] >> \
                          (((uint8_t)(c) - '@') & 7)) & 1u)
#define mon_geno_set(c) (mon_geno[((uint8_t)(c) - '@') >> 3] |= \
                         (uint8_t)(1u << (((uint8_t)(c) - '@') & 7)))

/* ---- monster catalogue (the table lives in monster.c, resident) ---- */
typedef struct {
    char        ch;
    uint8_t     hp;
    uint8_t     dmg;        /* bite damage is 1..dmg          */
    uint8_t     xp;         /* experience granted for a kill  */
    uint8_t     mindepth;   /* shallowest depth it appears at */
    uint8_t     tile;
    uint8_t     corr;       /* corrodes the hero's gear on contact */
    uint8_t     atk;        /* special on-hit attack (ATK_*)        */
    uint8_t     spd;        /* NetHack's speed (1.9): it acts once for every
                             * NORMAL_SPEED points it banks a turn; <= 24 */
    uint8_t     freq;       /* generation weight in its depth's pool (1.9) */
    uint8_t     maxdep;     /* deepest it spawns at; 255 = no limit (1.9) */
    const char *name;
} MonType;
#define NORMAL_SPEED 12     /* the hero's, and one action a turn's worth */

/* MonType.atk -- the special effect a successful bite may inflict */
enum { ATK_NONE, ATK_POISON, ATK_BLIND, ATK_SLEEP, ATK_STEAL, ATK_DRAIN,
       ATK_ITEM,     /* ATK_ITEM: steals an inventory item (the nymph) */
       ATK_TELE,     /* 1.9: teleports you (the quantum mechanic) */
       ATK_CONF,     /* 1.9: confuses you (the umber hulk's gaze) */
       ATK_AMU };    /* 2.0: snatches the Amulet (the Wizard, wizard.c) */

/* ---- RESIDENT lookups (monster.c): hot, called per cell/monster by the
 * renderer and the banked AI; not banked so those calls stay direct ---- */
int             monster_at(int x, int y);
const MonType  *mon_find(char ch);
const char     *mon_name(char t);
uint8_t         mon_tile(char t);
char            pick_mon(void);   /* a depth-appropriate monster char */
void            mon_face_to(uint8_t i, uint8_t nx);  /* turn i toward column nx
                                                      * (call before moving it) */

/* ---- BANKED entry points (monster_ai.c): reached via the trampoline ---- */
void spawn_level_monsters(void)     __banked;
void apply_monster_persistence(void) __banked;
void monster_reset_persistence(void) __banked;
void monster_save(uint8_t h)        __banked;
void monster_load(uint8_t h)        __banked;
void attack_monster(uint8_t mi)     __banked;  /* hero hits monster mi (melee) */
void hit_monster(uint8_t mi, uint8_t dmg) __banked; /* apply dmg (melee or thrown) */
void level_up(void)                 __banked;  /* +1 experience level (gain potion) */
void monsters_turn(void)            __banked;  /* every monster chases + attacks */
void maybe_spawn_wanderer(void)     __banked;  /* small per-turn spawn chance */
void place_shopkeeper(uint8_t x, uint8_t y) __banked;  /* add the shop's keeper */
void place_pet(void)                __banked;  /* (re)place the pet beside the hero */
uint8_t summon_near(char type, uint8_t want) __banked;  /* up to want of type beside you */

/* ---- the title's attract demo (attract.c) -- never while a game runs ---- */
void    dist_map_from(uint8_t x, uint8_t y) __banked; /* flood the chase field from x,y */
void    dist_map_travel(uint8_t x, uint8_t y) __banked; /* the same, to the hero only ('_') */
uint8_t dist_at(uint8_t x, uint8_t y) __banked;       /* steps to it; 255 = no route    */
void    monsters_amble(void)        __banked;  /* the awake mill about, nobody fights */

#endif /* MONSTER_H */
