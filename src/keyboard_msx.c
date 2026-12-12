/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Leonardo Roman da Rosa */
/* keyboard_msx.c - MSX only (BANKED): the machine's own keyboard layout.
 *
 * THE LAYOUT IS THE MACHINE'S OWN (2026-12-12). Keyboards differ country by
 * country -- AZERTY, QWERTZ, JIS, JCUKEN, the Gradiente Expert's own
 * symbols -- and the ID byte at 0x002C cannot tell them apart: the Expert
 * and the Russian Yamaha both call themselves international. So msx_boot
 * asks kb_build, while the BIOS is still in page 0, for what each of the 88
 * keys types, plain then with SHIFT, as the BIOS's own tables say, and puts
 * it in page 0's RAM for msx_inkey (MM_KEYS, platform_msx.c). The game keeps
 * a key's printable ASCII and nothing else: 0 for the modifiers, the
 * function keys, a dead key, an accented letter.
 *
 * Rows 0-5 are a table of 48 plain and 48 shifted bytes -- 0x0DA5 in every
 * Microsoft BIOS measured, elsewhere in C-BIOS -- found by its shape: all 26
 * letters, each with its capital 48 bytes on, and the ten digits among the
 * first 16 keys, plain or shifted (AZERTY shifts them, the Russian JCUKEN
 * shifts them and moves two). A Japanese BIOS (the Korean ones too) has no
 * such table: it works the Latin keys out in code, digits and letters
 * counted, so for one -- the ID byte's keyboard nibble 0 -- the JIS layout
 * they all share is ours (kb_jp). The keypad (rows 9-10) is the 16 bytes
 * after the codes of BS SELECT RET SPACE HOME INS DEL and the cursors, the
 * end of the BIOS's table for rows 6-10. Rows 6-8 are the same keys on
 * every MSX, so they are ours (kb_fixed). A BIOS where nothing is found
 * keeps the international layout (kb_int).
 *
 * Measured against openMSX on 36 machines of every keyboard type it knows
 * (each key pressed on the matrix, plain and shifted, and what the BIOS put
 * in its key buffer read back): the table this builds types, key for key,
 * what the machine's BIOS types -- but on the Arabic machines, which boot in
 * Arabic and get the Latin table, and the Hotbits, which boot with CAPS LOCK
 * on: the game reads SHIFT alone, where w and W are two commands.
 *
 * Banked: it runs once, at boot, and reads only page 0 and its own consts. */

#include <stdint.h>
#include <string.h>
#include "platform.h"

static const uint8_t kb_int[2][48] = { {
    '0', '1', '2', '3', '4', '5', '6', '7',
    '8', '9', '-', '=', '\\', '[', ']', ';',
    '\'', '`', ',', '.', '/', 0, 'a', 'b',
    'c', 'd', 'e', 'f', 'g', 'h', 'i', 'j',
    'k', 'l', 'm', 'n', 'o', 'p', 'q', 'r',
    's', 't', 'u', 'v', 'w', 'x', 'y', 'z'
}, {
    ')', '!', '@', '#', '$', '%', '^', '&',
    '*', '(', '_', '+', '|', '{', '}', ':',
    '"', '~', '<', '>', '?', 0, 'A', 'B',
    'C', 'D', 'E', 'F', 'G', 'H', 'I', 'J',
    'K', 'L', 'M', 'N', 'O', 'P', 'Q', 'R',
    'S', 'T', 'U', 'V', 'W', 'X', 'Y', 'Z'
} };
/* the JIS layout's first 22 keys, plain then shifted; its letters are kb_int's */
static const uint8_t kb_jp[2][22] = { {
    '0', '1', '2', '3', '4', '5', '6', '7',
    '8', '9', '-', '^', '\\', '@', '[', ';',
    ':', ']', ',', '.', '/', 0
}, {
    0, '!', '"', '#', '$', '%', '&', '\'',
    '(', ')', '=', '~', '|', '`', '{', '+',
    '*', '}', '<', '>', '?', '_'
} };
static const uint8_t kb_fixed[24] = {
    0, 0, 0, 0, 0, 0, 0, 0,                 /* SHIFT CTRL GRAPH CAPS CODE F1-F3 */
    0, 0, 27, 0, 0, 12, 0, 13,              /* F4 F5 ESC TAB STOP BS SELECT RET */
    ' ', 0, 0, 12, 8, 11, 10, 9             /* SPC HOME INS DEL < ^ v >         */
};
static const uint8_t kb_pad_int[16] = {
    '*', '+', '/', '0', '1', '2', '3', '4',
    '5', '6', '7', '8', '9', '-', ',', '.'
};
/* BS SELECT RET SPACE HOME INS DEL, then the cursors: the keypad follows */
static const uint8_t kb_mark[11] = {
    0x08, 0x18, 0x0D, 0x20, 0x0C, 0x12, 0x7F, 0x1D, 0x1E, 0x1F, 0x1C
};

/* Is p (in the BIOS) the plain table of rows 0-5, with the shifted 48 on?
 * seen[] marks the digits 0-9, then the letters a-z: all 36, once each. */
static uint8_t kb_is_table(const uint8_t *p)
{
    uint8_t i, c, n = 0, seen[36];

    memset(seen, 0, sizeof seen);
    for (i = 0; i < 48; ++i, ++p) {
        c = *p;
        if (c >= 'a' && c <= 'z') {
            if (p[48] != (uint8_t)(c - 32))
                return 0;
            c -= 'a' - 10;
            if (!seen[c]) { seen[c] = 1; ++n; }
        } else if (i < 16) {
            c = (uint8_t)(c - '0');
            if (c < 10 && !seen[c]) { seen[c] = 1; ++n; }
            c = (uint8_t)(p[48] - '0');
            if (c < 10 && !seen[c]) { seen[c] = 1; ++n; }
        }
    }
    return n == 36;
}

/* The plain table, 0 if this BIOS has none: an 'a' with its 'A' 48 bytes on
 * is one of the letters, so the table starts at most 47 bytes before it --
 * the first start there that passes is the table (its last key, row 5 bit
 * 7, is a letter on every layout, so no earlier one can). */
static const uint8_t *kb_find_table(void)
{
    const uint8_t *p = (const uint8_t *)1, *q, *t;

    while ((q = memchr(p, 'a', 0x4000 - 96 - (uint16_t)p)) != 0) {
        if (q[48] == 'A')
            for (t = (uint16_t)q > 48 ? q - 47 : (const uint8_t *)1; t <= q; ++t)
                if (kb_is_table(t))
                    return t;
        p = q + 1;
    }
    return 0;
}

static const uint8_t *kb_find_pad(void)
{
    const uint8_t *p = (const uint8_t *)1, *q;

    while ((q = memchr(p, 0x08, 0x4000 - 27 - (uint16_t)p)) != 0) {
        if (!memcmp(q, kb_mark, sizeof kb_mark))
            return q + sizeof kb_mark;
        p = q + 1;
    }
    return 0;
}

/* keys into k (176 B, on msx_boot's stack): read while the BIOS is in page
 * 0, so msx_boot copies it in once page 0 is the RAM. */
void kb_build(uint8_t *k) __banked
{
    const uint8_t *t = kb_find_table(), *pad = kb_find_pad();
    const uint8_t *src = t ? t : &kb_int[0][0];         /* plain, then shifted 48 on */
    uint8_t *d;

    for (d = k; d < k + 176; d += 88, src += 48) {
        memcpy(d, src, 48);
        memcpy(d + 72, pad ? pad : kb_pad_int, 16);
    }
    if (!t && !(*(const uint8_t *)0x002C & 0x0F)) {     /* a Japanese BIOS */
        memcpy(k, kb_jp[0], 22);
        memcpy(k + 88, kb_jp[1], 22);
    }
    for (d = k; d < k + 176; ++d)
        if (*d <= ' ' || *d >= 127)
            *d = 0;
    memcpy(k + 48, kb_fixed, 24);
    memcpy(k + 88 + 48, kb_fixed, 24);
}
