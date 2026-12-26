/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Leonardo Roman da Rosa */
/* game.h - shared game/player state used across modules */
#ifndef GAME_H
#define GAME_H

#include <stdint.h>

/* the deepest level; the Amulet of Yendor waits here (carry it back to win) */
#define DLVL_AMULET 50

/* ---- the Gnomish Mines (v0.10): a 4-level side branch ----
 * Entered through a mine entrance ('v') always found on MINES_ENTR_DLVL; its
 * levels use internal dlvl ids MINES_BASE..MINES_BASE+MINES_DEPTH-1 (51..54),
 * so every per-dlvl system (seeds, persistence masks, fog pool) just works.
 * Difficulty and loot use eff_depth() (level.h), not the raw 51+ id. The
 * luckstone waits at the bottom. */
#define MINES_ENTR_DLVL 2
/* THE MINES RULE: inside the branch dlvl runs 51..54 while the level PLAYS
 * as eff_depth() 3..6. Anything deciding DIFFICULTY or LOOT QUALITY must
 * read eff_depth(); only identity, persistence indices and side hashes may
 * read dlvl. Reading dlvl for loot is what let the mines mint a false
 * Amulet of Yendor, and `dlvl >= DLVL_AMULET` is what silently refused the
 * wand of digging in the whole branch (51..54 are all >= 50). */
#define MINES_BASE      (DLVL_AMULET + 1)
#define MINES_DEPTH     4
/* Bounded since 2.0: DLVL_ASTRAL sits above the branch and is not in it. A
 * level id fits a byte (1..55), so one 8-bit subtract and compare -- smaller
 * than the open-ended 16-bit test it replaced; the 16-bit bounded form cost
 * the 128K 150 B across its banks. */
#define IN_MINES(d)     ((uint8_t)((uint8_t)(d) - MINES_BASE) < MINES_DEPTH)

/* deepest level id for which per-level mutations (gold/monsters/fog-of-war)
 * are remembered: the main shaft plus the mines branch. */
#define MAXLVL (MINES_BASE + MINES_DEPTH - 1)

/* The Astral Plane (2.0): where the climb out of Dlvl 1 with the Amulet
 * leads. Its id is past MAXLVL, so it has no slot in any per-level mask --
 * every writer of one already refuses a dlvl > MAXLVL -- and it plays as the
 * bottom (eff_depth). Not 0: 0 means "free" in the fog, stash and dug pools. */
#define DLVL_ASTRAL     (MAXLVL + 1)

/* The floors with nothing below them: the Amulet's level, the mines' bottom
 * and the Astral Plane. No way down may exist there -- the Amulet and the
 * luckstone take the would-be '>' cells, digging is refused, and no trap door
 * is generated (trap_type). A trap door on Dlvl 50 used to drop the hero to
 * internal level 51, i.e. Mine:1, one climb from Dlvl 2 with the Amulet in
 * the pack; one on Mine:4 made a Mine:5 that does not exist. */
#define AT_BOTTOM(d)    ((d) == DLVL_AMULET || (d) >= (uint16_t)MAXLVL)

/* player and run state (defined in nexthack.c) */
extern int      hero_x, hero_y;
extern uint16_t dlvl;
extern uint16_t turns;
extern uint8_t  php, pmaxhp;
extern uint16_t gold;
extern uint8_t  dead;
extern uint8_t  has_amulet; /* carrying the Amulet of Yendor                 */
extern uint8_t  amu_taken;  /* it has left Dlvl 50 (2.0): from then on the
                             * floor no longer grows one and the dungeon
                             * hunts you, in your pack or out of it (saved) */
extern uint8_t  luckstone_taken; /* the mines-bottom luckstone was claimed
                                  * (never re-placed by gen; saved)          */
extern uint8_t  won;        /* surfaced with the Amulet (victory)            */
extern uint8_t  acted;     /* did the player's action consume a turn? */
extern uint8_t  map_dirty; /* +zx renderer: force a full map redraw (unused on Next) */
extern uint8_t  map_flush; /* +zx renderer: a cell changed at a distance -- skip the
                            * fast path once, no recenter (unused on Next) */
extern int16_t  nutrition; /* hunger: drops each turn, food refills it    */
extern uint8_t  amu_esp;   /* wearing the amulet of ESP: telepathy while it
                            * is on, like regen_ring re-derived from the worn
                            * set by recompute_gear, never saved            */
extern uint8_t  amu_life;  /* wearing the amulet of life saving             */
extern uint8_t  amu_pois;  /* wearing the amulet versus poison (1.6), like
                            * amu_esp re-derived by recompute_gear          */
extern uint8_t  blindfolded; /* wearing the blindfold (1.6): upkeep keeps
                            * st_blind topped up while it is on, so every
                            * "blind?" test in the game holds unchanged.
                            * Re-derived by recompute_gear, never saved.    */
extern uint8_t  door_open[MAXLVL + 1];
                           /* bit i: the i-th locked door of that depth has
                            * been forced. Locked-ness itself is a pure side
                            * hash (like traps), so only the FORCING needs
                            * remembering -- one byte a level, saved.        */
extern uint8_t  resting;   /* 'R': the turn loop keeps passing turns without
                            * reading a key until rest_step() says stop.
                            * 1 rest, 2 digging, 3 '_' travel (each turn a
                            * step); rest_step adds a bit of its own to 1 and
                            * 2. Transient like a pose -- never saved. */

/* equipment effects (set by item.c, used in combat and the status bar) */
extern uint8_t  weapon_dmg;   /* extra melee damage from a wielded weapon */
extern uint8_t  armor_def;    /* damage reduction from worn armor         */
extern uint8_t  ac;           /* displayed armour class                   */
extern uint8_t  regen_ring;   /* wearing the ring of regeneration: upkeep
                               * mends HP twice as fast (recomputed from
                               * the worn set by recompute_gear, not saved) */
extern uint8_t  ring_fx;      /* RF_* bits from the worn ring: what the turn
                               * loop, the AI and every teleport ask about it.
                               * Recomputed like regen_ring, never saved. */
/* The bit order IS the order of O_RSLOWDIG..O_RTPORT in item_int.h:
 * recompute_gear sets 1 << (otyp - O_RSLOWDIG). Keep the two in step. */
#define RF_SLOWDIG  0x01      /* slow digestion: food lasts 16x as long     */
#define RF_FREEACT  0x02      /* free action: the floating eye can't freeze */
#define RF_TCTRL    0x04      /* teleport control: you pick the spot        */
#define RF_STEALTH  0x08      /* stealth: your footsteps wake no sleeper    */
#define RF_HUNGER   0x10      /* hunger: you eat half again as fast (junk)  */
#define RF_AGGR     0x20      /* aggravate monster: nothing sleeps (junk)   */
#define RF_TPORT    0x40      /* teleportitis: you blink about (junk)       */
/* The wielded artifact's powers (1.6): AF_* bits, recomputed with the worn set
 * by recompute_gear like ring_fx, never saved. Read by the melee code (the
 * slaying double damage and Stormbringer's drain), by the drain attack, by
 * the troll's regeneration and by Sting's glow (all in monster_ai.c). */
extern uint8_t  art_fx;
#define AF_ORCS     0x01      /* Sting: double damage to orcs, glows near them  */
#define AF_UNDEAD   0x02      /* Sunsword: double damage to Z, W and V          */
#define AF_TROLLS   0x04      /* Trollsbane: double damage, and no troll mends  */
#define AF_DRAGONS  0x08      /* Dragonbane: double damage to the dragon        */
#define AF_DRAIN    0x10      /* Stormbringer: each blow heals you by half      */
#define AF_DRAINRES 0x20      /* Excalibur, Stormbringer: drain attacks fail    */
#define AF_SILVER   0x40      /* the silver saber (not an artifact): double
                               * damage to what silver burns, V and i         */
/* Which artifacts exist in this game -- each is unique, as in NetHack. Bit k
 * is O_STING + k (item_int.h); ART_EXCAL is the fountain's, which does not
 * count as a gift. Saved; cleared by new_game. */
extern uint8_t  art_given;
#define ART_GIFTS   0x1F      /* the five sacrifice gifts                       */
#define ART_EXCAL   0x80      /* the Lady of the Lake has given her sword        */
extern uint16_t xp;           /* experience points                        */
extern uint8_t  xlvl;         /* experience level                         */

/* the character sheet (the NetHack-identity batch). Attributes have real
 * effects: St = melee damage bonus, Dx = to-hit, Co = level-up HP + regen
 * speed, Ch = shop prices (In/Wi wait for spellcasting). Defined in
 * nexthack.c; set by the class at new_game; saved. */
extern uint8_t  at_str, at_dex, at_con, at_int, at_wis, at_cha;
/* Each attribute's peak, in that order (NetHack's AMAX, 1.8): the class's
 * start, raised by every gain past it. The cursed throne lowers an attribute
 * and not its peak, which is what a potion of restore ability puts back
 * (item_use.c). Set by class_apply; saved. */
extern uint8_t  at_peak[6];
extern uint8_t  pclass;       /* class index (nexthack.c class table)     */
extern uint8_t  intrinsics;   /* INTR_* bit flags, learned from corpses   */
extern uint8_t  pw, pmaxpw;   /* spell power (spent by 'Z', regen in upkeep) */
extern uint8_t  known_spells; /* bit per learned spell (spells.c indexes)  */
extern uint16_t max_dlvl;     /* deepest depth reached (the score screen)  */
extern uint8_t  alignment;    /* 0 Lawful / 1 Neutral / 2 Chaotic (by class) */
extern int8_t   luck;         /* hidden fortune, -5..+5: pleased gods raise it,
                               * spurned offerings lower it; sways your to-hit
                               * and whether prayer is heard at all */
#define INTR_POISON_RES 0x01  /* poison no longer drains you              */
#define INTR_SLEEP_RES  0x02  /* sleep attacks and gas traps do nothing   */
#define INTR_TELEPATHY  0x04  /* sense monsters while blind               */
#define INTR_TPORT      0x08  /* teleportitis, from a leprechaun's or a
                               * nymph's flesh: upkeep blinks you as the ring
                               * does (and the ring of control still steers) */
#define INTR_FAST       0x20  /* Fast (1.9): monsters bank no movement one turn
                               * in four -- NetHack's intrinsic speed, from a
                               * wand of speed monster zapped at yourself */
#define INTR_STEALTH    0x10  /* the Rogue's by birth (1.6): the ring of stealth's
                               * rule -- footsteps wake no sleeper, and one beside
                               * you stirs only one turn in three */
/* stealth, from the ring or by birth: every sleeper's waking asks this */
#define stealthy() ((ring_fx & RF_STEALTH) || (intrinsics & INTR_STEALTH))
/* class indices: the order of classes.c's table */
#define PC_VALKYRIE 0
#define PC_WIZARD   1
#define PC_ROGUE    2
#define PC_TOURIST  3
#define PC_SAMURAI  4     /* 1.9: born Fast (classes[].intr)           */
#define PC_BARBARIAN 5    /* 1.9: born resisting poison                */
#define PC_PRIEST   6     /* 1.9: sees every item's B/U/C (item.c)     */
#define PC_HEALER   7     /* 1.9: potions, a wand of sleep, a full purse */
#define PC_ARCHEOLOGIST 8 /* 2026-12: born Fast and stealthy, a pick-axe */
#define PC_CAVEMAN  9     /* 2026-12: turns Fast at XL 7 (monster_ai.c) */
/* poison resistance, from the flesh or the amulet: every poisoning asks this */
#define poison_res() ((intrinsics & INTR_POISON_RES) || amu_pois)

/* Add n to the uint8_t v, pinning at 255 instead of wrapping. Every heal and
 * every status extension goes through it: HP reaches 252 and the timers are
 * extended by adding to what is left, so a plain (uint8_t)(v + n) came back
 * SMALLER -- 250 HP healed by 7 left the hero on 1, a fourth potion of
 * blindness cut the darkness short. v must be a plain lvalue (it is read
 * twice); n is evaluated once, so an rn2() in it rolls once. */
#define ADD_SAT8(v, n) do { uint8_t sat8_ = (uint8_t)((v) + (n)); \
                            (v) = (sat8_ < (v)) ? 255u : sat8_; } while (0)

/* transient status effects (per-turn countdowns; 0 = inactive). Defined in
 * nexthack.c, ticked in upkeep(). The foundation other systems hook into --
 * potions set them now; monsters and traps will later. */
extern uint8_t  st_conf;      /* confused: each step lurches a random way */
extern uint8_t  st_blind;     /* blind: you see only your own cell        */
extern uint8_t  st_sleep;     /* asleep/paralysed: you forfeit turns      */
extern uint8_t  st_poison;    /* poisoned: HP drains each turn            */
/* telepathy: while blind you sense every monster on the level (the floating
 * eye's gift) -- both renderers draw monsters through this despite no vision,
 * and the farlook (farlook.c) names them */
#define mon_sensed() (st_blind && ((intrinsics & INTR_TELEPATHY) || amu_esp))
/* Blind by more than the blindfold you put on yourself, which upkeep keeps at
 * two turns: what a prayer or a carrot finds to mend. */
#define BLIND_ILL() (st_blind > (uint8_t)(blindfolded ? 2 : 0))

/* Elbereth: a protective word scratched in the dust. 'E' engraves it on the
 * hero's cell (el_x/el_y) with a turn life (el_life); while the hero stands on
 * a live engraving, adjacent monsters dare not strike. Ticked down in upkeep,
 * wiped on any level change. Defined in nexthack.c. Since 1.8 a wand can
 * write it (item_use.c do_engrave): carved with digging it lasts longer, and
 * burned with fire it is EL_BURNED, which upkeep never ticks -- so, as in
 * NetHack 3.6, a melee blow struck from it rubs ANY engraving out (try_move),
 * or a burned Elbereth would be a fortress you could fight from forever. */
extern uint8_t  el_x, el_y, el_life;
#define EL_BURNED 255

/* prayer: turns until your god will hear you again (0 = ready). Ticked in
 * upkeep, set by a successful prayer, saved. */
extern uint16_t pray_timeout;

/* pet: a loyal dog that hunts monsters and follows you between levels. have_pet
 * is 1 while it lives (cleared only on its death); pet_hp carries its health
 * across levels (it is re-placed beside you on each new level, not persisted as
 * a map monster). Both defined in nexthack.c, saved. See pet_idx in monster.h
 * for the live slot. */
extern uint8_t  have_pet;
extern uint8_t  pet_hp;
extern uint8_t  hero_face;  /* 1 = facing right -- the art's NATURAL pose (the
                             * sword rides the right arm), so the renderers
                             * mirror when this is 0. Set by try_move on
                             * horizontal steps (even blocked ones -- you turn
                             * toward what you bump). Transient, never saved. */
/* conduct counters (v0.10, saved): 0 at death/victory = the conduct held.
 * kills = by the HERO's hand (pet kills stay pacifist); corpses = flesh
 * eaten; reads = scrolls read + books studied; prayers = prayers AND altar
 * offerings (the gods count attempts, heard or not). */
extern uint16_t cnt_kills, cnt_corpses, cnt_reads, cnt_prayers;
extern uint8_t  pet_kills;  /* lifetime kills: the dog grows at 4 and at 12
                             * (+2 bite and +6 HP/cap per size; see pet_hits
                             * and the upkeep regen cap) */

#endif /* GAME_H */
