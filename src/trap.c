/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Leonardo Roman da Rosa */
/* trap.c - what a sprung trap does (trap_spring).
 *
 * Which cell hides which trap is still nexthack.c's trap_type -- a side hash,
 * read per cell by the search and the detection too -- and so is the sprung
 * set: maybe_trap marks the cell '^', disarms it for the visit and ends any
 * '_' travel before it calls here. This file is only the effects: 1.0's five
 * (trap door, dart, sleeping gas, teleport, rust) and, from 2026-12, five
 * more of NetHack's, as close as the game's machinery allows:
 *
 *  arrow     d6, missed as NetHack's thitu(8) misses: AC + 8 <= d20.
 *  squeaky   wakes every sleeper within NetHack's wake_nearby reach,
 *            xlvl*20 squared.
 *  magic     domagictrap's fates: 1 in 30 an explosion (rnd(10) damage,
 *            +2 Pw and the Pw bar filled); else 9 in 20 a blinding flash,
 *            one to four monsters at your side and a roar that wakes
 *            everything within 7, told with a --More--; 2 in 20 nothing;
 *            1 the fire trap; 6 an odd feeling; 1 Cha +1; 1 an uncursed
 *            remove curse's worth.
 *            No taming: the dog is the game's only pet.
 *  level     a random level from 1 to three below, never this one (NetHack's
 *  teleporter random_teleport_level): one in five it does nothing, from the
 *            bottom it goes one to three up, and with the Amulet it fails, as
 *            NetHack's level_tele refuses its carrier -- it would cut the
 *            climb short. You land on a random floor square, the dog with
 *            you as down a trap door. trap_type keeps it off the mines and
 *            above Dlvl 5, so the destination is always the main shaft.
 *  fire      2d4, and rn2(d+1) maximum HP burned away while that stays above
 *            the experience level (dofiretrap). trap_type keeps it below
 *            Dlvl 25. Nothing in the pack burns: item.c's bank has no room.
 *
 * Every message is 32 columns at most, the 128K's line. Its own module
 * because nexthack.c's bank is the indivisible group's on the 128K. Nothing
 * here is a pointer into another bank: the literals go to the resident msg
 * and msg_more, and every call out is resident or __banked. */

#include "game.h"
#include "platform.h"
#include "rng.h"
#include "level.h"
#include "monster.h"
#include "item.h"
#include "sfx.h"
#include "nexthack.h"

static void hurt(uint8_t d)
{
    sfx_hurt();
    if (php <= d) { php = 0; dead = 1; }
    else          php = (uint8_t)(php - d);
}

/* every sleeper whose squared distance from you is under r2 stirs */
static void wake_near(uint16_t r2)
{
    uint8_t i;
    int dx, dy;                          /* int, not int8_t: a char product
                                          * links __mulschar into the resident
                                          * half (15 B); the int one is there */
    for (i = 0; i < mcount; i++) {
        if (!m_alive[i] || !m_sleep[i]) continue;
        dx = (int)m_x[i] - hero_x;
        dy = (int)m_y[i] - hero_y;
        if ((uint16_t)(dx * dx + dy * dy) < r2) m_sleep[i] = 0;
    }
}

static void fire_trap(void)
{
    uint8_t d = (uint8_t)(rn2(4) + rn2(4) + 2), lose;   /* 2d4 */
    msg("A tower of flame erupts!");
    if (pmaxhp > xlvl) {
        lose = (uint8_t)rn2(d + 1);
        if (lose > (uint8_t)(pmaxhp - xlvl)) lose = (uint8_t)(pmaxhp - xlvl);
        pmaxhp = (uint8_t)(pmaxhp - lose);
        if (php > pmaxhp) php = pmaxhp;
    }
    hurt(d);
}

static void magic_trap(void)
{
    uint8_t f;
    if (!rn2(30)) {
        msg_more("A magical explosion!");
        hurt((uint8_t)(rn2(10) + 1));
        if (dead) return;
        if (pmaxpw < 253) pmaxpw = (uint8_t)(pmaxpw + 2);
        pw = pmaxpw;
        msg("You absorb some of its energy!");
        return;
    }
    f = (uint8_t)rn2(20);
    if (f < 9) {                         /* the flash, the roar, the horde */
        f = (uint8_t)(rn2(4) + 1);
        ADD_SAT8(st_blind, rn2(5) + 10);
        while (f--) summon_near(pick_mon(), 1);
        wake_near(49);
        /* one line, held: the horde strikes this very turn, and its first
         * blow's message would wipe a plain msg before it was read */
        msg_more("A blinding flash, and a roar!");
        return;
    }
    switch (f) {
    case 11: fire_trap(); break;
    case 12: msg("A shiver runs up your spine!"); break;
    case 13: msg("You hear distant howling.");    break;
    case 14: msg("You yearn for your homeland."); break;
    case 15: msg("Your pack shakes violently!");  break;
    case 16: msg("You smell charred flesh.");     break;
    case 17: msg("You feel tired.");              break;
    case 18:
        if (at_cha < 18) { item_at_gain(5); msg("You feel charismatic!"); }
        break;
    case 19:
        msg("You feel someone is helping you.");
        pray_uncurse(0);                 /* the worn and wielded, as the scroll */
        break;
    default: break;                      /* 9, 10: nothing happens */
    }
}

static void level_tele(void)
{
    uint8_t cur = (uint8_t)dlvl, n, x, y;
    msg("A level teleporter!");
    if (has_amulet) { msg("You feel very disoriented."); return; }
    if (!rn2(5))    { msg("You shudder for a moment."); return; }
    n = (uint8_t)(rn2(cur + 2) + 1);     /* 1 .. cur+2, then past cur: */
    if (n >= cur) n++;                   /* 1 .. cur+3, never cur      */
    if (n > DLVL_AMULET) n = DLVL_AMULET;
    if (n == cur) n = (uint8_t)(cur - rn2(3) - 1);   /* the bottom: up 1-3 */
    sfx_magic();
    dlvl = n;
    build_level();
    level_random_floor(&x, &y);
    hero_x = x; hero_y = y;
    place_pet();
}

void trap_spring(uint8_t t) __banked
{
    switch (t) {
    case TT_DOOR:                        /* you drop to the next level */
        msg("A trap door!  You fall.");
        sfx_stairs();
        dlvl++;
        build_level();
        hero_x = up_x; hero_y = up_y;
        place_pet();                     /* the dog scrambles down after you */
        break;
    case TT_DART:
        msg("A dart hits you!");
        hurt((uint8_t)(rn2(5) + 2));
        break;
    case TT_GAS:
        if (intrinsics & INTR_SLEEP_RES) {
            msg("A whiff of gas.  You yawn.");
        } else {
            msg("Sleeping gas!");
            ADD_SAT8(st_sleep, rn2(4) + 3);
        }
        break;
    case TT_TELE:                        /* whisked away (the runtime rn2 is
                                          * safe, like the scroll's) */
        msg("A teleport trap!");
        sfx_magic();
        hero_teleport();
        break;
    case TT_RUST:                        /* a gush from above */
        msg("A gush of water hits you!");
        corrode_worn('[');
        break;
    case TT_ARROW:
        if ((uint8_t)(ac + 8) <= (uint8_t)(rn2(20) + 1)) {
            msg("An arrow just misses you!");
        } else {
            msg("An arrow shoots out at you!");
            hurt((uint8_t)(rn2(6) + 1));
        }
        break;
    case TT_SQUEAK:
        msg("A board beneath you squeaks!");
        wake_near((uint16_t)xlvl * 20);
        break;
    case TT_MAGIC:  magic_trap(); break;
    case TT_LEVTEL: level_tele(); break;
    default:        fire_trap();  break; /* TT_FIRE */
    }
}
