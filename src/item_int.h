/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Leonardo Roman da Rosa */
/* item_int.h - item.c's INTERNALS, shared with item_use.c and nobody else.
 *
 * item.c was split in two when its bank filled -- PAGE_28 had 163 B left on
 * the Next, BANK_0 240 B on the 128K -- and item_use.c took the verbs that
 * activate or consume an item; when it filled again (157 B and 37 B),
 * item_wear.c took the ones that put gear on. What those need from item.c
 * lives here rather than in item.h, so `inv`, obj_t and the O_* ids stay private to the two
 * files: a `#define inv` in a header half the game includes would silently
 * rewrite any local of that name.
 *
 * THE RULE THE SPLIT RESTS ON. item.c's catalogue -- objtypes[], its names and
 * appearance pools -- is const-banked in item.c's OWN bank. item_use.c and
 * item_wear.c run in other ones, so it must never hold a pointer into that catalogue: the
 * bytes would be read with the wrong bank paged in. So everything below
 * crosses by VALUE -- a slot, an otyp, a class char, a prop byte. The one
 * pointer that does cross, `const obj_t *`, points at DATA (inv[] in Bank 5,
 * or a stack local), which is mapped whatever bank is running.
 */
#ifndef ITEM_INT_H
#define ITEM_INT_H

#include <stdint.h>
#include "memmap.h"       /* MM_INV */

#define MAXINV 26      /* one per menu letter a..z (the hard cap) */

/* ---- object ids (the index into item.c's objtypes[]) ---- */
enum {
    O_DAGGER, O_SHORTSW, O_MACE, O_LONGSW,     /* ')' weapons */
    O_LEATHER, O_RINGMAIL, O_CHAIN, O_PLATE,   /* '[' armour  */
    O_HEAL, O_EXHEAL, O_CONFUSION, O_SLEEPING, O_BLINDNESS,  /* '!' potions */
    O_MAPPING, O_TELEPORT, O_IDENTIFY,         /* '?' scrolls */
    O_PROTECT,                                 /* '=' ring    */
    O_FOOD,                                    /* '%' food    */
    O_AMULET,                                  /* '"' amulet  */
    O_WSTRIKE, O_WCOLD, O_WSLEEP, O_WTELE, O_WDIG,   /* '/' wands (zap with z) */
    O_CORPSE,      /* '%' a slain monster's remains (its char rides in ench);
                    * mindep 255 = never generated as loot, only dropped */
    O_BFORCE, O_BHEAL, O_BSLEEP, O_BTELE,      /* '&' spellbooks ('r' learns,
                    * 'Z' casts; prop = the spell index in spells.c) */
    O_EXCALIBUR,   /* ')' the Lady's gift; mindep 255 = only from a fountain */
    /* the v0.9 arsenal -- APPENDED so no earlier index shifts (classes.c's
     * kit numbers and saved otyps stay valid) */
    O_ENCHW, O_ENCHA, O_RMCURSE,               /* '?' scrolls */
    O_GAINLVL,                                 /* '!' potion  */
    O_REGEN,                                   /* '=' ring    */
    O_LUCKSTONE,   /* '*' the mines' prize; mindep 255 = placed, not generated */
    /* the 1.2 armour ladder -- APPENDED, as ever, so no saved otyp shifts.
     * (id_known is (NUMOBJ+7)/8 bytes: 36 and 39 types both need 5, so the
     * save format is untouched.) */
    O_SPLINT, O_BANDED, O_DRAGSCALE,           /* '[' the deep armour */
    O_SHIELD, O_HELM, O_BOOTS, O_CLOAK, O_LSHIELD,  /* '[' the other slots */
    O_AMU_ESP, O_AMU_LIFE,                     /* '"' amulets you can wear  */
    /* the 1.4 item batch -- appended, as ever. The rings' order is the RF_*
     * bit order in game.h (recompute_gear shifts by otyp - O_RSLOWDIG); the
     * last three are the junk that is usually generated cursed. */
    O_RSLOWDIG, O_RFREEACT, O_RTCTRL, O_RSTEALTH,  /* '=' the useful rings */
    O_RHUNGER, O_RAGGR, O_RTPORT,                  /* '=' and the junk     */
    O_WOPEN, O_WFIRE, O_WMMISSILE,                 /* '/' three more wands */
    O_SGENO, O_SCHARGE, O_SDESTROY, O_SAMNESIA,    /* '?' four more scrolls */
    O_PGAINABIL, O_PGAINENRG,                      /* '!' two more potions  */
    O_CARROT,                                      /* '%' good for the eyes */
    /* the 1.6 artifacts -- the gods' sacrifice gifts (item.c art_gift), never
     * generated (mindep 255). Their order IS the order of the ART_* bits in
     * game.h (bit = 1 << (otyp - O_STING)); Excalibur keeps its old id. */
    O_STING, O_SUNSWORD, O_TROLLSB, O_DRAGONB, O_STORMB,   /* ')' artifacts */
    /* the 1.6 odds and ends: each plugs into something the game already does */
    O_AMU_POIS,                                    /* '"' versus poison       */
    O_PFULLHEAL,                                   /* '!' full healing        */
    O_SSCARE, O_SGOLD,                             /* '?' scare monster, gold */
    /* the 1.6 weapon ladder: past the long sword, as 1.2 did for armour */
    O_SILVSABER, O_BATTLEAXE, O_MATTOCK,           /* ')' deeper blades     */
    /* the 1.6 tools, '(' -- 'a' applies them (item_use.c do_apply) */
    O_SKELKEY, O_PICKAXE, O_UHORN, O_MWHISTLE, O_BLINDFOLD,
    O_CAMERA,      /* '(' the Tourist's expensive camera (1.6); never generated */
    O_TWOHSWORD,   /* ')' the two-handed sword, the ladder's first rung (after 1.6.2) */
    O_PRESTABIL,   /* '!' restore ability (1.8), for the throne's drain. 83
                    * types: id_known stays 11 bytes up to 88 */
    O_WSPEED,      /* '/' speed monster (1.9): zapped at yourself it makes you
                    * Fast (INTR_FAST), at a monster it hastes it (m_haste) */
    NUMOBJ
};
/* Armour slots. Only '[' uses these; everything else is SL_NONE and the
 * field is ignored. NetHack layers a suit, and recompute_gear was already
 * summing every worn '[' piece -- one unworn_class('[') in do_wear was all
 * that kept the hero in a single suit. A type's slot is objtypes[].slot,
 * which item_wear.c reads by value (item_obj_slot). */
#define SL_NONE   0
#define SL_SUIT   1
#define SL_SHIELD 2
#define SL_HELM   3
#define SL_BOOTS  4
#define SL_CLOAK  5
/* A weapon's `slot` (1.6): SL_TWOHAND takes both hands, so it and a shield
 * exclude each other -- 'w' passes it over while a shield is worn and 'W'
 * passes the shield over while it is wielded. NetHack's rule; 'T' taking the
 * shield off (or the two-hander) is how you choose between them. */
#define SL_TWOHAND 1

/* Excalibur and the five gifts: unique, wielded first by 'w', never eroded */
#define is_artifact(t) ((t) == O_EXCALIBUR || ((t) >= O_STING && (t) <= O_STORMB))

typedef struct {
    uint8_t otyp;
    int8_t  ench;    /* +N enchantment (weapon dmg / armour class)        */
    uint8_t ero;     /* erosion level (rust/corrosion); 0 for now         */
    uint8_t worn;    /* 1 if this is the equipped weapon/armour/ring      */
    uint8_t buc;     /* bits 0-1: 0 uncursed/1 blessed/2 cursed; bit 2 known */
    uint8_t qty;     /* how many (1.9): potions, scrolls, food and daggers
                      * stack (item.c stacks_with); anything else is 1. Every
                      * obj_t built anywhere must set it. */
} obj_t;
#define STACK_MAX 99   /* two digits in a name, and well inside a uint8_t */

#define BUC_UNC   0
#define BUC_BLESS 1
#define BUC_CURSE 2
#define BUC_KNOWN 4
#define buc_st(o)   ((o)->buc & 3)         /* the blessed/uncursed/cursed state */
#define buc_seen(o) ((o)->buc & BUC_KNOWN) /* has the player discovered it?      */

/* The inventory lives in Bank 5 (always mapped at 0x4000-0x7FFF on both targets),
 * so it costs no resident BSS. The 128K places it in the gap between PREV_VIS
 * (ends 0x7352) and the BFS scratch (0x7400): 0x7360..0x73FC since a stack
 * count made obj_t 6 bytes (1.9) -- 4 B to spare, so the next byte of obj_t
 * moves it. It sat at 0x6800,
 * right after udg_bitmap, until 1.6 needed a 49th tile there -- moving it out
 * gave the bitmap 17 more ids (176..192). The Next, whose Bank 5 holds the
 * tilemap at 0x6000, places it in the free tail of the tile-def area (tiles
 * end 0x5620, NextZXOS sysvars start at 0x5C00). INV_BYTES is its true size
 * for save/restore (sizeof of the pointer is wrong). */
#ifndef __ZXNEXT
#define inv ((obj_t *)MM_INV)
#else
#define inv ((obj_t *)MM_INV)
#endif
#define INV_BYTES (sizeof(obj_t) * MAXINV)
extern uint8_t inv_count;

/* item.c's API for item_use.c and item_wear.c. __banked because the caller
 * runs in another bank. The helpers are thin wrappers: item.c keeps calling its own
 * static versions directly, so its ~14 internal recompute_gear calls do not
 * all grow into trampoline calls. */
int     select_item(char cls) __banked;   /* the prompt follows from the class */
void    item_recompute_gear(void) __banked;
void    item_inv_remove(uint8_t s) __banked;     /* the whole entry, a stack too */
void    item_use_one(uint8_t s) __banked;        /* one of a stack is used up */
int     item_inv_add(const obj_t *o) __banked;   /* 0: the pack is full */
int     item_floor_place(uint8_t x, uint8_t y, const obj_t *o) __banked;  /* an owned item: finds room */
void    item_floor_plain(void) __banked;       /* the ground under the hero becomes '.' */
int     item_pick_worn(char cls) __banked;
void    item_id_set(uint8_t otyp) __banked;
uint8_t item_obj_prop(uint8_t otyp) __banked;  /* objtypes[otyp].prop, by value */
void    item_destroy_armor(void) __banked;     /* the outermost worn piece goes  */
void    item_forget_ids(void) __banked;        /* amnesia: a third of the looks  */
char    item_obj_cls(uint8_t otyp) __banked;   /* objtypes[otyp].cls, by value  */
uint8_t item_obj_slot(uint8_t otyp) __banked;  /* objtypes[otyp].slot, by value */
int     item_gear_eff(const obj_t *o) __banked;  /* prop + ench - ero, BUC-adjusted */
int     item_worn_with(char cls, uint8_t slot) __banked;  /* the worn piece there, or -1 */
const char *item_obj_desc(const obj_t *o) __banked;  /* its name, in a RESIDENT buffer */
uint8_t item_cursed_on(uint8_t s) __banked;    /* 1: worn, cursed, stuck (and says so) */
int     item_find_best(char cls) __banked;     /* the best of a class to wield/wear */
int     item_find_best_gain(void) __banked;    /* the armour that improves the set most */
extern uint8_t item_blocked;   /* ...and either passed a better piece over: a
                                * two-hander and a shield exclude each other */

/* item_use.c's, for the throne (throne.c, which includes this header too, for
 * inv[] and the O_* ids -- under the same values-only rule) */
void    use_gain_ability(void) __banked;       /* an uncursed gain ability      */
void    use_genocide(void) __banked;           /* an uncursed scroll's prompt   */

#endif /* ITEM_INT_H */
