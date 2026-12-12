/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Leonardo Roman da Rosa */
/* save.c - save & restore: NetHack-style save & quit, consumed on load.
 *
 * WHY IT IS ITS OWN FILE. It was the top of nexthack.c until 2026-09-27. The
 * field-by-field copies below are ~1.3 KB of code and prompt text, nexthack.c
 * sits in the indivisible nexthack+classes+spells colocate group -- a few
 * hundred bytes from full on the 128K -- and this code had to GROW. Nothing
 * here is pointer-coupled to that group: every global it copies is resident
 * DATA, its literals go only to the resident print_str, and each module's
 * block is reached through that module's __banked *_save/*_load. So it may
 * live in any bank with room (banks.json).
 *
 * THE FORMAT (SAVE_VER 30): a header, the player block, door_open, then the
 * item, level and monster blocks, then a 4-byte trailer -- the count and the
 * 16-bit sum of every byte before it, which file_write keeps (platform.c).
 * Since 39 the passed doors (door_passed) sit between the monster block and
 * the trailer, where a 38 save simply ends; since 40 the engraving underfoot
 * (el_x, el_y, el_life) follows them, since 41 amu_taken, and since 42 the
 * Wizard of Yendor's state (wiz, wizard.h).
 *
 * WHAT A LOAD TRUSTS: nothing, until the whole file has been read through
 * once (save_check) and its length and sum agree with that trailer. The old
 * load read each block straight into the live globals and deleted the file
 * afterwards, so a save cut short by a full or failing card came back as a
 * game built from whatever the stack and the last run left in RAM -- an
 * inventory count or a dlvl nothing else checks. Now a bad save is refused
 * before any of it reaches the game, and the player is asked about it just
 * as about another version's: the file is theirs.
 */

#include <string.h>
#include "game.h"
#include "platform.h"
#include "rng.h"
#include "level.h"
#include "monster.h"
#include "item.h"
#include "nexthack.h"
#include "wizard.h"       /* wiz (42) */

#define SAVE_NAME  "nexthack.sav"
#define SAVE_MAGIC 0x484Eu          /* 'N','H' */
#define SAVE_VER   43     /* 43: the Archeologist and the Caveman, pclass 8
                           * and 9 (2026-12). The bytes are 42's, so a 42
                           * save loads (SAVE_VER_MIN); but a 2.0.x binary
                           * would read class_name() past its 8-row table, so
                           * it must see another version and ask.
                           * 42: the Wizard of Yendor (2.0), wiz whole after
                           * amu_taken -- his slot is not saved: the restored
                           * level puts him back beside you (wiz_tick). An
                           * older save loads with him not yet woken: if the
                           * Amulet is out, he comes 50-150 turns on, as if
                           * it had just been taken.
                           * 41: amu_taken (2.0), one byte after the engraving:
                           * the Amulet having left Dlvl 50 is no longer the
                           * same as carrying it. A 40 save loads with it set
                           * from has_amulet, which was all it could mean.
                           * 40: the engraving underfoot -- el_x, el_y, el_life
                           * after door_passed. build_level wipes it, as a
                           * level change must, and a restore is one: a save
                           * on a burned Elbereth came back without it (#25).
                           * A 39 or 38 save loads with none, as before.
                           * 39: the passed doors -- door_passed (110 B) after
                           * the monster block, the last thing before the
                           * trailer, so a 38 save is 39 without it: it loads,
                           * every door shut (SAVE_VER_MIN). A 1.9.0 binary
                           * sees another version and asks.
                           * 38: stacks (1.9) -- obj_t grew a count, so the
                           * pack, the floor stashes and every byte after them
                           * moved; a 37 save gets the prompt. 37 never left
                           * the development branch. The wand of speed monster
                           * (otyp 83) and INTR_FAST came in the same unreleased
                           * version: 84 types keep id_known at 11 bytes.
                           * 37: restore ability (1.8) -- the attributes'
                           * peaks (at_peak, 6 B) joined the player block, so
                           * a 36 save's bytes no longer line up: it gets the
                           * prompt. The potion is otyp 82; 83 types still
                           * fit id_known's 11 bytes.
                           * 36: the two-handed sword, otyp 81. The bytes are
                           * 35's -- 82 types still fit id_known's 11 -- so a
                           * 35 save loads (SAVE_VER_MIN); but a 1.6.x binary
                           * reading a pack that holds one would index past
                           * its catalogue, so it must see another version and
                           * ask, not load.
                           * 35: the pick-axe digs sideways -- the level
                           * block ends with the dug-cell pool (385 B).
                           * 34: the classes -- the Tourist's camera makes 81
                           * types (id_known 11 bytes). 33: the tools --
                           * levels and shops place them, so
                           * a level's loot (and the kill masks after it)
                           * would no longer match an older save's. 32: the
                           * weapon ladder -- 75 types, id_known 10 bytes. 31: the artifacts -- art_given joined the
                           * player block, and 68+ types grew id_known to 9.
                           * 30 was 1.5's: the play RNG's state joined the
                           * player block and a length+sum trailer closes the
                           * file. 29 was
                           * 1.4's (the item batch: 60 types, id_known 8 bytes,
                           * the genocide mask); 28 1.3's; 27 the 1.0 freeze.
                           * An older save gets the 1.3.1 prompt. */
#define SAVE_VER_MIN 38   /* the oldest whose bytes this binary reads as its own */

struct save_hdr {
    uint16_t magic;
    uint8_t  ver;
};

struct save_player {
    uint16_t world_seed;
    int16_t  hero_x, hero_y;
    uint16_t dlvl, turns;
    uint8_t  php, pmaxhp;
    uint16_t gold;
    int16_t  nutrition;
    uint16_t xp;
    uint8_t  xlvl;
    uint8_t  has_amulet;
    uint8_t  st_conf, st_blind, st_sleep, st_poison;
    uint16_t pray_timeout;
    uint8_t  have_pet, pet_hp, pet_kills;
    uint8_t  luckstone_taken;
    uint16_t cnt_kills, cnt_corpses, cnt_reads, cnt_prayers;
    uint8_t  at_str, at_dex, at_con, at_int, at_wis, at_cha;
    uint8_t  pclass, intrinsics, pw, pmaxpw;
    uint8_t  known_spells;
    uint16_t max_dlvl;
    uint8_t  alignment;
    int8_t   luck;
    uint16_t rng;         /* the PLAY stream, so a restore picks up the dice
                           * where the save left them (build_level no longer
                           * rewinds it either -- see nexthack_lvl.c) */
    uint8_t  art_given;   /* which artifacts exist: each is unique */
    uint8_t  at_peak[6];  /* what restore ability puts back (37) */
};

/* Write seed + player + each module's state. Returns 1 on success. */
int save_game(void) __banked
{
    uint8_t h = file_create(SAVE_NAME);
    struct save_hdr    hdr;
    struct save_player p;
    uint16_t trail[2];

    if (h == FILE_ERR) return 0;
    file_bad = 0; file_len = 0; file_sum = 0;

    hdr.magic = SAVE_MAGIC; hdr.ver = SAVE_VER;
    file_write(h, &hdr, sizeof hdr);

    p.world_seed = world_seed;
    p.hero_x = (int16_t)hero_x; p.hero_y = (int16_t)hero_y;
    p.dlvl = dlvl;   p.turns = turns;
    p.php = php;     p.pmaxhp = pmaxhp;
    p.gold = gold;   p.nutrition = nutrition;
    p.xp = xp;       p.xlvl = xlvl; p.has_amulet = has_amulet;
    p.st_conf = st_conf;   p.st_blind = st_blind;
    p.st_sleep = st_sleep; p.st_poison = st_poison;
    p.pray_timeout = pray_timeout;
    p.have_pet = have_pet; p.pet_hp = pet_hp; p.pet_kills = pet_kills;
    p.luckstone_taken = luckstone_taken;
    p.cnt_kills = cnt_kills; p.cnt_corpses = cnt_corpses;
    p.cnt_reads = cnt_reads; p.cnt_prayers = cnt_prayers;
    p.at_str = at_str; p.at_dex = at_dex; p.at_con = at_con;
    p.at_int = at_int; p.at_wis = at_wis; p.at_cha = at_cha;
    p.pclass = pclass; p.intrinsics = intrinsics;
    p.pw = pw; p.pmaxpw = pmaxpw;
    p.known_spells = known_spells;
    p.max_dlvl = max_dlvl;
    p.alignment = alignment;
    p.luck = luck;
    p.rng = rng_get();
    p.art_given = art_given;
    memcpy(p.at_peak, at_peak, sizeof at_peak);
    file_write(h, &p, sizeof p);

    file_write(h, door_open, sizeof door_open);
    item_save(h);
    level_save(h);
    monster_save(h);
    file_write(h, door_passed, (MAXLVL + 1) * DOOR_BYTES);   /* 39 */
    file_write(h, &el_x, 1);                                 /* 40 */
    file_write(h, &el_y, 1);
    file_write(h, &el_life, 1);
    file_write(h, &amu_taken, 1);                            /* 41 */
    file_write(h, &wiz, sizeof wiz);                         /* 42 */
    trail[0] = file_len; trail[1] = file_sum;   /* taken before they count themselves */
    file_write(h, trail, sizeof trail);
    file_close(h);
    /* A short write -- a full or write-protected card -- used to be reported
     * as saved, and the title then loaded the stump. Now the stump goes and
     * the caller says so; the run is still in RAM and play goes on. */
    if (file_bad) { file_remove(SAVE_NAME); return 0; }
    return 1;
}

#define SV_OK      0
#define SV_NONE    1      /* no save on the card (or no card)       */
#define SV_VERSION 2      /* another version's: the 1.3.1 prompt    */
#define SV_DAMAGED 3      /* cut short, or its sum does not match   */

/* The first pass of a load: read the file through once, keeping nothing.
 * The header must be this version's; then every byte goes into a count and
 * a sum while the last four -- the trailer -- are held back in a window, and
 * the two must agree with it at the end. sv_len keeps the count for the
 * second pass, which must read exactly that much. */
static uint16_t sv_len;

static uint8_t save_check(void)
{
    uint8_t  buf[32], last[4], h, i;
    uint16_t got, len = 0, sum = 0;

    h = file_open(SAVE_NAME);
    if (h == FILE_ERR) return SV_NONE;
    got = file_read(h, buf, sizeof buf);
    if (got < sizeof(struct save_hdr)) { file_close(h); return SV_DAMAGED; }
    if (((struct save_hdr *)buf)->magic != SAVE_MAGIC ||
        ((struct save_hdr *)buf)->ver   >  SAVE_VER  ||
        ((struct save_hdr *)buf)->ver   <  SAVE_VER_MIN) { file_close(h); return SV_VERSION; }
    last[0] = last[1] = last[2] = last[3] = 0;
    do {
        for (i = 0; i < (uint8_t)got; i++) {
            sum += last[0];              /* the byte leaving the window is payload */
            last[0] = last[1]; last[1] = last[2]; last[2] = last[3];
            last[3] = buf[i];
        }
        len += got;
    } while ((got = file_read(h, buf, sizeof buf)) != 0);
    file_close(h);
    if (len < 4) return SV_DAMAGED;
    sv_len = (uint16_t)(len - 4);
    return ((uint16_t)(last[0] | (last[1] << 8)) == sv_len &&
            (uint16_t)(last[2] | (last[3] << 8)) == sum) ? SV_OK : SV_DAMAGED;
}

/* A save that cannot be loaded is named, and the player asked: the file is
 * theirs, not ours. n leaves it on the card -- for the older binary that
 * wrote it, or, if it is damaged, for a card that misread once and may read
 * it next time. (Before 1.3.1 another version's save was deleted without a
 * word; before this, a damaged one was loaded.) */
static void save_refused(uint8_t why)
{
    int k;
    tm_cls();
#ifdef __ZXNEXT
    if (why == SV_VERSION) {
        print_str(20,  9, "This saved game is from another", C_WHITE | C_BRIGHT);
        print_str(20, 10, "version and cannot be loaded.",   C_WHITE | C_BRIGHT);
        print_str(20, 14, "n keeps the file for the older",  C_CYAN | C_BRIGHT);
        print_str(20, 15, "version you saved it with.",      C_CYAN | C_BRIGHT);
    } else {
        print_str(20,  9, "This saved game is damaged or",   C_WHITE | C_BRIGHT);
        print_str(20, 10, "cut short and cannot be loaded.", C_WHITE | C_BRIGHT);
        print_str(20, 14, "n keeps the file: a card that",   C_CYAN | C_BRIGHT);
        print_str(20, 15, "misread once may read it later.", C_CYAN | C_BRIGHT);
    }
    print_str(20, 12, "Delete it and start fresh?  y/n", C_YELLOW | C_BRIGHT);
#else
    if (why == SV_VERSION) {
        print_str(1,  6, "This saved game is from",      C_WHITE | C_BRIGHT);
        print_str(1,  7, "another version and cannot",   C_WHITE | C_BRIGHT);
        print_str(1, 13, "n keeps it for the version",   C_CYAN | C_BRIGHT);
        print_str(1, 14, "that wrote it.",               C_CYAN | C_BRIGHT);
    } else {
        print_str(1,  6, "This saved game is damaged",   C_WHITE | C_BRIGHT);
        print_str(1,  7, "or cut short and cannot",      C_WHITE | C_BRIGHT);
#ifdef __MSX__
        print_str(1, 13, "n keeps it: a disk that",      C_CYAN | C_BRIGHT);
#else
        print_str(1, 13, "n keeps it: a card that",      C_CYAN | C_BRIGHT);
#endif
        print_str(1, 14, "misread may read it later.",   C_CYAN | C_BRIGHT);
    }
    print_str(1,  8, "be loaded.",                   C_WHITE | C_BRIGHT);
    print_str(1, 10, "Delete it and start fresh?",   C_YELLOW | C_BRIGHT);
    print_str(1, 11, "y / n",                        C_YELLOW | C_BRIGHT);
#endif
    key_wait_up();
    do { k = getkey(); } while (k != 'y' && k != 'Y' && k != 'n' && k != 'N');
    key_wait_up();
    if (k == 'y' || k == 'Y') file_remove(SAVE_NAME);
    map_dirty = 1;              /* the prompt drew over the playfield */
}

/* The engraving as saved (40): x, y, life. Held until load_resume, because
 * the build_level between them wipes el_life. */
static uint8_t sv_el[3];

/* Load a saved game and delete the file (so it cannot be reloaded - the
 * NetHack anti-save-scum rule). Returns 1 if a valid save was restored. On 0
 * the file is where it was, and so is the world the title seeded; the rest
 * of the game in RAM may be half loaded, which main's new_game(0) resets. */
int load_game(void) __banked
{
    struct save_hdr    hdr;
    struct save_player p;
    uint16_t ws = world_seed, rs = rng_get();
    uint8_t h, v = save_check();

    if (v == SV_NONE) return 0;
    if (v != SV_OK) { save_refused(v); return 0; }

    /* The second pass reads what the first has just proved whole. */
    h = file_open(SAVE_NAME);
    if (h == FILE_ERR) return 0;
    file_len = 0;
    file_read(h, &hdr, sizeof hdr);
    file_read(h, &p, sizeof p);
    world_seed = p.world_seed;
    hero_x = p.hero_x; hero_y = p.hero_y;
    dlvl = p.dlvl;     turns = p.turns;
    php = p.php;       pmaxhp = p.pmaxhp;
    gold = p.gold;     nutrition = p.nutrition;
    xp = p.xp;         xlvl = p.xlvl; has_amulet = p.has_amulet;
    st_conf = p.st_conf;   st_blind = p.st_blind;
    st_sleep = p.st_sleep; st_poison = p.st_poison;
    pray_timeout = p.pray_timeout;
    have_pet = p.have_pet; pet_hp = p.pet_hp; pet_kills = p.pet_kills;
    luckstone_taken = p.luckstone_taken;
    cnt_kills = p.cnt_kills; cnt_corpses = p.cnt_corpses;
    cnt_reads = p.cnt_reads; cnt_prayers = p.cnt_prayers;
    at_str = p.at_str; at_dex = p.at_dex; at_con = p.at_con;
    at_int = p.at_int; at_wis = p.at_wis; at_cha = p.at_cha;
    pclass = p.pclass; intrinsics = p.intrinsics;
    pw = p.pw; pmaxpw = p.pmaxpw;
    known_spells = p.known_spells;
    max_dlvl = p.max_dlvl;
    alignment = p.alignment;
    luck = p.luck;
    art_given = p.art_given;
    memcpy(at_peak, p.at_peak, sizeof at_peak);
    rng_set(p.rng);             /* main's build_level keeps it (nexthack_lvl.c) */
    dead = 0; won = 0;

    file_read(h, door_open, sizeof door_open);
    item_load(h);
    level_load(h);
    monster_load(h);
    if (hdr.ver >= 39) file_read(h, door_passed, (MAXLVL + 1) * DOOR_BYTES);
    else               memset(door_passed, 0, (MAXLVL + 1) * DOOR_BYTES);
    sv_el[2] = 0;                       /* an older save: no engraving */
    if (hdr.ver >= 40) file_read(h, sv_el, 3);
    amu_taken = has_amulet;             /* before 41 it never left the pack */
    if (hdr.ver >= 41) file_read(h, &amu_taken, 1);
    memset(&wiz, 0, sizeof wiz);        /* before 42 he had not woken */
    if (hdr.ver >= 42) file_read(h, &wiz, sizeof wiz);
    file_close(h);
    /* ...and must have read all of it. Short, the card misread this time
     * round; long or short, the bytes are not the layout their version
     * says. Either way the file was consumed on a load that never finished
     * -- now it is not, and the player is asked as for a damaged one. */
    if (file_len != sv_len) {
        world_seed = ws; rng_set(rs);
        save_refused(SV_DAMAGED);
        return 0;
    }
    file_remove(SAVE_NAME);
    return 1;
}

/* #24: the level comes back as it was born, every monster where it spawned,
 * and the hero where they stood when they saved -- which can be a spawn's own
 * square, one lured away and its place taken. Whoever stands on the hero
 * steps aside to the nearest free square: a position only, no dice and no
 * slot moved, so neither the generation nor mon_dead can tell. A hostile
 * never steps into a shop, which is the keeper's floor.
 *
 * Nearest as the crow flies, ring after ring until a square is free: the
 * first version looked two squares out and, finding them all taken, left the
 * monster standing on you. A ring may reach past a wall; a monster set down
 * on the other side walks back like any other. */
static void off_hero(void)
{
    uint8_t i, r, side, dx, dy, x, y, hx = (uint8_t)hero_x, hy = (uint8_t)hero_y;
    uint16_t k;
    for (i = 0; i < mcount; i++) {
        if (!m_alive[i] || m_x[i] != hx || m_y[i] != hy) continue;
        for (r = 1; r < MAPW; r++) {        /* the 8 around, the 16 beyond, ... */
            side = (uint8_t)(2 * r + 1);
            for (k = 0; k < (uint16_t)side * side; k++) {
                dx = (uint8_t)(k % side); dy = (uint8_t)(k / side);
                if (dx && dy && dx < side - 1 && dy < side - 1)
                    continue;                       /* inside: an inner ring's */
                x = (uint8_t)(hx + dx - r);         /* off the map wraps to */
                y = (uint8_t)(hy + dy - r);         /* rock: not walkable   */
                if ((x == hx && y == hy) || !walkable(terrain(x, y)) ||
                    monster_at(x, y) >= 0 ||
                    (m_type[i] != MON_KEEPER && shop_in_room(x, y))) continue;
                m_x[i] = x; m_y[i] = y;
                goto moved;
            }
        }
    moved: ;
    }
}

/* What follows a load: the saved depth regenerated, the hero settled in it,
 * the dog brought back. mainentry.c's three calls became this one, which
 * also keeps the resident half from growing for #24. */
void load_resume(void) __banked
{
    build_level();              /* regenerate the saved depth */
    el_x = sv_el[0];            /* #25: the engraving build_level wiped, put  */
    el_y = sv_el[1];            /* back -- its turns left, or EL_BURNED       */
    el_life = sv_el[2];
    secrets_underfoot();        /* a pre-1.8 save may stand in a doorway
                                 * that is a secret door now: open it */
    off_hero();                 /* #24 */
    place_pet();                /* and bring the dog back to your side */
}
