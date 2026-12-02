/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Leonardo Roman da Rosa */
/* travel.c - '_' travel (2026-12): NetHack's travel command.
 *
 * '_' asks for a spot with the map cursor (cursor_pick, farlook.c), or '<' /
 * '>' for the stairs once they have been seen, and then walks there a turn
 * at a time. It is the third occupation of the rest loop -- resting == 3, as
 * 1 is a rest and 2 a dig: main() spends its turns as it does a rest's, and
 * rest_step (nexthack.c) stops it for the same things -- a key, hunger, a
 * hostile coming into view -- before it hands each turn to travel_step. Each
 * turn is one try_move, so every rule of a step -- a door, a trap, the gold,
 * a shop's greeting, the dog's swap -- is the walk's own.
 *
 * The way is the chase field flooded from the goal with the hero as its
 * reader (dist_map_travel, monster_ai.c), reflooded every step; the step goes
 * to the lowest neighbour that may be stepped to -- not a trap already found,
 * and not a monster the step would strike (a sleeping one either: travel never
 * starts a fight). A step that does not land where it was aimed (a trap, a
 * teleport, a fall), a blow taken or confusion ends it.
 *
 * The field is the true map's, where NetHack's travel keeps to the squares
 * you remember: the way may run through a corridor not yet seen, which the
 * walk then discovers as any walk would -- the floods (C and the 128K's Z80)
 * stay as they are. The goal itself must have been seen.
 *
 * WHY IT IS ITS OWN FILE. Written into nexthack.c first, it cost the 128K's
 * BANK_3 over 800 B, and that bank holds the indivisible nexthack+classes+
 * spells group with the traps and classes still to come. Nothing here hands a
 * pointer to anybody: its literals go to the resident msg, and every call out
 * is to resident code (msg, monster_at, walkable, the 128K's cursor_pick) or
 * to a __banked entry (fov_seen, try_move, dist_map_travel). */

#include "game.h"
#include "platform.h"
#include "level.h"
#include "monster.h"
#include "nexthack.h"

#define TR_DIST ((const uint8_t *)MM_DIST)   /* dist_map_travel's field */
static uint8_t tr_x, tr_y, tr_hp;

void travel_start(void) __banked
{
    uint8_t x, y, k;
    msg("Where to? (< > stairs, Enter)");
    k = cursor_pick(0, &x, &y);
    if (k == '<' || k == '>') {          /* the stairs, from anywhere, once seen */
        x = k == '<' ? up_x : dn_x;
        y = k == '<' ? up_y : dn_y;
        if (lvl[y][x] != (char)k) x = 0; /* none here: column 0 is rock */
    } else if (!CUR_PICKED(k)) { msg(""); return; }
    if (x == (uint8_t)hero_x && y == (uint8_t)hero_y) { msg(""); return; }
    if (!fov_seen(x, y) || !walkable(lvl[y][x])) {
        msg("You cannot travel there.");
        return;
    }
    tr_x = x; tr_y = y; tr_hp = php;
    resting = 3;
    msg("");
}

/* rest_step's last word on a travel turn, once nothing has stopped it.
 * The hero never stands on the map's outer ring (no generator or dig opens
 * it), so the eight neighbours are always inside the map. Returns 0: either
 * travel ended, or try_move spent the turn itself. */
uint8_t travel_step(void) __banked
{
    uint8_t hx = (uint8_t)hero_x, hy = (uint8_t)hero_y, x, y, bx, by, best, cur, v;
    uint16_t dl = dlvl;
    int mi;

    if (hx == tr_x && hy == tr_y) { resting = 0; return 0; }     /* there */
    if (php < tr_hp || st_conf) { resting = 0; msg("You stop."); return 0; }
    dist_map_travel(tr_x, tr_y);
    best = cur = TR_DIST[(uint16_t)hy * MAPW + hx];
    bx = hx; by = hy;
    for (y = (uint8_t)(hy - 1); y != (uint8_t)(hy + 2); y++)
        for (x = (uint8_t)(hx - 1); x != (uint8_t)(hx + 2); x++) {
            v = TR_DIST[(uint16_t)y * MAPW + x];
            if (v >= best || lvl[y][x] == '^') continue;
            mi = monster_at(x, y);
            if (mi >= 0 && mi != pet_idx && !m_peace[mi] && m_type[mi] != MON_KEEPER)
                continue;
            best = v; bx = x; by = y;
        }
    if (best == cur) {                   /* no step brings the goal nearer */
        resting = 0;
        msg(cur < 254 ? "Something is in your way."      /* 254: TARGET, */
                      : "You can't find a way there.");  /* never reached */
        return 0;
    }
    try_move((int8_t)(bx - hx), (int8_t)(by - hy));
    if ((uint8_t)hero_x != bx || (uint8_t)hero_y != by || dlvl != dl || st_sleep)
        resting = 0;
    tr_hp = php;
    return 0;
}
