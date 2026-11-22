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

static uint8_t bios_id, ram_id;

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
 * Save files. The disk ROM's BDOS is the save phase's (proto/msx proved it
 * through FCBs, page 0 swapped back to the BIOS around each call); until
 * then the MSX has no disk, as a 128K without a DivMMC has none, and every
 * file op fails cleanly.
 * ====================================================================== */

uint8_t  file_bad;
uint16_t file_len, file_sum;

uint8_t file_create(const char *name) { (void)name; return FILE_ERR; }
uint8_t file_open(const char *name)   { (void)name; return FILE_ERR; }
void file_write(uint8_t h, const void *src, uint16_t n)
{
    (void)h; (void)src; (void)n;
    file_bad = 1;
}
uint16_t file_read(uint8_t h, void *dst, uint16_t n)
{
    (void)h; (void)dst; (void)n;
    return 0;
}
void file_close(uint8_t h)          { (void)h; }
void file_remove(const char *name)  { (void)name; }
