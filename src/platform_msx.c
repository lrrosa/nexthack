/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Leonardo Roman da Rosa */
/* platform_msx.c - the MSX1's own half of the platform layer (RESIDENT).
 *
 * The MSX plays the 128K's game: the same 32x24 cells, the same font and
 * 1-bit tiles, a Spectrum attribute byte per cell, the same three map paths
 * in draw_map. platform.c keeps everything that is not the screen; this file
 * is the screen, the keyboard and the machine underneath.
 *
 * THE SCREEN. SCREEN 2 (the TMS9918's Graphics II) with the name table set
 * once to 0..255 in each third, so every cell owns its pattern: the cell at
 * (x, y) is 8 pattern bytes at y*256 + x*8 and 8 colour bytes 0x2000 above
 * them. That is the ULA's bitmap and attributes, with the colour per pixel
 * row instead of per cell, so a cell blit is the 128K's -- the glyph's eight
 * rows, then its colour eight times -- only through the VDP's port. A
 * Spectrum attribute becomes a SCREEN 2 colour byte through attr_col[]
 * (page 0, built at boot): ink and paper through the palette below, BRIGHT
 * choosing the lighter TMS shade where there is one.
 *
 * VRAM timing: with the display on, the TMS9918 needs about 8 us (29 T at
 * 3.58 MHz) between two VRAM accesses in Graphics II, and drops the write
 * otherwise. Every loop that writes with the display on is 32 T or more a
 * byte (cell_out); the bulk ones (vdp_cls, sc2_show, the boot) blank the
 * display first, which lifts the limit. Our interrupt handler reads the
 * status port, which resets the VDP's two-byte address latch, so the two
 * writes that set an address are always made with interrupts off.
 *
 * THE MACHINE. A MegaROM's resident bank sits in page 1 and the banked one in
 * page 2; page 3 is the RAM the CRT gives BSS and the stack. The 128K's
 * ~9 KB of Bank-5 buffers have no room there once a disk ROM has taken its
 * share (HIMEM 0xDE77), so page 0 becomes RAM too, for the whole game
 * (msx_boot): the BIOS goes out, our own interrupt handler goes in at 0x38,
 * and src/memmap.h lays the buffers out there. Where that RAM is is searched,
 * not assumed (p0_find). Proven in proto/msx/disk.c, which this follows.
 *
 * All port I/O here is asm. zsdcc -SO3 dropped the `in` of an __sfr
 * read-modify-write (proto/msx: PSL = (PSL & 0xFC) | x became a bare out,
 * which put every page on slot 0 and killed the machine). */

#include <stdint.h>
#include <string.h>
#include "platform.h"

/* ======================================================================
 * The VDP
 * ====================================================================== */

#define attr_col ((uint8_t *)MM_ATTR_COL)   /* Spectrum attr -> colour byte */

/* The Spectrum's eight colours, plain then BRIGHT, as TMS9918 colours. The
 * TMS has one magenta and one cyan, so those two do not dim in the fog. */
static const uint8_t zx2tms[16] = {
    /* black blue red magenta green cyan yellow white */
       1,    4,   6,  13,     12,   7,   10,    14,     /* plain  */
       1,    5,   8,  13,     2,    7,   11,    15      /* BRIGHT */
};

/* What the asm below reads: statics, which inline asm reaches by name. */
static const uint8_t *cell_src;     /* the glyph's 8 rows                */
static uint16_t cell_vaddr;         /* its pattern address, y*256 + x*8  */
static uint8_t  cell_col;           /* its colour byte, ink<<4 | paper   */
static uint16_t vd_addr;
static const uint8_t *vd_src;
static uint8_t  vd_val, vd_blocks, vd_reg;

/* VDP register vd_reg := vd_val */
static void vdp_reg(void) __naked
{
    __asm
    ld   a, (_vd_val)
    di
    out  (0x99), a
    ld   a, (_vd_reg)
    or   0x80
    out  (0x99), a
    ei
    ret
    __endasm;
}

/* the VRAM write address := vd_addr */
static void vdp_waddr(void) __naked
{
    __asm
    ld   hl, (_vd_addr)
    di
    ld   a, l
    out  (0x99), a
    ld   a, h
    or   0x40
    out  (0x99), a
    ei
    ret
    __endasm;
}

/* vd_blocks x 256 bytes of vd_val from vd_addr. Display OFF only: 24 T a
 * byte is too fast for a showing screen. */
static void vdp_fill(void) __naked
{
    __asm
    call _vdp_waddr
    ld   a, (_vd_blocks)
    ld   c, a
    ld   a, (_vd_val)
    ld   b, 0
vf_loop:
    out  (0x98), a
    djnz vf_loop
    dec  c
    jr   nz, vf_loop
    ret
    __endasm;
}

/* vd_blocks x 256 bytes from vd_src to vd_addr. Display OFF only (OTIR). */
static void vdp_copy(void) __naked
{
    __asm
    call _vdp_waddr
    ld   hl, (_vd_src)
    ld   a, (_vd_blocks)
    ld   d, a
    ld   c, 0x98
    ld   b, 0
vc_loop:
    otir
    dec  d
    jr   nz, vc_loop
    ret
    __endasm;
}

/* The name table, 0..255 in each third: every cell its own pattern.
 * Display OFF only. */
static void vdp_names(void) __naked
{
    __asm
    ld   hl, 0x1800
    ld   (_vd_addr), hl
    call _vdp_waddr
    ld   c, 3
vn_third:
    xor  a
vn_cell:
    out  (0x98), a
    inc  a
    jr   nz, vn_cell
    dec  c
    jr   nz, vn_third
    ret
    __endasm;
}

/* One cell: cell_src's 8 rows to cell_vaddr, then cell_col 8 times into the
 * colour table 0x2000 above. 37 T a pattern byte, 32 a colour byte: both over
 * the 29 the TMS9918 needs with the display on. */
static void cell_out(void) __naked
{
    __asm
    ld   hl, (_cell_src)
    ld   de, (_cell_vaddr)
    di
    ld   a, e
    out  (0x99), a
    ld   a, d
    or   0x40
    out  (0x99), a
    ei
    ld   b, 8
co_pat:
    ld   a, (hl)
    out  (0x98), a
    inc  hl
    djnz co_pat
    di
    ld   a, e
    out  (0x99), a
    ld   a, d
    add  a, 0x60            ; + 0x2000, the colour table; | 0x40, a write
    out  (0x99), a
    ei
    ld   a, (_cell_col)
    ld   b, 8
co_col:
    out  (0x98), a
    nop
    nop
    djnz co_col
    ret
    __endasm;
}

static void display(uint8_t on)
{
    vd_reg = 1;
    vd_val = on ? 0xE0 : 0xA0;      /* 16 KB, display on/off, frame interrupt */
    vdp_reg();
}

void vdp_cls(void)
{
    display(0);
    vd_addr = 0x0000; vd_val = 0x00; vd_blocks = 24; vdp_fill();   /* patterns */
    vd_addr = 0x2000; vd_val = 0x11; vd_blocks = 24; vdp_fill();   /* black/black */
    display(1);
}

void sc2_show(const uint8_t *pat, const uint8_t *col)
{
    display(0);
    vd_addr = 0x0000; vd_src = pat; vd_blocks = 24; vdp_copy();
    vd_addr = 0x2000; vd_src = col; vd_blocks = 24; vdp_copy();
    display(1);
}

/* SCREEN 2 from scratch: Graphics II, the tables where the cell maths above
 * expects them, no sprites, a black backdrop, every cell blank. */
static void vdp_init(void)
{
    static const uint8_t regs[8] = {
        0x02,   /* R0: M3 -- Graphics II                                  */
        0xA0,   /* R1: 16 KB, display off for now, frame interrupt on     */
        0x06,   /* R2: name table 0x1800                                  */
        0xFF,   /* R3: colour table 0x2000, all three thirds              */
        0x03,   /* R4: pattern table 0x0000, all three thirds             */
        0x36,   /* R5: sprite attributes 0x1B00                           */
        0x07,   /* R6: sprite patterns 0x3800                             */
        0x01    /* R7: backdrop black                                     */
    };
    uint8_t a, br;

    for (vd_reg = 0; vd_reg < 8; vd_reg++) {
        vd_val = regs[vd_reg];
        vdp_reg();
    }
    vdp_names();
    vd_addr = 0x1B00; vd_val = 0xD0; vd_blocks = 1; vdp_fill();     /* no sprites */
    for (a = 0; a < 128; a++) {
        br = (a & 0x40) ? 8 : 0;
        attr_col[a] = (uint8_t)((zx2tms[(a & 7) | br] << 4) |
                                zx2tms[((a >> 3) & 7) | br]);
    }
    vdp_cls();
}

/* ======================================================================
 * The cell blits -- the 128K's puttile_asm.asm, through the VDP
 * ====================================================================== */

void putcell(uint8_t x, uint8_t y, uint8_t ch, uint8_t coff)
{
    cell_src = font_ram + ((uint16_t)(uint8_t)(ch - 32) << 3);
    cell_vaddr = ((uint16_t)y << 8) | (uint8_t)(x << 3);
    cell_col = attr_col[(coff & 7) | ((coff & 8) << 3)];
    cell_out();
}

void puttile(uint8_t x, uint8_t y, uint8_t tile)
{
    cell_src = udg_bitmap + ((uint16_t)(uint8_t)(tile - T_ROCK) << 3);
    cell_vaddr = ((uint16_t)y << 8) | (uint8_t)(x << 3);
    cell_col = attr_col[udg_ink[tile - T_ROCK] | 0x40];
    cell_out();
}

void puttile_attr(uint8_t x, uint8_t y, uint8_t tile, uint8_t attr)
{
    cell_src = udg_bitmap + ((uint16_t)(uint8_t)(tile - T_ROCK) << 3);
    cell_vaddr = ((uint16_t)y << 8) | (uint8_t)(x << 3);
    cell_col = attr_col[attr & 0x7F];
    cell_out();
}

/* monster_ai.c's dist[] reset (the 128K's is unrolled Z80) */
void dist_clear(uint8_t *p)
{
    memset(p, 0xFF, 1680);
}

/* draw_map's full path, one viewport row -- puttile_asm.asm's dm_row, whose
 * comment gives the contract: the same parameters, the same shadow rule.
 * In C for now; the asm is the renderer's work, not the skeleton's. */
const uint8_t *dmr_lrow, *dmr_seen, *dmr_vis, *dmr_mon;
uint8_t *dmr_shad;
uint8_t dmr_k, dmr_y, dmr_shop0, dmr_shopn, dmr_force;

#define DM_CTAB ((const uint8_t *)MM_DM_CTAB)

void dm_row(void)
{
    const uint8_t *lr = dmr_lrow, *se = dmr_seen, *vi = dmr_vis, *mo = dmr_mon;
    uint8_t *sh = dmr_shad;
    uint8_t k = dmr_k, c, t, a;

    for (c = 0; c < 32; c++, lr++, sh += 2) {
        if (!(*mo & k)) {                       /* draw_map painted the rest */
            if (!(*se & k)) {                   /* never explored: black rock */
                t = T_ROCK; a = 0;
            } else {
                t = DM_CTAB[*lr & 0x7F];
                if ((t == T_WALL || t == T_MINEWALL) &&
                    (uint8_t)(c - dmr_shop0) < dmr_shopn)
                    t = T_SHOPWALL;             /* the shop claims its bricks */
                a = udg_ink[t - T_ROCK];
                if (*vi & k) a |= 0x40;         /* in sight: BRIGHT */
            }
            if (dmr_force || sh[0] != t || sh[1] != a) {
                sh[0] = t; sh[1] = a;           /* the shadow mirrors the screen */
                cell_src = udg_bitmap + ((uint16_t)(uint8_t)(t - T_ROCK) << 3);
                cell_vaddr = ((uint16_t)dmr_y << 8) | (uint8_t)(c << 3);
                cell_col = attr_col[a];
                cell_out();
            }
        }
        k = (uint8_t)((k << 1) | (k >> 7));
        if (k == 1) { se++; vi++; mo++; }
    }
}

/* ======================================================================
 * The keyboard
 * ====================================================================== */

/* Row r of the matrix (0..10), active low. The interrupt handler scans the
 * matrix too, so it puts back the row we select; whichever way they
 * interleave, each reads the row it asked for. */
static uint8_t kb_row(uint8_t r) __naked __z88dk_fastcall
{
    __asm
    in   a, (0xAA)
    and  0xF0               ; keep the cassette, CAPS LED and click bits
    or   l
    out  (0xAA), a
    in   a, (0xA9)
    ld   l, a
    ret
    __endasm;
}

/* The international matrix, row by row, bit 0 first: what each key types,
 * plain and with SHIFT, as the game's codes -- the ZX's in_inkey's, so the
 * cursor keys are 8 (left) 9 (right) 10 (down) 11 (up), ENTER 13, DEL and BS
 * 12. 0: no key the game reads (the modifiers, the function keys, the dead
 * key). Rows 9 and 10 are the numeric keypad, where a machine has one.
 * Regional layouts are the keyboard phase's. */
static const uint8_t keys[2][88] = { {
    '0', '1', '2', '3', '4', '5', '6', '7',
    '8', '9', '-', '=', '\\', '[', ']', ';',
    '\'', '`', ',', '.', '/', 0, 'a', 'b',
    'c', 'd', 'e', 'f', 'g', 'h', 'i', 'j',
    'k', 'l', 'm', 'n', 'o', 'p', 'q', 'r',
    's', 't', 'u', 'v', 'w', 'x', 'y', 'z',
    0, 0, 0, 0, 0, 0, 0, 0,                 /* SHIFT CTRL GRAPH CAPS CODE F1-F3 */
    0, 0, 27, 0, 0, 12, 0, 13,              /* F4 F5 ESC TAB STOP BS SELECT RET */
    ' ', 0, 0, 12, 8, 11, 10, 9,            /* SPC HOME INS DEL < ^ v >         */
    '*', '+', '/', '0', '1', '2', '3', '4',
    '5', '6', '7', '8', '9', '-', ',', '.'
}, {
    ')', '!', '@', '#', '$', '%', '^', '&',
    '*', '(', '_', '+', '|', '{', '}', ':',
    '"', '~', '<', '>', '?', 0, 'A', 'B',
    'C', 'D', 'E', 'F', 'G', 'H', 'I', 'J',
    'K', 'L', 'M', 'N', 'O', 'P', 'Q', 'R',
    'S', 'T', 'U', 'V', 'W', 'X', 'Y', 'Z',
    0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 27, 0, 0, 12, 0, 13,
    ' ', 0, 0, 12, 8, 11, 10, 9,
    '*', '+', '/', '0', '1', '2', '3', '4',
    '5', '6', '7', '8', '9', '-', ',', '.'
} };

/* The key down now, 0 for none: the first in matrix order that types
 * something, SHIFT applied. */
int msx_inkey(void)
{
    const uint8_t *map = keys[!(kb_row(6) & 1)];
    uint8_t r, b, down;

    for (r = 0; r < 11; r++, map += 8) {
        down = (uint8_t)~kb_row(r);
        for (b = 0; down; b++, down >>= 1)
            if ((down & 1) && map[b])
                return map[b];
    }
    return 0;
}

void msx_wait_nokey(void)
{
    uint8_t r;
again:
    for (r = 0; r < 11; r++)
        if (kb_row(r) != 0xFF) goto again;
}

/* ======================================================================
 * The frame interrupt -- the Spectrum ROM's IM1 handler, as far as the game
 * leans on it: a frame count in JIFFY (MM_FRAMES) and a latch for a new key
 * press in MM_FLAGS bit 5 (attract.c reads it, so a tap during a slow redraw
 * is not lost). Bit 0 there is its own "a key was down last frame". Page 0's
 * 0x0038 jumps here, so it must be resident.
 * ====================================================================== */
void msx_isr(void) __naked
{
    __asm
    push af
    push bc
    push de
    push hl
    in   a, (0x99)              ; the status read acknowledges the interrupt
    ld   (_isr_st), a           ; for H.TIMI, below
    ld   hl, (0xFC9E)           ; JIFFY, as the BIOS handler counts it
    inc  hl
    ld   (0xFC9E), hl
    in   a, (0xAA)
    ld   h, a                   ; the row the game has selected, put back below
    and  0xF0
    ld   l, a
    ld   c, 0xFF                ; AND of every row: 0xFF = nothing down
    ld   b, 11                  ; rows 0..10 (row = 11 - b)
isr_row:
    ld   a, l
    out  (0xAA), a
    in   a, (0xA9)
    ld   e, a
    ld   a, b
    cp   5                      ; row 6: a modifier alone is no key
    ld   a, e
    jr   nz, isr_and
    or   0x1F
isr_and:
    and  c
    ld   c, a
    inc  l
    djnz isr_row
    ld   a, h
    out  (0xAA), a
    ld   hl, MM_FLAGS
    ld   a, c
    inc  a                      ; Z: nothing down
    jr   z, isr_up
    bit  0, (hl)
    jr   nz, isr_out            ; still the key that was down last frame
    ld   a, (hl)
    or   0x21                   ; a new press: latch bit 5, note bit 0
    ld   (hl), a
    jr   isr_out
isr_up:
    res  0, (hl)
isr_out:
    ld   a, (_dsk_tick)         ; the disk timers still running?
    or   a
    jr   z, isr_ret
    dec  a
    ld   (_dsk_tick), a
    ld   (_isr_sp), sp          ; a stack of our own: the frame may have
    ld   sp, _isr_stk + 64      ; come inside the banked-call trampoline
    push ix
    push iy
    ex   af, af
    push af
    exx
    push bc
    push de
    push hl
    ld   a, (_bios_id)          ; H.TIMI reaches the disk ROM through
    ld   l, a                   ; CALSLT, which is the BIOS: page 0 is
    call _p0_select             ; its for the call, interrupts still off
    ld   a, (_isr_st)
    call 0xFD9F                 ; H.TIMI, with the VDP status in A
    ld   a, (_ram_id)
    ld   l, a
    call _p0_select
    pop  hl
    pop  de
    pop  bc
    exx
    pop  af
    ex   af, af
    pop  iy
    pop  ix
    ld   sp, (_isr_sp)
isr_ret:
    pop  hl
    pop  de
    pop  bc
    pop  af
    ei
    reti
    __endasm;
}

/* ======================================================================
 * Page 0: BIOS <-> RAM (proto/msx/disk.c). Slot IDs are the BIOS's own
 * format, F000SSPP.
 * ====================================================================== */

#define EXPTBL ((volatile uint8_t *)0xFCC1)    /* bit 7: slot expanded      */
#define SLTTBL ((volatile uint8_t *)0xFCC5)    /* each slot's secondary reg */
#define H_STKE ((volatile uint8_t *)0xFEDA)    /* the hook we started from  */

static uint8_t bios_id, ram_id, cart_id, rom2_id;   /* page 0 BIOS, page 0 RAM, our ROM in pages 1, 2 */

static uint8_t in_a8(void) __naked
{
    __asm
    in   a, (0xA8)
    ld   l, a
    ret
    __endasm;
}

/* Put page 0 on slot `id`. Interrupts must be off. For an expanded slot its
 * secondary register answers at 0xFFFF only while page 3 is on that slot, so
 * page 3 visits it for a few instructions: registers only, no stack, no RAM.
 * Our own code is in page 1 and never moves. */
static void p0_select(uint8_t id) __naked __z88dk_fastcall
{
    __asm
    ld   c, l                   ; C = slot ID
    ld   a, c
    and  3
    ld   d, a                   ; D = primary slot
    bit  7, c
    jr   z, p0s_prim
    in   a, (0xA8)
    ld   b, a                   ; B = primary register, to put back
    and  0x3F
    ld   e, a
    ld   a, d
    rrca
    rrca                        ; primary << 6: page 3
    or   e
    out  (0xA8), a              ; page 3 -> the target slot
    ld   a, (0xFFFF)
    cpl                         ; reads back inverted
    and  0xFC
    ld   e, a
    ld   a, c
    rrca
    rrca
    and  3                      ; the target subslot
    or   e
    ld   (0xFFFF), a            ; its page 0 -> that subslot
    ld   e, a
    ld   a, b
    out  (0xA8), a              ; page 3 home
    ld   hl, 0xFCC5             ; keep SLTTBL[primary] true for the BIOS
    ld   a, l
    add  a, d
    ld   l, a
    ld   (hl), e
p0s_prim:
    in   a, (0xA8)
    and  0xFC
    or   d
    out  (0xA8), a
    ret
    __endasm;
}

static uint8_t slot_of_page(uint8_t page)
{
    uint8_t sh = page << 1;
    uint8_t prim = (in_a8() >> sh) & 3;

    if (!(EXPTBL[prim] & 0x80))
        return prim;
    return 0x80 | ((SLTTBL[prim] >> sh) & 3) << 2 | prim;
}

static uint8_t p0_is_ram(void)          /* whatever page 0 is now; DI */
{
    volatile uint8_t *p = (volatile uint8_t *)0x0100;
    uint8_t old = *p, ok;

    *p = 0xA5;
    ok = *p == 0xA5;
    *p = 0x5A;
    ok &= *p == 0x5A;
    *p = old;
    return ok;
}

/* 16 KB of RAM for page 0, found as the BIOS finds it for pages 2 and 3:
 * page 3's slot first (the main RAM, and usually all 64 KB of it), then every
 * slot and subslot. Page 3's slot is not enough: the Sony HB-F500P keeps
 * pages 2-3 of RAM in 0-0, beside the BIOS, and pages 0-1 in 0-2. */
static uint8_t p0_find(void)
{
    uint8_t prim, sub, id, first;

    bios_id = slot_of_page(0);
    first = slot_of_page(3);
    __asm__("di");
    ram_id = 0xFF;
    if (first != bios_id) {
        p0_select(first);
        if (p0_is_ram())
            ram_id = first;
    }
    for (prim = 0; prim < 4 && ram_id == 0xFF; ++prim)
        for (sub = 0; sub < 4 && ram_id == 0xFF; ++sub) {
            id = EXPTBL[prim] & 0x80 ? 0x80 | sub << 2 | prim : prim;
            if (id != bios_id && id != first) {
                p0_select(id);
                if (p0_is_ram())
                    ram_id = id;
            }
            if (!(EXPTBL[prim] & 0x80))
                break;
        }
    p0_select(bios_id);
    __asm__("ei");
    return ram_id != 0xFF;
}

/* What a machine with no 64 KB gets: a line through the BIOS, still in
 * page 0, on whatever text screen BASIC left -- then a stop. */
static uint8_t chput_c;

static void chput(void) __naked
{
    __asm
    ld   a, (_chput_c)
    push ix
    push iy
    call 0x00A2                 ; CHPUT
    pop  iy
    pop  ix
    ret
    __endasm;
}

static void refuse(const char *s)
{
    while (*s) { chput_c = (uint8_t)*s++; chput(); }
    for (;;) __asm__("di\n halt");
}

void msx_boot(void)
{
    H_STKE[0] = 0xC9;                   /* the hook brought us here: never again */
    cart_id = slot_of_page(1);          /* for the disk error handler (d_tramp) */
    rom2_id = slot_of_page(2);          /* and our banks, which the disk calls move */
    if (!p0_find())
        refuse("NextHack needs an MSX with 64 KB of RAM.");
    __asm__("di");
    p0_select(ram_id);
    *(volatile uint8_t *)0x0038 = 0xC3;                 /* JP msx_isr */
    *(volatile uint16_t *)0x0039 = (uint16_t)msx_isr;
    *(volatile uint8_t *)MM_FLAGS = 0;
    __asm__("ei");
    vdp_init();
}

/* ======================================================================
 * Save files, through the disk ROM's BDOS (2026-12-11). The FCB functions
 * at 0xF37D, as proto/msx/disk.c proved them: they are the same on every
 * disk ROM, DOS1's included. Page 0 goes back to the BIOS around each call
 * (bdos()), since the disk ROM calls it. Records are one byte long, so the
 * file is exactly as long as what was written, and a random block read
 * reports exactly what it found.
 *
 * A FILE GOES OUT IN ONE CALL, from page 2's RAM. Our ROM's banks hide it
 * (RAMAD2 names it; dsk_ready tries it once), and 16 KB holds any file of
 * ours whole. file_write gathers the file there and file_close writes it
 * with one block write; file_open reads it all in with one block read, and
 * file_read hands it out. The disk sets the pace, not the calls: a sector
 * buffer in page 3 cost a DSKIO per sector, ~0.45 s each (most of a turn
 * of the disk lost between two), 6.6 s a save; one block hands DOS1 the
 * whole sectors in one DSKIO, eight from the DTA, and the tail through its
 * own buffer: 3.4 s, and 3.6 to load (Expert DD Plus, openMSX). During
 * a call page 2 holds that RAM (the DTA), page 1 the disk ROM and page 0
 * the BIOS, so the FCB lives in page 3, and no file_* pointer may point
 * into page 2 (off_page2; a write from there fails the save).
 *
 * Read out of the disk ROM itself (the Expert DD Plus's, the NMS 8245's and
 * a generic Microsoft one disassemble to the same kernel), two things the
 * books leave out decide the rest:
 *
 * A DISK ERROR NEVER COMES BACK. The kernel calls the handler DISKVE names
 * (0xF323, a pointer to a pointer) and on "abort" jumps through 0xF1E6,
 * which Disk BASIC leaves at 0: it never aborts, its handler raises a BASIC
 * error instead ("Disk offline"), and that would be the end of the game. So
 * dsk_ready puts ours in, a few bytes of code in page 3 (d_tramp: page 1 is
 * the disk ROM's while it runs), which does what BASIC's does and leaves:
 * it puts our ROM back in page 1 through ENASLT, the stack back where
 * bdos_call left it, and bdos returns 0xFF. The kernel is abandoned
 * mid-call exactly as BASIC abandons it, which DOS1 is built for. BREAKV
 * (0xF325), its CTRL-STOP vector, gets the same handler.
 *
 * THE DISK ROM'S TIMERS RUN ON H.TIMI, which our interrupt handler replaces
 * with the BIOS's: the motor-off count and the two disk-change counts are
 * decremented there, a frame at a time. Left alone, the drive would spin
 * for good after the first access, and worse, DSKCHG would read its
 * frozen count as "not changed" for good: a disk swapped after the boot's
 * look for a save would be written with the first disk's FAT. So for 255
 * frames after every call (dsk_tick) msx_isr calls H.TIMI, with page 0 on
 * the BIOS for the CALSLT in it, as the BIOS's own handler would: every one
 * of those counts is a byte, so by then each has run out.
 *
 * Proven on DOS1, MSX-DOS 2.2 and Nextor 3.0.1. NEXTOR 2.0.1 IN MSX-DOS 1
 * MODE (an MSX1's only mode, and an MSX2's when a cartridge starts from
 * H.STKE) cannot: its kernel passes every file-data sector to the driver
 * with DOS1's DSKIO registers untranslated, and the driver refuses it
 * (C = 0x0C/0x0D here). Disk BASIC's BSAVE fails the same way, and pieces
 * smaller than a sector changed nothing, so the failure is left to take the
 * paths above; 3.0.1 does the same calls right. */

#define H_PHYD (*(volatile uint8_t *)0xFFA7)    /* RET (0xC9): no disk ROM */
#define DISKVE (*(volatile uint16_t *)0xF323)   /* -> -> the disk error handler */
#define BREAKV (*(volatile uint16_t *)0xF325)   /* -> -> the CTRL-STOP handler  */

#define F_OPEN   0x0F
#define F_CLOSE  0x10
#define F_DELETE 0x13
#define F_CREATE 0x16
#define F_SETDTA 0x1A
#define F_WRBLK  0x26
#define F_RDBLK  0x27

#define STAGE     ((uint8_t *)0x8000)  /* page 2's RAM, behind our ROM's banks */
#define STAGE_MAX 0x4000u
#define RAMAD2    (*(volatile uint8_t *)0xF343)   /* the disk ROM's: its slot */

uint8_t  file_bad;
uint16_t file_len, file_sum;

uint8_t  dsk_tick;                  /* frames of H.TIMI still owed (msx_isr) */
uint8_t  isr_st;                    /* the VDP status msx_isr read           */
uint16_t isr_sp;                    /* msx_isr's caller's stack               */
uint8_t  isr_stk[64];               /* and its own, for H.TIMI's CALSLT       */
uint8_t  dsk_err;                   /* the last disk error's C, for a test    */

static uint8_t  bd_c, bd_a, d_dead, d_ok, ram2_id;
static uint16_t bd_de, bd_hl, bd_sp;
static uint8_t  fcb[37];            /* page 3: the disk ROM can see it */
static uint8_t  d_tramp[18];
static uint16_t d_len, d_pos;       /* bytes staged; the next to hand out */
static uint8_t  d_mode;             /* 1 writing, 2 reading */

/* Put page 2 on slot `id`, as p0_select does page 0. Interrupts off. */
static void p2_select(uint8_t id) __naked __z88dk_fastcall
{
    __asm
    ld   c, l                   ; C = slot ID
    ld   a, c
    and  3
    ld   d, a                   ; D = primary slot
    bit  7, c
    jr   z, p2s_prim
    in   a, (0xA8)
    ld   b, a                   ; B = primary register, to put back
    and  0x3F
    ld   e, a
    ld   a, d
    rrca
    rrca                        ; primary << 6: page 3
    or   e
    out  (0xA8), a              ; page 3 -> the target slot
    ld   a, (0xFFFF)
    cpl                         ; reads back inverted
    and  0xCF
    ld   e, a
    ld   a, c
    add  a, a
    add  a, a                   ; the subslot, bits 2-3 -> 4-5
    and  0x30
    or   e
    ld   (0xFFFF), a            ; its page 2 -> that subslot
    ld   e, a
    ld   a, b
    out  (0xA8), a              ; page 3 home
    ld   hl, 0xFCC5             ; keep SLTTBL[primary] true for the BIOS
    ld   a, l
    add  a, d
    ld   l, a
    ld   (hl), e
p2s_prim:
    ld   a, d
    rlca
    rlca
    rlca
    rlca                        ; primary << 4: page 2
    ld   d, a
    in   a, (0xA8)
    and  0xCF
    or   d
    out  (0xA8), a
    ret
    __endasm;
}

static void stage(uint8_t on)       /* page 2: its RAM, or our ROM back */
{
    __asm__("di");
    p2_select(on ? ram2_id : rom2_id);
    __asm__("ei");
}

static void bdos_call(void) __naked
{
    __asm
    push ix
    push iy
    ld   a, (_bd_c)
    ld   c, a
    ld   de, (_bd_de)
    ld   hl, (_bd_hl)
    ld   (_bd_sp), sp
    call 0xF37D
    ld   (_bd_a), a
    ld   (_bd_hl), hl
bd_back:
    pop  iy
    pop  ix
    ret
    __endasm;
}

/* Where d_tramp comes back to, our ROM in page 1 again (and interrupts off,
 * as ENASLT leaves them): the stack as bdos_call had it, a failure. */
static void bd_abort(void) __naked
{
    __asm
    ld   sp, (_bd_sp)
    ld   a, 1
    ld   (_d_dead), a
    ld   a, 0xFF
    ld   (_bd_a), a
    ld   hl, 0
    ld   (_bd_hl), hl
    jp   bd_back
    __endasm;
}

/* A BDOS call with DE and HL in; A comes back, and HL in bd_hl */
static uint8_t bdos(uint8_t c, const void *de, uint16_t hl)
{
    bd_c = c;
    bd_de = (uint16_t)de;
    bd_hl = hl;
    __asm__("di");
    p0_select(bios_id);
    p2_select(ram2_id);             /* STAGE is the DTA */
    __asm__("ei");
    bdos_call();
    __asm__("di");
    p0_select(ram_id);
    p2_select(rom2_id);
    __asm__("ei");
    dsk_tick = 255;
    return bd_a;
}

static uint8_t dsk_ready(void)
{
    uint8_t *t = d_tramp;
    if (H_PHYD == 0xC9)
        return 0;
    if (!d_ok) {                    /* RAMAD2 is RAM? (2: no, so no disk) */
        volatile uint8_t *m = STAGE;
        ram2_id = RAMAD2;
        d_ok = 2;
        stage(1);
        *m = 0xA5;
        if (*m == 0xA5) {
            *m = 0x5A;
            if (*m == 0x5A)
                d_ok = 1;
        }
        stage(0);
    }
    if (d_ok != 1)
        return 0;
    if (DISKVE != (uint16_t)t) {
        *(uint16_t *)(t + 0) = (uint16_t)(t + 4);   /* what DISKVE points at */
        *(uint16_t *)(t + 2) = (uint16_t)(t + 4);   /* and BREAKV            */
        t[4] = 0x79;                                /* ld a,c                */
        t[5] = 0x32;                                /* ld (dsk_err),a        */
        *(uint16_t *)(t + 6) = (uint16_t)&dsk_err;
        t[8] = 0x3E;  t[9] = cart_id;               /* ld a,<our slot>       */
        t[10] = 0x26; t[11] = 0x40;                 /* ld h,0x40: page 1     */
        t[12] = 0xCD; t[13] = 0x24; t[14] = 0x00;   /* call ENASLT           */
        t[15] = 0xC3;                               /* jp bd_abort           */
        *(uint16_t *)(t + 16) = (uint16_t)bd_abort;
        DISKVE = (uint16_t)t;
        BREAKV = (uint16_t)(t + 2);
    }
    d_dead = 0;
    return 1;
}

/* "nexthack.sav" -> "NEXTHACKSAV", the FCB's 8+3, blank-padded */
static void fcb_name(const char *s)
{
    uint8_t i = 0, c;
    memset(fcb, 0, sizeof fcb);
    memset(fcb + 1, ' ', 11);
    while ((c = (uint8_t)*s++) != 0 && c != '.')
        if (i < 8) fcb[1 + i++] = c >= 'a' && c <= 'z' ? c - 32 : c;
    for (i = 8; c && (c = (uint8_t)*s++) != 0 && i < 11; ++i)
        fcb[1 + i] = c >= 'a' && c <= 'z' ? c - 32 : c;
}

/* An open FCB reads and writes one-byte records from the first, at STAGE */
static void fcb_rec1(void)
{
    fcb[14] = 1;
    fcb[15] = 0;
    fcb[33] = fcb[34] = fcb[35] = fcb[36] = 0;
    bdos(F_SETDTA, STAGE, 0);
    d_len = d_pos = 0;
}

/* Is [a, a+n) clear of page 2? Only RAM elsewhere is ever staged. */
static uint8_t off_page2(const void *a, uint16_t n)
{
    uint16_t lo = (uint16_t)a;
    return lo >= 0xC000 || (uint32_t)lo + n <= 0x8000;
}

uint8_t file_create(const char *name)
{
    if (!dsk_ready())
        return FILE_ERR;
    fcb_name(name);
    if (bdos(F_CREATE, fcb, 0))
        return FILE_ERR;
    fcb_rec1();
    d_mode = 1;
    return 0;
}

/* The whole file comes in at once: one block read, the sectors in as few
 * DSKIOs as the kernel can make them. A file past 16 KB is not one of ours,
 * and its first 16 KB fail the trailer's sum. */
uint8_t file_open(const char *name)
{
    if (!dsk_ready())
        return FILE_ERR;
    fcb_name(name);
    if (bdos(F_OPEN, fcb, 0))
        return FILE_ERR;
    fcb_rec1();
    bdos(F_RDBLK, fcb, STAGE_MAX);  /* 1 at the end of the file: expected */
    d_len = bd_hl;
    d_mode = 2;
    return 0;
}

void file_write(uint8_t h, const void *src, uint16_t n)
{
    const uint8_t *s = (const uint8_t *)src;
    uint16_t i;
    (void)h;
    for (i = 0; i < n; i++)
        file_sum += s[i];
    file_len += n;
    if (!off_page2(src, n) || n > STAGE_MAX - d_len) {
        file_bad = 1;
        return;
    }
    stage(1);
    memcpy(STAGE + d_len, s, n);
    stage(0);
    d_len += n;
}

uint16_t file_read(uint8_t h, void *dst, uint16_t n)
{
    (void)h;
    if (n > d_len - d_pos)
        n = d_len - d_pos;
    if (!off_page2(dst, n))
        return 0;
    stage(1);
    memcpy(dst, STAGE + d_pos, n);
    stage(0);
    d_pos += n;
    file_len += n;
    return n;
}

/* A write goes out here, all of it in one block write. */
void file_close(uint8_t h)
{
    (void)h;
    if (d_mode == 1) {
        if (d_len && !d_dead && (bdos(F_WRBLK, fcb, d_len) || bd_hl != d_len))
            file_bad = 1;
        if (d_dead || bdos(F_CLOSE, fcb, 0))
            file_bad = 1;
    } else if (d_mode == 2 && !d_dead)
        bdos(F_CLOSE, fcb, 0);
    d_mode = 0;
}

void file_remove(const char *name)
{
    if (!dsk_ready())
        return;
    fcb_name(name);
    bdos(F_DELETE, fcb, 0);
}
