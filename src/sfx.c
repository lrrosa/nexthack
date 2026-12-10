/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Leonardo Roman da Rosa */
/* sfx.c - beeper sound effects using z88dk's bit_beepfx library.
 *
 * The beeper effects are cycle-timed for a 3.5 MHz Spectrum. On the Next the
 * game runs at 28 MHz, so each effect temporarily drops the CPU to 3.5 MHz and
 * restores 28 MHz afterwards; on the plain 128K (+zx) the CPU is already
 * 3.5 MHz, so no switching is needed. Interrupts are disabled during playback
 * (the _di variant) for a clean tone; the polled keyboard doesn't need them.
 *
 * The MSX plays the same effects from the same BEEPFX_* tables, on its own
 * beeper: the key click, bit 7 of the PPI's port C (0xAA). Not through the
 * library's player, though -- its own copy is below, for three reasons:
 * - z88dk's MSX build toggles mask 158 (0x9E) where its comment says "bit 7
 *   and 5": bits 7, 4, 3, 2, 1. Bit 4 is the cassette motor relay, which
 *   would chatter at the effect's pitch on a real machine. Ours toggles 0x80.
 * - its noise reads the first 8 KB of memory as random data: the Spectrum's
 *   ROM, but the MSX game keeps its page-0 RAM there, full of runs of 0 and
 *   0xFF. Ours reads our own resident code, at 0x4000-0x5FFF.
 * - the MSX adds a wait state to every M1 cycle, so a loop timed for the
 *   Spectrum runs ~14% slow at 3.58 MHz (the tone 92 T a pass, not 79): two
 *   semitones flat and longer. The effect is copied to RAM and rescaled
 *   first (bfx_fit), so the pitch and length come out the Spectrum's.
 */
#include "sfx.h"
#include <sound.h>
#ifdef __ZXNEXT
#include <arch/zxn.h>
#endif

/* Banked module (cold, event-driven). play() is static -> reached by in-page
 * calls from the sfx_* wrappers; bit_beepfx_di and the BEEPFX_* tables are
 * resident, so the banked code calls/reads them directly. */
/* All sfx_* entries are __banked and bit_beepfx/its tables are resident, so
 * this module is free to move between banks; banks.json says where it is and
 * records why each target put it there. */

#ifdef __MSX__
#include <stdint.h>
#include <string.h>
#include "memmap.h"       /* MM_BFX */

/* The effect being played, every block rescaled for the MSX, then its end
 * mark: page 0 RAM (memmap.h), so the blocks follow each other as closely
 * as the Spectrum's do. 128 B holds eleven tone blocks; ROBOBLIP, the
 * longest of ours, is seven. */
#define BFX_SIZE 128
#define bfx_buf ((uint8_t *)MM_BFX)

/* Shiru's BeepFX player as z88dk's asm_bit_beepfx has it (2011-2012 Shiru,
 * 2014 aralbrec), from bfx_buf: mask 0x80 for the click alone, and the
 * noise reading 0x4000-0x5FFF. Interrupts are off (play). */
static void bfx_play(void) __naked
{
    __asm
    push ix
    ld   ix, MM_BFX
    in   a, (0xAA)
    and  0x7F
    exx
    ld   h, a               ; h1 = port C as found, click bit clear
    exx
bfx_read:
    ld   a, (ix+0)          ; block type
    exx
    ld   e, (ix+1)
    ld   d, (ix+2)          ; de1 = duration_1
    exx
    ld   c, (ix+3)
    ld   b, (ix+4)          ; bc = duration_2
    dec  a
    jr   z, bfx_tone
    dec  a
    jp   z, bfx_noise
    dec  a
    jr   z, bfx_sample
    exx                     ; 0: the end, the click at rest
    ld   a, h
    out  (0xAA), a
    exx
    pop  ix
    ret

bfx_sample:                 ; bc = the samples address
    exx
    ld   l, 0x80
    push de
    exx
    ld   l, c
    ld   h, b
    pop  bc                 ; bc = the bytes
bfx_s0:
    ld   e, 8
    ld   d, (hl)
    inc  hl
bfx_s1:
    ld   a, (ix+5)
bfx_s2:
    dec  a
    jr   nz, bfx_s2
    rl   d
    sbc  a, a
    exx
    and  l
    or   h
    out  (0xAA), a
    exx
    dec  e
    jr   nz, bfx_s1
    dec  bc
    ld   a, b
    or   c
    jr   nz, bfx_s0
    ld   c, 6
bfx_next:
    add  ix, bc             ; b is 0 on every way here
    jr   bfx_read

bfx_tone:
    ld   e, (ix+5)
    ld   d, (ix+6)          ; de = time delta
    exx
    ld   a, (ix+9)
    ld   l, a               ; l1 = duty
    exx
    ld   hl, 0
bfx_t0:
    push bc
bfx_t1:
    add  hl, de
    ld   a, h
    exx
    cp   l
    sbc  a, a
    and  0x80
    or   h
    out  (0xAA), a
    exx
    dec  bc
    ld   a, b
    or   c
    jr   nz, bfx_t1
    ld   c, (ix+7)
    ld   b, (ix+8)
    ex   de, hl
    add  hl, bc             ; time delta += slide
    ex   de, hl
    ld   b, 2
bfx_t2:
    djnz bfx_t2
    ld   b, 2
    exx
    ld   a, l
    add  a, (ix+10)         ; duty change
    ld   l, a
    dec  de
    ld   a, d
    or   e
    exx
    pop  bc
    jr   nz, bfx_t0
    ld   bc, 11
    jr   bfx_next

bfx_noise:
    ld   e, (ix+5)          ; e = noise period
    ld   d, 1
    ld   hl, 0x4101
    exx
    ld   l, 0x80
    exx
bfx_n0:
    push bc
bfx_n1:
    ld   a, (hl)
    exx
    and  l
    or   h
    out  (0xAA), a
    exx
    dec  d
    jr   nz, bfx_n2
    ld   d, e
    inc  hl
    ld   a, h               ; keep to 0x4000-0x5FFF
    and  0x1F
    or   0x40
    ld   h, a
bfx_n2:
    dec  bc
    ld   a, b
    or   c
    jr   nz, bfx_n1
    ld   a, e
    add  a, (ix+6)          ; period slide
    ld   e, a
    ld   bc, 0
    ld   c, 0
    pop  bc
    exx
    dec  de
    ld   a, d
    or   e
    exx
    jr   nz, bfx_n0
    ld   bc, 7
    jp   bfx_next
    __endasm;
}

/* The word at w, times 73/64 (a frequency) or 7/8 (a count of passes),
 * rounded: the M1 wait states make a tone pass 92 T where the Spectrum's is
 * 79, and a noise pass 88 where it is 76. Sign and magnitude, so a falling
 * slide rounds as a rising one does -- GULP's -20 must become -23, or its
 * sweep turns back through 0 Hz a step late. 9v fits 16 bits to 7281. */
static void bfx_fit(uint8_t *w, uint8_t freq)
{
    uint16_t v = w[0] | ((uint16_t)w[1] << 8);
    uint8_t neg = (uint8_t)(v >> 15);

    if (neg) v = (uint16_t)-v;
    if (!freq)        v -= (v + 4) >> 3;
    else if (v < 7282) v += ((v << 3) + v + 32) >> 6;
    else              v += (v >> 3) + (v >> 6);
    if (neg) v = (uint16_t)-v;
    w[0] = (uint8_t)v;
    w[1] = (uint8_t)(v >> 8);
}

static void play(void *fx)
{
    const uint8_t *p = (const uint8_t *)fx;
    uint8_t *q = bfx_buf;
    uint8_t t, n;

    while ((t = *p) != 0) {
        n = t == 1 ? 11 : t == 2 ? 7 : 6;
        if (q + n >= bfx_buf + BFX_SIZE) break;   /* the end mark still fits */
        memcpy(q, p, n);
        if (t == 1) {                   /* a tone */
            bfx_fit(q + 5, 1);          /* delta */
            bfx_fit(q + 7, 1);          /* slide */
            bfx_fit(q + 3, 0);          /* passes per step */
        } else if (t == 2) {            /* noise */
            bfx_fit(q + 3, 0);
        } else {                        /* a sample: a delay pass is 18 T */
            q[5] -= q[5] >> 3;          /* here, 16 on the Spectrum */
        }
        p += n;
        q += n;
    }
    *q = 0;
    __asm__("di");
    bfx_play();
    __asm__("ei");
}
#else
static void play(void *fx)
{
#ifdef __ZXNEXT
    ZXN_WRITE_REG(0x07, 0x00);   /* 3.5 MHz so the beeper is in tune */
    bit_beepfx_di(fx);
    ZXN_WRITE_REG(0x07, 0x03);   /* restore 28 MHz turbo             */
#else
    bit_beepfx_di(fx);           /* +zx is already at 3.5 MHz */
#endif
}
#endif

void sfx_hit(void)     __banked { play((void *)BEEPFX_HIT_1);   }
void sfx_kill(void)    __banked { play((void *)BEEPFX_BOOM_2);  }
void sfx_hurt(void)    __banked { play((void *)BEEPFX_HIT_4);   }
void sfx_pick(void)    __banked { play((void *)BEEPFX_PICK);    }
void sfx_gold(void)    __banked { play((void *)BEEPFX_SCORE);   }
void sfx_quaff(void)   __banked { play((void *)BEEPFX_GULP);    }
void sfx_eat(void)     __banked { play((void *)BEEPFX_EAT);     }
void sfx_magic(void)   __banked { play((void *)BEEPFX_ROBOBLIP);}
void sfx_stairs(void)  __banked { play((void *)BEEPFX_SWITCH_1);}
void sfx_levelup(void) __banked { play((void *)BEEPFX_YEAH);    }
void sfx_die(void)     __banked { play((void *)BEEPFX_AWW);     }
