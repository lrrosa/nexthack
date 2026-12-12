/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Leonardo Roman da Rosa */
/* mainentry.c - the resident entry point and turn loop.
 *
 * Everything the loop calls lives in banked modules (nexthack.c game logic in
 * PAGE_22, item.c/levelgen.c in PAGE_20); main() itself must stay resident
 * because the CRT jumps straight to it. It is a thin dispatcher: read a key,
 * call the (banked) action, then the (banked) per-turn step and redraw. The
 * shared game-state globals live in nexthack.c (resident DATA), reached here
 * via game.h. */

#include "game.h"
#include "platform.h"
#include "rng.h"
#include "level.h"
#include "monster.h"
#include "item.h"
#include "sfx.h"
#include "classes.h"
#include "spells.h"
#include "nexthack.h"

void main(void)
{
    int k;

    zx_border(C_BLACK);
    tm_init();

start_game:
    title_screen();
    if (load_game()) {              /* a saved game was found: resume it */
        load_resume();              /* regenerate the saved depth, settle the
                                     * hero in it, bring the dog (save.c) */
        fov_update(hero_x, hero_y);
        tm_cls();
        draw_help();
        draw_status();
        draw_map();
        msg("Game restored.  Welcome back!");
    } else {                        /* no save: start a fresh adventure  */
        new_game(0);                /* ALL of it -- after S the RAM holds the
                                     * saved run -- in the world the title seeded */
        tm_cls();
        draw_help();
        draw_status();
        draw_map();
        msg("Welcome to NextHack!");
    }

    for (;;) {
        acted = 0;
        if (st_sleep) { acted = 1; turns++; }   /* asleep/paralysed: forfeit the turn */
        else if (resting) {                     /* 'R': keep spending turns until
                                                 * rest_step says to stop -- same
                                                 * no-key path as st_sleep, so the
                                                 * turn step is not duplicated */
            if (rest_step()) { acted = 1; turns++; }
            k = 0;                              /* nothing was typed this turn */
        }
        else k = getkey_rpt();  /* typematic: a tap is one step, a hold walks */

        if (!st_sleep) switch (k) {
        /* movement: cursor keys + NetHack vi-keys (hjkl + yubn diagonals) */
        case 'h': case  8: try_move(-1,  0); break;   /* left       */
        case 'l': case  9: try_move(+1,  0); break;   /* right      */
        case 'j': case 10: try_move( 0, +1); break;   /* down       */
        case 'k': case 11: try_move( 0, -1); break;   /* up         */
        case 'y': try_move(-1, -1); break;            /* up-left    */
        case 'u': try_move(+1, -1); break;            /* up-right   */
        case 'b': try_move(-1, +1); break;            /* down-left  */
        case 'n': try_move(+1, +1); break;            /* down-right */

        /* NetHack-style commands (debounced: one press = one action) */
        case ',': do_pickup();      turns++; acted = 1; key_wait_up(); break;
        case 'w': do_wield();       turns++; acted = 1; key_wait_up(); break;
        case 'W': do_wear();        turns++; acted = 1; key_wait_up(); break;
        case 'P': do_puton();       key_wait_up(); break;   /* sets its own turn */
        case 'T': do_takeoff();     key_wait_up(); break;   /* so does this one */
        case 'q': do_quaff();       key_wait_up(); break;   /* set acted/turns */
        case 'e': do_eat();         key_wait_up(); break;   /* themselves, so a */
        case 'r': do_read();        key_wait_up(); break;   /* cancel costs none */
        case 't': do_throw();       key_wait_up(); break;   /* throw a weapon   */
        case 'z': do_zap();         key_wait_up(); break;   /* zap a wand       */
        case 'a': do_apply();       key_wait_up(); break;   /* apply a tool     */
        case 'Z': do_cast();        key_wait_up(); break;   /* cast a spell     */
        case 'i': show_inventory(); break;          /* viewing costs no turn */
        case '\\':                                  /* NetHack's key -- but no
                                                     * Spectrum key makes '\',
                                                     * so 'D' is the real one */
        case 'D': show_discoveries(); break;        /* what the looks mean   */
        case '?': show_help();      break;          /* full key-list screen; no turn */
        case 'd': do_drop(); key_wait_up(); break; /* drop an item (sells in a shop) */
        case 'E': do_engrave(); key_wait_up(); break;   /* Elbereth, finger or wand */
        case 'p': do_pray(); key_wait_up(); break;  /* pray to your god */
        case '#': do_sit();  key_wait_up(); break;  /* sit down (a throne!) */

        case 'S':                                   /* save game and quit to title */
            if (save_game()) {
                tm_cls();
#ifdef __ZXNEXT
                print_str(23, 10, "Game saved.  You may switch off.", C_WHITE | C_BRIGHT);
                print_str(24, 13, "Press Enter to return to the title.", C_CYAN | C_BRIGHT);
#else
                print_str(10, 10, "Game saved.", C_WHITE | C_BRIGHT);
                print_str(5, 13, "Enter returns to title.", C_CYAN | C_BRIGHT);
#endif
                key_wait_up();
                do { k = getkey(); } while (k != 13);
                key_wait_up();
                goto start_game;
            }
#ifdef __MSX__
            msg("Save failed (disk writable?)");
#else
            msg("Save failed (SD writable?)");
#endif
            key_wait_up();
            break;

        case 's': do_search(); key_wait_up(); break;  /* search for nearby traps */
        case 'K': do_kick(); key_wait_up(); break;   /* kick a locked door in */
        case 'R':                                   /* rest until healed or disturbed */
            resting = 1;
            msg("You settle down to rest.");
            key_wait_up();    /* or the held 'R' stops the rest it just began */
            break;
        case ';': do_farlook(); key_wait_up(); break; /* look around the map */
        case '_': travel_start(); key_wait_up(); break; /* walk there, turn by turn */

        /* wait a turn */
        case '.':
        case ' ': turns++; acted = 1; msg("You wait."); break;

        /* stairs: '>'/'<' or Enter for whichever you stand on */
        case '>': go_down(); key_wait_up(); break;
        case '<': go_up();   key_wait_up(); break;
        case 13:
            if (terrain(hero_x, hero_y) == '>' ||
                terrain(hero_x, hero_y) == 'v')      go_down();
            else if (terrain(hero_x, hero_y) == '<') go_up();
            else msg("There are no stairs here.");
            key_wait_up();
            break;
        default:  break;
        }

        if (acted && !dead) {
            upkeep();               /* hunger ticks, HP regenerates  */
            if (!dead)
                monsters_turn();    /* monsters chase and attack     */
        }

        fov_update(hero_x, hero_y); /* recompute what the hero can see */
        draw_status();
        /* While resting nothing on the map moves that the player may act on:
         * anything that comes into view ENDS the rest (rest_step checks before
         * the turn is charged), and rest_step has already cleared the flag by
         * the time we get here, so the interrupting turn still redraws. Skipping
         * the redraw in between is what makes resting fast enough to use -- the
         * Next redraws all 80x32 cells every turn, which held it to ~6 turns a
         * second, i.e. four minutes to mend a deep hero. Travel (3) moves the
         * hero, so it draws every step like a walk. */
        if (!resting || resting == 3) draw_map();

        if (won) {
            victory_screen();
            score_screen(1);
            new_game(1);
            tm_cls();
            draw_help();
            draw_status();
            draw_map();
            msg("A new adventure begins!");
            key_wait_up();
        } else if (dead && life_saved()) {
            /* the amulet burned out instead: redraw and play on */
            draw_status();
            draw_map();
            key_wait_up();
        } else if (dead) {
            sfx_die();
            msg("You die...");
            key_wait_up();
            score_screen(0);
            new_game(1);
            tm_cls();
            draw_help();
            draw_status();
            draw_map();
            msg("You feel better.  New game!");
            key_wait_up();
        }

        /* No tail in_pause: it returned AT ONCE while any key was down (the
         * lib samples the keyboard and exits early), so it never throttled a
         * held key -- getkey_rpt's typematic delay is the real pacing now. */
    }
}
