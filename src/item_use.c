/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Leonardo Roman da Rosa */
/* item_use.c - the verbs that ACTIVATE or CONSUME an item: quaff (and drink
 * from a fountain), eat (and the corpse effects), read, throw, zap.
 *
 * Split out of item.c when its bank filled: PAGE_28 was down to 163 B on the
 * Next and BANK_0 to 240 B on the 128K, and item.c sat alone in both, so no
 * relocation could help -- the same shape as nexthack_lvl.c. These were the
 * right cut because none of them needs a POINTER into item.c's catalogue. They
 * print with their own literals, and what they need from the catalogue is a
 * value (a prop, a class) that crosses by item_obj_prop/item_obj_cls. The item
 * menu they open, select_item, stays in item.c beside the names it prints, and
 * derives its own prompt from the class so no literal of ours crosses into it.
 * The whole rule, and the API, are in item_int.h.
 *
 * Nothing else changed about these functions: their calls into spells.c,
 * monster_ai.c and nexthack_lvl.c were already cross-bank before the move. */

#include "item.h"
#include "item_int.h"    /* obj_t, inv, O_* ids, and item.c's __banked API    */
#include "game.h"        /* hero_x/y, php, pmaxhp, weapon_dmg, armor_def, ac */
#include "platform.h"    /* drawing, messages, getkey                        */
#include "level.h"       /* terrain, level_random_floor                      */
#include "monster.h"     /* monster_at, hit_monster, m_sleep, pet_idx        */
#include "spells.h"      /* learn_spell ('r' on a spellbook)                 */
#include "nexthack.h"    /* build_level (wand of digging descends a level)   */
#include "rng.h"         /* rn2, world_seed                                  */
#include "sfx.h"         /* sound effects                                    */
#include "wizard.h"      /* WIZ_CH: never genocided (2.0)                    */

/* Drink from the fountain the hero stands on. A worthy blade may draw
 * Excalibur from the depths (NetHack's dip, folded into the quaff); else the
 * water blesses or curses at random. Sets acted/turns itself. */
static void quaff_fountain(void)
{
    uint8_t i;
    acted = 1; turns++;

    /* the Lady of the Lake: a Valkyrie of level 5+ wielding a plain long sword
     * may draw Excalibur -- once a game, as in NetHack. Before art_given, a
     * second long sword dipped made a second Excalibur. */
    if (pclass == PC_VALKYRIE && xlvl >= 5 && !(art_given & ART_EXCAL)) {
        for (i = 0; i < inv_count; i++) {
            if (inv[i].worn && inv[i].otyp == O_LONGSW) {
                if (rn2(3) == 0) {
                    inv[i].otyp = O_EXCALIBUR;
                    inv[i].buc = BUC_BLESS | BUC_KNOWN;
                    inv[i].ero = 0;
                    art_given |= ART_EXCAL;
                    item_id_set(O_EXCALIBUR);
                    item_recompute_gear();
                    msg("A hand offers up Excalibur!");
                    return;
                }
                break;
            }
        }
    }

    switch (rn2(6)) {
    case 0: case 1:                      /* cool, clear water */
        ADD_SAT8(php, rn2(5) + 2);
        if (php > pmaxhp) php = pmaxhp;
        msg("The water is cool and clear.");
        break;
    case 2:                              /* murky water */
        if (poison_res()) { msg("This water tastes stale."); }
        else { ADD_SAT8(st_poison, rn2(4) + 3);
               msg("Yecch!  Foul, murky water."); }
        break;
    case 3:                              /* coins glinting at the bottom */
        { uint16_t amt = (uint16_t)(rn2(30) + 5);
          if (gold > (uint16_t)(60000u - amt)) gold = 60000u;  /* clamp, 16-bit */
          else                                 gold = (uint16_t)(gold + amt);
          msg_num("You scoop up ", amt, " gold pieces."); }
        break;
    case 4:                              /* the fountain dries up -- for good:
                                          * place_fountain puts it back on every
                                          * visit, and the record undoes that */
        lvl[hero_y][hero_x] = '.';
        dug_add((uint8_t)hero_x, (uint8_t)(hero_y | DUG_FLOOR));
        map_flush = 1;                   /* +zx: the '{' cell changed */
        msg("The fountain dries up!");
        break;
    default:
        msg("The water tastes flat.");
        break;
    }
}

/* the six attributes, in at_peak[]'s order (game.h) */
static uint8_t *const at[6] = { &at_str, &at_dex, &at_con,
                                &at_int, &at_wis, &at_cha };

/* +1 to attribute k. Past its peak it carries the peak up with it; below,
 * it only climbs back towards it, as NetHack's adjattrib does. */
static void at_gain(uint8_t k)
{
    uint8_t *a = at[k], *p = &at_peak[k];
    if (++*a > *p) *p = *a;
}

/* the same, for the magic trap's Cha (trap.c): every gain goes through here */
void item_at_gain(uint8_t k) __banked { at_gain(k); }

/* A potion of gain ability: +1 to one attribute at random -- blessed, all
 * six -- capped at 18, with NetHack's lines. Cursed does nothing; a floor
 * potion is never cursed, but an altar can make one so, and bless one too
 * (drop_at_feet), which is how the blessed kind is had. */
static void gain_ability(uint8_t buc)
{
    static const char *const feel[6] = {
        "You feel strong!", "You feel agile!", "You feel tough!",
        "You feel smart!",  "You feel wise!",  "You feel charismatic!"
    };
    uint8_t i, k, n = 0;
    if (buc != BUC_CURSE) {
        if (buc == BUC_BLESS) {
            for (i = 0; i < 6; i++)
                if (*at[i] < 18) { at_gain(i); n++; }
            if (n) { msg("You feel better in every way!"); return; }
        } else {
            k = (uint8_t)rn2(6);            /* a random one that has room */
            for (i = 0; i < 6; i++, k = (uint8_t)(k == 5 ? 0 : k + 1))
                if (*at[k] < 18) { at_gain(k); msg(feel[k]); return; }
        }
    }
    msg("You feel no different.");
}

/* A potion of restore ability (1.8), NetHack's: from a random start, the
 * first attribute below its peak goes all the way back -- blessed, every
 * one. Cursed does nothing (NetHack's line, cut to the 128K's 32 columns).
 * The only thing that lowers one is the cursed throne (throne.c lose_attr),
 * which leaves the peak where it was. */
static void restore_ability(uint8_t buc)
{
    uint8_t i, k, *a, p;
    if (buc == BUC_CURSE) { msg("Ulch!  You feel mediocre!"); return; }
    k = (uint8_t)rn2(6);
    for (i = 6; i; i--) {
        a = at[k]; p = at_peak[k];
        if (*a < p) {
            *a = p;
            if (buc != BUC_BLESS) break;
        }
        if (++k == 6) k = 0;
    }
    msg(buc == BUC_BLESS ? "Wow!  This makes you feel great!"
                         : "Wow!  This makes you feel good!");
}

void use_gain_ability(void) __banked { gain_ability(BUC_UNC); }

void do_quaff(void) __banked
{
    int s;
    uint8_t ot, buc;

    if (lvl[hero_y][hero_x] == CH_SINK) {   /* a sink (1.8): drink from it? */
        int k;
        msg("Drink from the sink? y/n");
        key_wait_up();
        k = getkey();
        key_wait_up();
        if (k == 'y' || k == 'Y') { quaff_sink(); return; }
    }
    if (lvl[hero_y][hero_x] == '{') {    /* standing on a fountain: drink it? */
        int k;
        msg("Drink from the fountain? y/n");
        key_wait_up();
        k = getkey();
        key_wait_up();
        if (k == 'y' || k == 'Y') { quaff_fountain(); return; }
        /* else fall through to drinking a carried potion */
    }

    s = select_item('!');
    if (s == -1) { msg("You have no potions to drink."); return; }
    if (s == -2) { msg("Never mind."); return; }
    ot  = inv[s].otyp;
    buc = (uint8_t)buc_st(&inv[s]);
    if (ot == O_CONFUSION) {
        ADD_SAT8(st_conf, rn2(15) + 15);
        msg("Huh?  What?  Where am I?");
    } else if (ot == O_SLEEPING) {
        if ((intrinsics & INTR_SLEEP_RES) || (ring_fx & RF_FREEACT)) {
            msg("You yawn.");           /* sleep resistance shrugs it off --
                                         * and free action, as in NetHack */
            if (!(intrinsics & INTR_SLEEP_RES)) ring_noticed(RF_FREEACT);
        } else {
            ADD_SAT8(st_sleep, rn2(8) + 5);
            msg("You suddenly fall asleep!");
        }
    } else if (ot == O_BLINDNESS) {
        ADD_SAT8(st_blind, rn2(40) + 30);
        map_dirty = 1;                      /* redraw: the world goes dark */
        msg("Darkness falls around you.");
    } else if (ot == O_GAINLVL) {
        msg("You feel more experienced!");
        level_up();     /* monster_ai owns the XP curve ("Welcome to...") */
    } else if (ot == O_PGAINABIL) {
        gain_ability(buc);
    } else if (ot == O_PRESTABIL) {
        restore_ability(buc);
    } else if (ot == O_PGAINENRG) {
        /* NetHack's +d5-ish to the pool, and the pool refilled; 60 is the
         * cap the altar's boon already keeps */
        uint8_t g = (uint8_t)(rn2(4) + 2);
        if (pmaxpw < 60)     /* the altar's boon can leave it at 61: never lower it */
            pmaxpw = (uint8_t)(pmaxpw + g > 60 ? 60 : pmaxpw + g);
        pw = pmaxpw;
        msg("Magic courses through you!");
    } else if (ot == O_PFULLHEAL) {
        /* NetHack's: every HP back, and the overflow raises the maximum by
         * 4 (8 blessed, none cursed); unless cursed it clears the eyes */
        uint8_t up = (uint8_t)(buc == BUC_BLESS ? 8 : buc == BUC_CURSE ? 0 : 4);
        pmaxhp = (uint8_t)(pmaxhp + up > 250 ? (pmaxhp > 250 ? pmaxhp : 250)
                                             : pmaxhp + up);
        php = pmaxhp;
        if (st_blind && buc != BUC_CURSE) { st_blind = 0; map_dirty = 1; }
        msg("You feel completely healed.");
    } else {                                /* healing / extra healing */
        uint8_t heal = (uint8_t)(rn2(6) + item_obj_prop(ot));
        if (ot == O_EXHEAL) {
            if (pmaxhp < 250) pmaxhp++;
            msg("You feel much healthier!");
        } else {
            msg("You feel much better.");
        }
        ADD_SAT8(php, heal);
        if (php > pmaxhp) php = pmaxhp;
    }
    item_id_set(ot);                 /* drinking it identifies the type */
    item_use_one((uint8_t)s);
    sfx_quaff();
    acted = 1; turns++;
}

/* "You are what you eat": a corpse feeds less than a ration but some flesh
 * teaches the body something -- or punishes it. The NetHack classics. */
static void eat_corpse(char mch)
{
    if (mch == 'S' || mch == 'k' || mch == 's') {  /* poisonous flesh */
        if (poison_res())
            msg("Ecch.  No harm done.");
        else if (rn2(3) == 0) {
            intrinsics |= INTR_POISON_RES;
            msg("You feel healthy!");
        } else {
            ADD_SAT8(st_poison, 8);
            msg("Ecch - that was poisonous!");
        }
    } else if (mch == 'i') {                     /* homunculus: sleepy flesh */
        if (intrinsics & INTR_SLEEP_RES)
            msg("You eat.  Chewy.");
        else if (rn2(2)) {
            intrinsics |= INTR_SLEEP_RES;
            msg("You feel wide awake!");
        } else {
            ADD_SAT8(st_sleep, rn2(4) + 3);
            msg("You doze off...");
        }
    } else if (mch == 'e') {                     /* floating eye: the classic */
        intrinsics |= INTR_TELEPATHY;
        map_dirty = 1;               /* if already blind, sense them at once */
        msg("You feel a strange awareness!");
    } else if (mch == 'Q') {                     /* quantum mechanic (1.9): NetHack's */
        intrinsics ^= INTR_FAST;                 /* speed toggle */
        msg((intrinsics & INTR_FAST) ? "You feel yourself speed up."
                                     : "You feel yourself slow down.");
    } else if (mch == 'a' || mch == 'P') {       /* acid blob, pudding: burns going down */
        if (php > 2) php = (uint8_t)(php - 2);
        msg("Acrid!  It burns.");
    } else if (mch == 'D') {                     /* dragon flesh hardens the blood */
        intrinsics |= INTR_POISON_RES;
        msg("You feel healthy!");
    } else if (mch == 'W') {                     /* the wraith: NetHack's prize */
        msg("You feel more experienced!");
        level_up();                              /* "Welcome to a new level!" */
    } else if ((mch == 'l' || mch == 'n') &&     /* fey flesh: teleportitis, at */
               !(intrinsics & INTR_TPORT) &&     /* NetHack's level/10 odds --  */
               rn2(10) < (uint8_t)(mch == 'l' ? 5 : 3)) {  /* 5 and 3 */
        intrinsics |= INTR_TPORT;
        msg("You feel very jumpy.");
    } else {
        msg("You eat.  Not bad.");
    }
}

void do_eat(void) __banked
{
    int s = select_item('%');
    if (s == -1) { msg("You have nothing to eat."); return; }
    if (s == -2) { msg("Never mind."); return; }
    if (nutrition > 1200) {
        msg("You are too full to eat now.");
        return;
    }
    if (inv[s].otyp == O_CORPSE) {
        char mch = (char)inv[s].ench;
        item_use_one((uint8_t)s);
        nutrition += 250;                    /* lean fare next to a ration */
        if (nutrition > 1500) nutrition = 1500;
        cnt_corpses++;              /* flesh breaks Vegetarian (conducts) */
        eat_corpse(mch);
    } else if (inv[s].otyp == O_CARROT) {
        item_use_one((uint8_t)s);
        nutrition += 50;                     /* a snack, not a meal */
        if (nutrition > 1500) nutrition = 1500;
        if (BLIND_ILL()) {                   /* NetHack's carrot: the eyes clear */
            st_blind = 0;
            map_dirty = 1;                   /* redraw: the world comes back */
            msg("Your vision clears!");
        } else {
            msg("Crunchy.  Good for the eyes.");
        }
    } else {
        nutrition += 800;
        if (nutrition > 1500) nutrition = 1500;
        item_use_one((uint8_t)s);
        msg("You eat.  Delicious!");
    }
    sfx_eat();
    acted = 1; turns++;
}

/* The scroll of genocide: name a monster by its letter and the dungeon never
 * sends another -- those on this level die where they stand, and so does your
 * dog if you name dogs, as in NetHack. Cursed, it runs backwards: a pack of
 * whatever you named arrives around you. The shopkeeper and the Amulet's
 * guardian are beyond it; the mimic's two letters are one monster. */
static void genocide(uint8_t cursed)
{
    uint8_t tries, i;
    int k;
    char ch = 0;
    msg("Genocide what? (a letter)");
    for (tries = 0; tries < 3 && !ch; tries++) {
        key_wait_up();
        k = getkey();
        key_wait_up();
        if (k == MON_KEEPER || k == 'M' || k == WIZ_CH) {
            msg("That one is beyond your power.");
            return;
        }
        if (k > ' ' && k < 127 && mon_find((char)k)->ch == (char)k)
            ch = (char)k;               /* mon_find falls back to the rat */
        else
            msg("No such creature.  Which letter?");
    }
    if (!ch) { msg("The scroll turns to dust."); return; }
    if (ch == 'x') ch = 'm';            /* the hidden mimic's letter */
    if (cursed) {
        if (summon_near(ch, (uint8_t)(4 + rn2(3))))   /* NetHack sends four to six */
            msg2("The ", mon_name(ch), " horde comes!");
        else                 msg("You hear a distant rumble.");
        return;
    }
    mon_geno_set(ch);
    if (ch == 'm') mon_geno_set('x');
    for (i = 0; i < mcount; i++) {
        if (!m_alive[i]) continue;
        if (m_type[i] != ch && !(ch == 'm' && m_type[i] == 'x')) continue;
        m_alive[i] = 0;
        drop_held(i);           /* a nymph's pocket empties where she stood --
                                 * or the next monster to take her slot held it */
        if ((int8_t)i == pet_idx) { pet_idx = -1; have_pet = 0; pet_hp = 0; }
    }
    map_flush = 1;                      /* +zx: they vanish across the map */
    msg2("Wiped out: ", mon_name(ch), ".");
}

/* The scroll of charging: blessed fills a wand to the brim, uncursed adds
 * three to five, cursed drains it dry. With no wand to charge it charges YOU
 * -- your power comes back, NetHack's confused-reading gift, so the scroll is
 * never a blank. Nine is the brim: the charges show as one digit. */
void use_genocide(void) __banked { genocide(0); }

static void charging(uint8_t buc)
{
    int w = select_item('C');
    if (w == -1) { pw = pmaxpw; msg("You feel charged up!"); return; }
    if (w == -2) { msg("Never mind."); return; }
    if (buc == BUC_CURSE) { inv[w].ench = 0; msg("It is drained!"); return; }
    if (inv[w].otyp == O_CAMERA) {         /* film, not a wand's few charges */
        uint8_t n = (uint8_t)(inv[w].ench + (buc == BUC_BLESS ? 30 : 10 + rn2(10)));
        inv[w].ench = (int8_t)(n > 99 ? 99 : n);
        msg("Your camera is reloaded.");
        return;
    }
    if (buc == BUC_BLESS) {
        inv[w].ench = 9;
    } else {
        inv[w].ench = (int8_t)(inv[w].ench + 3 + rn2(3));
        if (inv[w].ench > 9) inv[w].ench = 9;
    }
    msg("Your wand glows blue.");
}

/* Reading scare monster (NetHack's seffects): every monster within seven
 * squares is frozen in terror for a few turns -- this game has no fleeing, so
 * the fright is a short doze (m_sleep counts it down; any blow ends it).
 * Confused or cursed, it does the opposite: everything near wakes. The pet,
 * the peaceful and the shopkeeper are not its business. */
static void scare_read(uint8_t bad)
{
    uint8_t i;
    for (i = 0; i < mcount; i++) {
        int dx = (int)m_x[i] - hero_x, dy = (int)m_y[i] - hero_y;
        if (!m_alive[i] || (int8_t)i == pet_idx || m_peace[i] ||
            m_type[i] == MON_KEEPER) continue;
        if (dx < -7 || dx > 7 || dy < -7 || dy > 7) continue;
        if (bad)               m_sleep[i] = 0;
        else if (!m_sleep[i])  m_sleep[i] = (uint8_t)(rn2(4) + 3);
    }
    msg(bad ? "You hear sad wailing." : "You hear maniacal laughter.");
}

void do_read(void) __banked
{
    int s = select_item('?');
    uint8_t ot, buc;

    if (s == -1) { msg("You have nothing to read."); return; }
    if (s == -2) { msg("Never mind."); return; }
    ot = inv[s].otyp;
    if (item_obj_cls(ot) == '&') {      /* a spellbook: study it (it survives) */
        cnt_reads++;                    /* studying breaks Illiterate too */
        learn_spell(item_obj_prop(ot));
        acted = 1; turns++;
        return;
    }
    cnt_reads++;                /* scrolls break Illiterate (conducts) */
    buc = (uint8_t)buc_st(&inv[s]);  /* before it leaves the pack */
    item_id_set(ot);                 /* reading it identifies the type */
    item_use_one((uint8_t)s);
    sfx_magic();
    if (ot == O_MAPPING) {
        if (buc == BUC_BLESS) secrets_reveal_doors();   /* NetHack's blessed map */
        fov_reveal();
        map_flush = 1;   /* +zx: seen-bits changed but vis didn't -- show the map */
        msg("The level map fills your mind!");
    } else if (ot == O_IDENTIFY) {
        /* NetHack's blessed identify, simplified for the Z80: the whole pack.
         * Every carried type is learned and every BUC state revealed. */
        uint8_t i;
        for (i = 0; i < inv_count; i++) {
            item_id_set(inv[i].otyp);
            inv[i].buc |= BUC_KNOWN;
        }
        msg("You feel knowledgeable!");
    } else if (ot == O_TELEPORT) {
        msg("You feel a wrenching sensation.");
        hero_teleport();                /* where a ring of control asks */
    } else if (ot == O_ENCHW || ot == O_ENCHA) {
        /* sharpen the wielded weapon / temper the worn armour (+1, derust) */
        char cls = (ot == O_ENCHW) ? ')' : '[';
        int i = item_pick_worn(cls);        /* any worn piece, not always the first */
        uint8_t hit = 0;
        if (i >= 0) {
            if (buc == BUC_CURSE) {         /* NetHack's cursed enchantment: -1 */
                if (inv[i].ench > -3) inv[i].ench--;
            } else {
                if (inv[i].ench < 5) inv[i].ench++;
                inv[i].ero = 0;
            }
            item_recompute_gear();
            hit = 1;
        }
        if (!hit)                msg(ot == O_ENCHW ? "Your hands itch." : "Your skin itches.");
        else if (buc == BUC_CURSE) msg(ot == O_ENCHW ? "Your weapon glows black!"
                                                     : "Your armor glows black!");
        else                     msg(ot == O_ENCHW ? "Your weapon glows blue!"
                                                     : "Your armor glows silver!");
    } else if (ot == O_SGENO) {
        genocide((uint8_t)(buc == BUC_CURSE));
    } else if (ot == O_SCHARGE) {
        charging(buc);
    } else if (ot == O_SDESTROY) {
        item_destroy_armor();
    } else if (ot == O_SAMNESIA) {
        fov_forget();                   /* this level's map ... */
        item_forget_ids();              /* ... and a third of the looks */
        map_dirty = 1;                  /* +zx: repaint the forgotten map */
        msg("Who was that Maud person anyway?");
    } else if (ot == O_SSCARE) {
        scare_read((uint8_t)(st_conf || buc == BUC_CURSE));
    } else if (ot == O_SGOLD) {
        /* every '$' on the level joins the map; confused or cursed, NetHack's
         * gold detection finds the traps instead */
        if (st_conf || buc == BUC_CURSE)
            msg(trap_detect() ? "You feel entrapped." : "Your toes stop itching.");
        else {
            uint8_t n = fov_reveal_char('$');
            map_flush = 1;              /* +zx: seen-bits changed, as mapping */
            msg(n ? "You feel greedy, and sense gold!" : "You feel materially poor.");
        }
    } else {                            /* O_RMCURSE */
        if (buc == BUC_CURSE) msg("You feel like you need help.");
        else msg(pray_uncurse(1) ? "Your burdens are lifted."
                                 : "Nothing happens.");
    }
    acted = 1; turns++;
}

/* read one movement key into a unit direction; 0 if it was not a direction.
 * '>' is none either, but the pick-axe asks for it: it answers 0 with *dy set
 * to DIR_DOWN, which every other caller ignores with the rest of a refusal.
 * '.' is yourself, the same way (DIR_SELF): only the wand of speed monster
 * takes it. */
#define DIR_DOWN 2
#define DIR_SELF 3
static int read_dir(int *dx, int *dy)
{
    int k;
    key_wait_up();
    k = getkey();
    key_wait_up();
    *dx = 0; *dy = 0;
    switch (k) {
        case 'h': case  8: *dx = -1; break;
        case 'l': case  9: *dx = +1; break;
        case 'j': case 10: *dy = +1; break;
        case 'k': case 11: *dy = -1; break;
        case 'y': *dx = -1; *dy = -1; break;
        case 'u': *dx = +1; *dy = -1; break;
        case 'b': *dx = -1; *dy = +1; break;
        case 'n': *dx = +1; *dy = +1; break;
        case '.': *dy = DIR_SELF; return 0;
        case '>': *dy = DIR_DOWN;   /* fall through: no direction */
        default: return 0;
    }
    return 1;
}

/* ---- the tools ('a', 1.6) ---- */

/* The skeleton key on a locked door: NetHack's odds for it, 70 + Dex in a
 * hundred a try, each try a turn. The door is forced for good, as the boot
 * and the wand of opening force it (door_unlock). */
static void apply_key(void)
{
    int dx, dy, x, y;
    msg("In what direction?");
    if (!read_dir(&dx, &dy)) { msg("Never mind."); return; }
    x = hero_x + dx; y = hero_y + dy;
    acted = 1; turns++;
    if (terrain(x, y) != '+')                 { msg("You see no door there."); return; }
    if (!door_locked((uint8_t)x, (uint8_t)y)) { msg("This door is not locked."); return; }
    if (rn2(100) < (uint8_t)(70 + at_dex)) {
        door_unlock((uint8_t)x, (uint8_t)y);
        msg("Klick!  The door unlocks.");
    } else {
        msg("You fail to unlock the door.");
    }
}

/* The pick-axe digs where you point it, as NetHack's does. '>' is DOWN: the
 * wand of digging's hole, in five turns. A direction cuts through rock or a
 * wall in three, and the cell stays open (dug_add: the level remembers it).
 * Either way the rest loop carries the work (dig_start, nexthack.c) -- a
 * monster coming into view stops it, and 'a' at the same spot carries on.
 * Refused: a door (kick it, or use a key), a shop's walls, the map's edge,
 * and the Amulet's floor, whose temple NetHack makes undiggable too. */
static void apply_pick(void)
{
    int dx, dy;
    uint8_t x = (uint8_t)hero_x, y = (uint8_t)hero_y;
    char c;
    const char *no = 0;
    msg("Dig in what direction?");
    if (read_dir(&dx, &dy)) {
        x += (uint8_t)dx; y += (uint8_t)dy;
        c = terrain(x, y);
        if (IS_DOOR(c)) no = "You cannot dig through a door.";
        else if (c != ' ' && c != '-' && c != '|') no = "You swing at thin air.";
        /* 1..MAPW-2 by one unsigned compare: the outer ring stays rock */
        else if ((uint8_t)(x - 1) >= MAPW - 2 || (uint8_t)(y - 1) >= MAPH - 2 ||
                 shop_in_room(x, y) || dlvl == DLVL_AMULET || dlvl == DLVL_ASTRAL)
            no = (c == ' ') ? "This rock is too hard to dig." : "This wall is too hard to dig.";
    } else if (dy != DIR_DOWN) no = "Never mind.";
    else {
        c = item_hero_floor();      /* what lies there is no obstacle (2.1.2) */
        if (AT_BOTTOM(dlvl) || shop_in_room(x, y)) no = "The floor here is too hard.";
        else if (c != '.' && c != '#' && c != CH_GRAVE) no = "You cannot dig here.";
    }
    if (no) { msg(no); return; }
    acted = 1; turns++;
    msg(dig_start(x, y) ? "You continue digging." : "You start digging.");
}

/* The magic whistle brings your dog to your side, wherever it is on the
 * level. */
static void apply_whistle(void)
{
    int dx, dy;
    msg("You blow a strange whistle.");
    if (pet_idx < 0 || !m_alive[(uint8_t)pet_idx]) return;
    for (dy = -1; dy <= 1; dy++)
        for (dx = -1; dx <= 1; dx++) {
            int x = hero_x + dx, y = hero_y + dy;
            char t = terrain(x, y);
            if ((dx | dy) == 0 || !walkable(t) || IS_DOOR(t) || monster_at(x, y) >= 0)
                continue;
            m_x[(uint8_t)pet_idx] = (uint8_t)x;
            m_y[(uint8_t)pet_idx] = (uint8_t)y;
            map_flush = 1;              /* +zx: it may come from far away */
            return;
        }
}

/* The unicorn horn mends what ails you -- confusion, poison, blindness that
 * is not a blindfold's -- every ailment when blessed, each two times in
 * three otherwise. Cursed, it is NetHack's: it makes you ill instead. */
static void apply_horn(uint8_t buc)
{
    uint8_t n = 0;
    if (buc == BUC_CURSE) {
        if (rn2(2)) { ADD_SAT8(st_conf, rn2(10) + 10); msg("You feel rather light-headed."); }
        else        { ADD_SAT8(st_blind, rn2(20) + 10); map_dirty = 1;
                      msg("Darkness falls around you."); }
        return;
    }
    if (st_conf   && (buc == BUC_BLESS || rn2(3))) { st_conf = 0;   n++; }
    if (st_poison && (buc == BUC_BLESS || rn2(3))) { st_poison = 0; n++; }
    if (st_blind && !blindfolded && (buc == BUC_BLESS || rn2(3))) {
        st_blind = 0; map_dirty = 1; n++;
    }
    msg(n ? "You feel better." : "Nothing seems to happen.");
}

/* The blindfold goes on and comes off with 'a'. On, you are blind for as
 * long as you wear it (upkeep keeps st_blind topped up): no floating eye can
 * catch your gaze, and with telepathy every monster on the level shows. A
 * cursed one stays on, as any cursed thing you wear. */
static void apply_blindfold(uint8_t s)
{
    if (inv[s].worn) {
        if (buc_st(&inv[s]) == BUC_CURSE) {
            inv[s].buc |= BUC_KNOWN;
            msg("The blindfold will not come off!");
            return;
        }
        inv[s].worn = 0;
        item_recompute_gear();
        if (st_blind <= 2) { st_blind = 0; map_dirty = 1; }   /* not a potion's */
        msg("You take off the blindfold.");
    } else {
        inv[s].worn = 1;
        inv[s].buc |= BUC_KNOWN;
        item_recompute_gear();
        if (st_blind < 2) st_blind = 2;
        map_dirty = 1;                  /* +zx: the world goes dark now */
        msg("You are now wearing a blindfold.");
    }
}

/* The Tourist's expensive camera: the flash blinds the first monster in
 * line for 5..14 turns. Blind, it cannot find you -- it wanders and never
 * strikes (monster_ai.c) -- and it cannot dodge you. A charge a flash. */
static void apply_camera(uint8_t s)
{
    int dx, dy, x, y, r, mi;
    if (inv[s].ench <= 0) { msg("The camera is out of charges."); return; }
    msg("In what direction?");
    if (!read_dir(&dx, &dy)) { msg("Never mind."); return; }
    acted = 1; turns++;
    inv[s].ench--;
    x = hero_x; y = hero_y;
    for (r = 0; r < 8; r++) {
        x += dx; y += dy;
        if (!walkable(terrain(x, y))) break;        /* a wall stops the light */
        mi = monster_at(x, y);
        if (mi < 0 || mi == pet_idx || m_type[mi] == MON_KEEPER) continue;
        m_blind[mi] = (uint8_t)(rn2(10) + 5);
        msg2("The ", mon_name(m_type[mi]), " is blinded!");
        return;
    }
    msg("The flash lights up nothing.");
}

/* 'a': apply a tool. The key and the pick-axe charge their own turn (a
 * cancelled direction or a refused dig costs none); the rest always act. */
void do_apply(void) __banked
{
    int s = select_item('(');
    uint8_t ot;
    if (s == -1) { msg("You have nothing to apply."); return; }
    if (s == -2) { msg("Never mind."); return; }
    ot = inv[s].otyp;
    if (ot == O_SKELKEY) { apply_key();  return; }
    if (ot == O_PICKAXE) { apply_pick(); return; }
    if (ot == O_CAMERA)  { apply_camera((uint8_t)s); return; }
    acted = 1; turns++;
    if (ot == O_BLINDFOLD)     apply_blindfold((uint8_t)s);
    else if (ot == O_MWHISTLE) apply_whistle();
    else                       apply_horn((uint8_t)buc_st(&inv[s]));
}

/* What a slain monster carried (monster_ai.c's kill, every kill): a dwarf
 * his pick-axe one time in three -- the Mines are where you find it -- and a
 * unicorn its horn, always (1.9), as in NetHack. The dwarf's rn2 is drawn
 * only for a dwarf, as before. */
void kill_tool(uint8_t x, uint8_t y, char mch) __banked
{
    obj_t o;
    if (mch == 'h') { if (rn2(3) != 0) return; o.otyp = O_PICKAXE; }
    else if (mch == 'u') o.otyp = O_UHORN;
    else return;
    o.ench = 0; o.ero = 0; o.worn = 0; o.buc = BUC_UNC; o.qty = 1;
    item_floor_place(x, y, &o);
}

/* Throw a carried weapon in a chosen direction. It flies in a straight line up
 * to THROW_RANGE cells, passing over the pet and the shopkeeper, until it
 * strikes the first enemy (damage by the weapon's power) or a wall. It then
 * lands on the floor where it came to rest -- or, if that cell cannot hold it
 * (stairs, a door, a corpse), beside it -- and can be walked over and picked
 * back up. Your wielded weapon is thrown only after a confirmation, so you
 * don't disarm yourself by mistake. */
#define THROW_RANGE 8
void do_throw(void) __banked
{
    int s = select_item(')');
    int dx, dy, x, y, r;
    uint8_t dmg, worn, last;
    obj_t thrown;

    if (s == -1) { msg("You have no weapon to throw."); return; }
    if (s == -2) { msg("Never mind."); return; }

    worn = inv[s].worn;
    if (worn && buc_st(&inv[s]) == BUC_CURSE) {
        /* a welded blade does not leave your hand -- the throw was the other
         * way out of a curse besides drop (see item.c cursed_on) */
        inv[s].buc |= BUC_KNOWN;
        msg("It is welded to your hand!");
        return;
    }
    last = (uint8_t)(inv[s].qty <= 1);   /* of a stack, one flies (1.9) */
    if (worn && last) {                  /* don't disarm yourself by accident */
        int k;
        msg("Throw your wielded weapon?  y/n");
        key_wait_up();
        k = getkey();
        if (k != 'y' && k != 'Y') { msg("Never mind."); return; }
    }

    msg("In what direction?");
    if (!read_dir(&dx, &dy)) { msg("Never mind."); return; }

    thrown = inv[s];                     /* keep a copy: it lands on the floor */
    thrown.worn = 0;                     /* a weapon on the floor is not wielded */
    thrown.qty = 1;
    dmg = (uint8_t)(item_obj_prop(thrown.otyp)
                    + (thrown.ench > 0 ? thrown.ench : 0) + rn2(3));

    x = hero_x; y = hero_y;
    for (r = 0; r < THROW_RANGE; r++) {
        int nx = x + dx, ny = y + dy, mi;
        if (!walkable(terrain(nx, ny))) break;        /* a wall ahead: stop here */
        x = nx; y = ny;
        mi = monster_at(x, y);
        if (mi < 0) continue;
        if (mi == pet_idx || m_type[mi] == MON_KEEPER) continue;  /* fly past */
        hit_monster((uint8_t)mi, dmg);
        break;                                         /* lands at the enemy's feet */
    }
    /* It leaves the pack only once it is down. A killing hit drops its
     * corpse or loot on the very cell the weapon lands on, and the "no"
     * from the floor used to come after the weapon was already gone --
     * most killing throws lost it. item_floor_place tries the neighbours
     * too and makes room; if even that fails, you still have it. */
    if (item_floor_place((uint8_t)x, (uint8_t)y, &thrown)) {
        item_use_one((uint8_t)s);
        if (worn && last) item_recompute_gear();  /* you threw what you wielded */
    }
    sfx_hit();
    acted = 1; turns++;
}

/* Zap a wand. Digging bores straight down (you drop a level); the others fire a
 * bolt in a chosen direction that flies up to ZAP_RANGE cells, over the pet and
 * the shopkeeper, and acts on the monster(s) it meets: striking damages the
 * first, cold chills every monster in the line, sleep dozes the first, and
 * teleportation whisks the first away. Each zap spends a charge (obj_t.ench). */
/* 'E' (1.8): Elbereth, written with a finger or with a wand -- and a wand
 * that writes leaves its own mark, which is how NetHack players have always
 * told one wand from another. It spends a charge. Digging carves the word
 * (it lasts longer), fire burns it (EL_BURNED: it lasts the visit -- and any
 * engraving is rubbed out by a blow struck from it, game.h), and the rest
 * only write in the dust after their trick. Each mark below is unmistakable
 * among this game's wands, so it identifies the kind, by the rule wands have
 * followed since 1.4: you learn one by watching it work. Opening shows
 * nothing, and teleportation shows something only to an engraving already
 * there -- so those two stay unknown, as in NetHack. Blind, you see none of
 * it; only fire's heat and digging's drill reach you. */
void do_engrave(void) __banked
{
    int s = -1;
    uint8_t i, ot, life = 30;
    const char *m = 0;

    for (i = 0; i < inv_count; i++)
        if (item_obj_cls(inv[i].otyp) == '/') {
            int k;
            msg("Engrave with a wand? y/n");
            key_wait_up();
            k = getkey();
            key_wait_up();
            if (k == 'y' || k == 'Y') {
                s = select_item('/');
                if (s < 0) { msg("Never mind."); return; }
            }
            break;
        }

    if (s >= 0 && inv[s].ench > 0) {     /* an empty wand writes like a stick */
        inv[s].ench--;
        ot = inv[s].otyp;
        switch (ot) {
        case O_WDIG:
            m = st_blind ? "You hear drilling!" : "Gravel flies up from the floor!";
            life = 100;
            break;
        case O_WFIRE:
            m = st_blind ? "You feel the wand heat up." : "Flames fly from the wand!";
            life = EL_BURNED;
            break;
        case O_WCOLD:     m = "Ice cubes drop from the wand.";   break;
        case O_WSLEEP:    m = "Bugs on the floor stop moving!";  break;
        case O_WSPEED:    m = "Bugs on the floor speed up!";     break;
        case O_WMMISSILE: m = "Bullet holes riddle the floor!";  break;
        case O_WSTRIKE:   m = "The wand fights your writing.";   break;
        case O_WTELE:
            if (el_life && el_x == (uint8_t)hero_x && el_y == (uint8_t)hero_y)
                m = "The old engraving vanishes!";
            break;
        }
        if (m && (!st_blind || ot == O_WDIG || ot == O_WFIRE)) item_id_set(ot);
        else m = 0;
    }
    el_x = (uint8_t)hero_x; el_y = (uint8_t)hero_y; el_life = life;
    msg(m ? m : "You write Elbereth in the dust.");
    acted = 1; turns++;
}

#define ZAP_RANGE 9
void do_zap(void) __banked
{
    int s = select_item('/');
    int dx, dy, x, y, r, hit = 0;
    uint8_t ot;

    if (s == -1) { msg("You have no wand to zap."); return; }
    if (s == -2) { msg("Never mind."); return; }
    if (inv[s].ench <= 0) { msg("The wand has no charge."); return; }
    ot = inv[s].otyp;

    if (ot == O_WDIG) {                  /* digging needs no aim -- it goes down */
        acted = 1; turns++;
        if (item_hero_floor() == CH_GRAVE) {     /* NetHack's zap_dig: the grave */
            inv[s].ench--;                       /* opens, and you stay put      */
            item_id_set(O_WDIG);
            grave_dig();
            return;
        }
        /* Refuse only where there is no floor below: the win level, and the
         * mines' bottom (AT_BOTTOM, which the trap doors obey too).
         * `dlvl >= DLVL_AMULET` looked equivalent and was not -- the mines
         * run dlvl 51..54, all of them >= 50, so digging was refused
         * throughout the whole branch. The charge is spent AFTER the
         * refusal now; it used to burn on a dig that never happened. */
        if (AT_BOTTOM(dlvl)) {
            msg("The floor here resists digging."); return;
        }
        inv[s].ench--;
        item_id_set(O_WDIG);             /* a hole under you: no mystery left */
        msg("You dig a hole and drop through!");
        sfx_stairs();
        dlvl++;
        build_level();
        hero_x = up_x; hero_y = up_y;
        place_pet();
        return;
    }

    msg("In what direction?");
    if (!read_dir(&dx, &dy)) {
        /* speed monster at yourself: NetHack's intrinsic Fast, for good */
        if (ot == O_WSPEED && dy == DIR_SELF) {
            inv[s].ench--;
            item_id_set(O_WSPEED);
            msg((intrinsics & INTR_FAST) ? "Your legs get new energy."
                                         : "You are suddenly moving faster.");
            intrinsics |= INTR_FAST;
            sfx_magic();
            acted = 1; turns++;
            return;
        }
        msg("Never mind."); return;
    }
    inv[s].ench--;                       /* a real zap spends a charge */
    sfx_magic();

    x = hero_x; y = hero_y;
    for (r = 0; r < ZAP_RANGE; r++) {
        int mi;
        x += dx; y += dy;
        if (ot == O_WOPEN) {             /* opening seeks the first locked door */
            if (terrain(x, y) == '+' && door_unlock((uint8_t)x, (uint8_t)y)) {
                msg("Klick!  The door unlocks.");
                hit = 1;
                break;
            }
            if (!walkable(terrain(x, y))) break;
            continue;                    /* and passes every monster by */
        }
        if (!walkable(terrain(x, y))) break;             /* a wall stops the bolt */
        mi = monster_at(x, y);
        if (mi < 0) continue;
        if (mi == pet_idx || m_type[mi] == MON_KEEPER) continue;  /* spare dog/keeper */
        hit = 1;
        if (ot == O_WSTRIKE) { hit_monster((uint8_t)mi, (uint8_t)(rn2(8) + 3)); break; }
        if (ot == O_WCOLD)   { hit_monster((uint8_t)mi, (uint8_t)(rn2(6) + 2)); continue; }
        /* the two new rays pass through the whole line, as cold does */
        if (ot == O_WFIRE)   { hit_monster((uint8_t)mi, (uint8_t)(rn2(8) + 2)); continue; }
        if (ot == O_WMMISSILE) { hit_monster((uint8_t)mi, (uint8_t)(rn2(4) + 2)); continue; }
        if (ot == O_WSLEEP)  { m_sleep[mi] = (uint8_t)(rn2(10) + 8);
                               msg2("The ", mon_name(m_type[mi]), " is asleep."); break; }
        if (ot == O_WSPEED)  { m_haste |= (uint16_t)(1u << mi);   /* +6 (monster_ai) */
                               msg2("The ", mon_name(m_type[mi]), " speeds up."); break; }
        /* O_WTELE: whisk the monster to a random spot, off your back. The
         * destination needs exactly the guards the nymph's blink already
         * uses (steal_item): plain floor, nobody standing there, not your
         * own cell -- and NEVER inside a shop. A monster left in a shop's
         * interior is frozen for good: both AI paths refuse a shop cell as
         * a destination, so once every neighbour is one it can never step
         * again, which turned the wand into a permanent off switch.
         * If no spot qualifies it simply stays put. */
        { uint8_t tx, ty, t;
          for (t = 0; t < 12; t++) {
              rand_floor((uint8_t)rn2(rcount), &tx, &ty);
              if (lvl[ty][tx] != '.') continue;
              if (monster_at((int)tx, (int)ty) >= 0) continue;
              if (shop_in_room((int)tx, (int)ty)) continue;
              if ((int)tx == hero_x && (int)ty == hero_y) continue;
              m_x[mi] = tx; m_y[mi] = ty;
              break;
          }
          msg2("The ", mon_name(m_type[mi]),
               (t < 12) ? " vanishes!" : " shudders."); }
        break;
    }
    /* A wand is learned by watching it work, as in NetHack: a bolt that met
     * something shows what it is; one that fizzled into an empty room keeps
     * its secret (and its look), so a first zap at nothing tells you nothing. */
    if (hit) item_id_set(ot);
    else     msg("The bolt fizzles out.");
    acted = 1; turns++;
}
