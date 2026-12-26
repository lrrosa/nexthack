/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Leonardo Roman da Rosa */
/* farlook.c - the map cursor: ';' (farlook), and the spot a ring of teleport
 * control asks for (hero_teleport, nexthack.c).
 *
 * WHY IT IS ITS OWN FILE. It was nexthack.c's until 2026-10-25, when three
 * small features in a day took the 128K's BANK_3 from 283 to 132 B free.
 * nexthack.c sits in the INDIVISIBLE nexthack+classes+spells colocate group
 * (classes.c and spells.c hand it pointers into their consts), and that unit
 * already fills its bank alone, so no packing can help it -- the third such
 * split, after nexthack_lvl.c and save.c.
 *
 * WHY THIS CUT. It is cold -- it runs only while the player moves a cursor --
 * and nothing it touches is a pointer into nexthack.c's bank: its literals go
 * only to the resident msg/msg2; mon_name() is the resident monster.c's;
 * floor_item_desc_at() hands back obj_desc's buffer, which is resident BSS;
 * grave_say() prints for itself. align_name is the one helper it shared, and
 * it keeps its own three-word copy rather than take a pointer across. What it
 * reads of the renderer -- the 128K's vx_origin and the VIEW_SHADOW in Bank 5
 * -- is resident DATA either way. hero_teleport stays in nexthack.c, the one
 * door every teleport goes through, and reaches the cursor by a __banked
 * call on the Next.
 *
 * RESIDENT ON THE 128K (2026-11-21). Its first home there, BANK_6, fell to
 * 91 B, and BANK_6 is the uncontended bank the chase AI grows in. The same
 * coupling-free cut lets it live anywhere, so on the 128K it went into the
 * resident half, as wizard.c had: FARLOOK_ENTRY (nexthack.h) drops __banked
 * there, and every call it makes out is to resident code or to a __banked
 * entry (fov_seen/fov_visible, floor_item_desc_at, grave_say) -- keep it so:
 * a plain call from here into a banked module's static helper would run
 * whatever bank happened to be mapped. */

#include "game.h"
#include "platform.h"
#include "level.h"
#include "monster.h"
#include "item.h"
#include "nexthack.h"

#ifndef __ZXNEXT
/* nexthack.c's renderer state: what is on screen, cell for cell, and the
 * first map column the 32-column viewport shows */
#define VIEW_SHADOW ((uint8_t *)MM_VIEW_SHADOW)
extern uint8_t vx_origin;
#endif

/* nexthack.c's helper, copied: its literals live in that bank, so a pointer to
 * one would read garbage here once the trampoline had swapped it out */
static const char *align_name(uint8_t a)   /* altar_seen's answers, after "A" */
{
    return a == 0 ? " Lawful" : a == 1 ? " Neutral" : a == 2 ? " Chaotic" : "n";
}

/* ---- farlook (';') ----
 * Move a cursor around the map and be told what lies there, as in NetHack.
 * Costs no turn. */

/* Say what occupies cell (x,y), honouring what the hero can actually know:
 * unexplored cells stay unknown, monsters show only in sight (or by
 * telepathy), remembered terrain reads from the map like the renderer does. */
static void look_at(uint8_t x, uint8_t y)
{
    int mi;
    char c;
    if (x == (uint8_t)hero_x && y == (uint8_t)hero_y) {
        msg("That is you.");
        return;
    }
    mi = monster_at(x, y);          /* first: a monster you sense is drawn where
                                     * you have never been, and is named there */
    if (mi >= 0 && (fov_visible(x, y) || mon_sensed())) {
        if (m_type[mi] == 'x') { msg("A potion."); return; }  /* the mimic's bait */
        if (mi == pet_idx) { msg("Your faithful dog."); return; }
        if (m_type[mi] == MON_KEEPER) { msg("The shopkeeper."); return; }
        {
            const char *nm = mon_name(m_type[mi]);
            const char *art;
            /* On the Astral Plane the one peaceful is your god's priest,
             * and the altar tells its god only from beside it (altar_seen,
             * 3 = not from here): so from afar his peace goes unsaid, and
             * all three priests, asleep at prayer, read alike. Until
             * 2026-11-10 yours read "peaceful" from twelve squares off,
             * through the temple's gap, and the others "sleeping" --
             * telepathy said as much from anywhere. */
            if      (m_peace[mi] && altar_seen(x, y) != 3) art = "A peaceful ";
            else if (m_sleep[mi]) art = "A sleeping ";
            else art = (nm[0] == 'a' || nm[0] == 'e' || nm[0] == 'i' ||
                        nm[0] == 'o' || nm[0] == 'u') ? "An " : "A ";
            msg2(art, nm, ".");
        }
        return;
    }
    if (!fov_seen(x, y)) {
        msg("You have not seen that spot.");
        return;
    }
    c = lvl[y][x];
    switch (c) {
    case ')': case '[': case '!': case '%': case '?': case '=': case '/':
    case '&': case '(':
        msg(floor_item_desc_at(x, y));
        break;
    case '.': msg("The floor.");            break;
    case '#': msg("A corridor.");           break;
    case '|': case '-': msg("A wall.");     break;
    case '+': msg("A door.");               break;
    case CH_DOORWAY: msg("A doorway.");     break;
    case ' ': msg("Solid stone.");          break;
    case '<': msg("A staircase up.");       break;
    case '>': msg("A staircase down.");     break;
    case '^': msg("A trap.");               break;
    case '_': msg2("A", align_name(altar_seen(x, y)), " altar."); break;
    case '{': msg("A fountain.");           break;
    case CH_SINK:   msg("A sink.");         break;
    case CH_THRONE: msg("A throne.");       break;
    case CH_GRAVE:  grave_say(x, y);        break;
    case 'v': msg("A hole down to the mines."); break;
    case '$': msg("A pile of gold.");       break;
    case '*': msg("A luckstone.");          break;
    case '"': msg(dlvl == DLVL_AMULET && !amu_taken &&    /* the real one: */
                  x == dn_x && y == dn_y ? "The Amulet of Yendor."  /* describe */
                                         : "An amulet."); break;
    default:  msg("");                      break;
    }
}

/* The farlook cursor, shared with teleport control. It is a yellow 'X' drawn
 * OVER the screen cell, the original cell restored on every step -- no
 * draw_map pass runs while it moves. The Next saves and rewrites the two
 * tilemap bytes in place; the 128K re-blits the cell from VIEW_SHADOW (which
 * always mirrors the screen) and keeps the cursor inside the current viewport
 * (it never scrolls, so a controlled teleport there reaches what is on
 * screen). Any key but a move ends it, with the cursor's cell in *px/*py,
 * and is returned: Enter, '.' or ',' picked the cell (CUR_PICKED,
 * nexthack.h), anything else gave up -- except what a caller makes of it:
 * '_' travel takes '<' and '>' for the stairs (travel.c). It returned only
 * picked-or-not until 2026-12; the key is also the cheaper return, which
 * matters here, in the 128K's resident half. `look` narrates each step --
 * that is farlook. */
uint8_t cursor_pick(uint8_t look, uint8_t *px, uint8_t *py) FARLOOK_ENTRY
{
    uint8_t cx = (uint8_t)hero_x, cy = (uint8_t)hero_y;
    uint8_t x0, x1;
    int k;
#ifdef __ZXNEXT
    uint8_t *cp;
    uint8_t s0, s1;
    x0 = 0; x1 = MAPW - 1;
#else
    uint8_t *shad = VIEW_SHADOW;
    uint8_t sc;
    uint16_t si;
    x0 = vx_origin; x1 = (uint8_t)(vx_origin + TM_W - 1);
#endif
    key_wait_up();
    key_rpt_slow(1);         /* the cursor glides gentler than the walk (Next) */
    for (;;) {
#ifdef __ZXNEXT
        cp = tm_cell_ptr((uint8_t)(OX + cx), (uint8_t)(OY + cy));
        s0 = cp[0]; s1 = cp[1];
        putcell((uint8_t)(OX + cx), (uint8_t)(OY + cy), 'X', C_YELLOW | C_BRIGHT);
        k = getkey_rpt();
        cp[0] = s0; cp[1] = s1;
#else
        sc = (uint8_t)(cx - vx_origin);
        si = (uint16_t)(((uint16_t)cy * TM_W + sc) << 1);
        putcell(sc, (uint8_t)(OY + cy), 'X', C_YELLOW | C_BRIGHT);
        k = getkey_rpt();
        puttile_attr(sc, (uint8_t)(OY + cy), shad[si], shad[si + 1]);
#endif
        switch (k) {
        case 'h': case  8: if (cx > x0) cx--; break;
        case 'l': case  9: if (cx < x1) cx++; break;
        case 'j': case 10: if (cy < MAPH - 1) cy++; break;
        case 'k': case 11: if (cy > 0) cy--; break;
        case 'y': if (cx > x0) cx--; if (cy > 0) cy--; break;
        case 'u': if (cx < x1) cx++; if (cy > 0) cy--; break;
        case 'b': if (cx > x0) cx--; if (cy < MAPH - 1) cy++; break;
        case 'n': if (cx < x1) cx++; if (cy < MAPH - 1) cy++; break;
        default:                       /* any other key ends it */
            key_rpt_slow(0);
            key_wait_up();
            *px = cx; *py = cy;
            return (uint8_t)k;         /* CUR_PICKED(k): Enter, '.' or ',' */
        }
        if (look) look_at(cx, cy);
    }
}

void do_farlook(void) FARLOOK_ENTRY
{
    uint8_t x, y;
    msg("Look where? (moves; Enter ends)");
    cursor_pick(1, &x, &y);
    msg("");
}
