/* disk.rom -- the data-RAM answer for a MegaROM that must save to disk.
 *
 * proto.rom starts from the cartridge's INIT, which keeps the disk ROM from
 * ever initialising: 13 KB of page-3 RAM, but no BDOS, so no save. A cart
 * that saves must start after the disk ROM (msx_rom_header.asm hooks
 * H.STKE), and by then the disk work area has pulled HIMEM down to
 * 0xDE77-0xDE79 (measured on four disk machines): about 7.8 KB, under the
 * ~10 KB of data NextHack needs. The hook is called with no disk ROM too
 * (real BIOS and C-BIOS), so one header serves both kinds of machine.
 *
 * The answer tried here: on a 64 KB machine, put RAM in page 0 too, for the
 * whole game, the way the Spectrum keeps Bank 5 -- 16 KB always mapped, at
 * fixed addresses. Where that RAM lives is searched, not assumed (p0_find).
 * The BIOS goes out with it, so:
 *   - our own interrupt handler sits at 0x0038 in that RAM (it bumps JIFFY,
 *     so code timed by it keeps working, and acknowledges the VDP);
 *   - page 0 goes back to the BIOS only around a BDOS call (bdos()), and
 *     what a save writes passes through a page-3 buffer, since the disk ROM
 *     sees the BIOS in page 0 and our ROM (not RAM) in page 2.
 *
 * Proves: deferred start with BDOS available; page 0 = RAM with our ISR;
 * banked calls and their stress under that ISR, the page-0 data untouched;
 * a 16 KB save of page 0 through BDOS (FCB functions, so DOS1 disk ROMs
 * too) and its load back into page 0, byte for byte.
 */
#include <stdint.h>
#include <string.h>
#include "proto.h"
#include "common.h"

#define EXPTBL  ((volatile uint8_t *)0xFCC1)   /* bit 7: slot expanded */
#define SLTTBL  ((volatile uint8_t *)0xFCC5)   /* BIOS mirror of each slot's
                                                  secondary register */
#define H_STKE  ((volatile uint8_t *)0xFEDA)
/* A disk ROM hooks H.PHYD; with none it stays RET. (0xF37D, the BDOS entry,
 * is only meaningful once a disk ROM has set it: without one it is not RET
 * but whatever the BIOS left, and calling it ran wild -- openMSX, Expert
 * GPC-1 and C-BIOS, 2026-11-21.) */
#define H_PHYD (*(volatile uint8_t *)0xFFA7)
#define HAVE_DISK (H_PHYD != 0xC9)

/* Page 0 RAM: 0x0000-0x00FF keeps the vectors (our ISR's jump at 0x38). */
#define P0_BASE 0x0100
#define P0_SIZE 0x3F00
static uint8_t __at(P0_BASE) p0[P0_SIZE];

enum {
    R_MAGIC, R_DONE, R_HIMEM, R_SP, R_PHYD, R_STKE, R_BIOS_ID, R_P3_ID,
    R_RAM_ID, R_P0_RAM_OK, R_TICKS, R_CHAIN_OK, R_STRESS_ERR, R_P0_SUM0,
    R_P0_SUM1, R_CREATE_RC, R_WRITE_RC, R_WRITTEN, R_CLOSE_RC, R_OPEN_RC,
    R_READ_RC, R_READ, R_READ_BAD, R_P0_FINAL_OK, R_STAGE, R_COUNT
};
/* the same order, for words.tcl to label the dump */
const char r2_names[] =
    "magic done himem sp phyd stke bios_id p3_id ram_id p0_ram_ok ticks "
    "chain_ok stress_err p0_sum0 p0_sum1 create_rc write_rc written close_rc "
    "open_rc read_rc read read_bad p0_final_ok stage";
uint16_t r2[R_COUNT];

#define STRESS_N 300
#define CHUNK    512

/* ---- page 0: BIOS <-> RAM ----------------------------------------------
 *
 * Slot IDs are the BIOS's own format, F000SSPP. All port I/O here is asm on
 * purpose: written as C, zsdcc -SO3 compiled
 *     PSL = (PSL & 0xFC) | psl_ram;        (__sfr __at 0xA8 PSL)
 * to `ld a,(_psl_ram) / out (0xA8),a` -- the `in` dropped -- which put pages
 * 1-3 on slot 0 and killed the machine (openMSX, 2026-11-21). A plain
 * `x = PSL;` did read the port; the read-modify-write did not. Port I/O in
 * the MSX platform layer has to be asm (or a call), never an __sfr RMW. */

static uint8_t bios_id, ram_id;
static uint8_t isr_in;          /* our handler is in page-0 RAM */

static void isr(void) __naked
{
    __asm
    push af
    push hl
    in   a, (0x99)              ; status read acknowledges the frame interrupt
    ld   hl, (0xFC9E)           ; JIFFY, as the BIOS handler would
    inc  hl
    ld   (0xFC9E), hl
    pop  hl
    pop  af
    ei
    reti
    __endasm;
}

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
    volatile uint8_t *p = (volatile uint8_t *)P0_BASE;
    uint8_t old = *p, ok;

    *p = 0xA5;
    ok = *p == 0xA5;
    *p = 0x5A;
    ok &= *p == 0x5A;
    *p = old;
    return ok;
}

/* Find 16 KB of RAM for page 0, as the BIOS finds it for pages 2 and 3:
 * page 3's slot first (the main RAM, and usually all 64 KB of it), then
 * every slot and subslot. Page 3's slot is not enough: the Sony HB-F500P
 * keeps pages 2-3 of RAM in 0-0, beside the BIOS, and pages 0-1 in 0-2. */
static uint8_t p0_find(void)
{
    uint8_t prim, sub, id, first;

    bios_id = slot_of_page(0);
    first = slot_of_page(3);
    r2[R_BIOS_ID] = bios_id;
    r2[R_P3_ID] = first;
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
    r2[R_RAM_ID] = ram_id;
    return ram_id != 0xFF;
}

static void p0_ram(void)
{
    __asm__("di");
    p0_select(ram_id);
    if (!isr_in) {                      /* first time: before any EI */
        *(volatile uint8_t *)0x0038 = 0xC3;             /* JP isr */
        *(volatile uint16_t *)0x0039 = (uint16_t)isr;
        isr_in = 1;
    }
    __asm__("ei");
}

static void p0_bios(void)
{
    __asm__("di");
    p0_select(bios_id);
    __asm__("ei");
}

/* ---- BDOS through the disk ROM's hook at 0xF37D --------------------------- */

static uint8_t  bd_c, bd_a;
static uint16_t bd_de, bd_hl;

static void bdos_call(void) __naked
{
    __asm
    push ix
    push iy
    ld   a, (_bd_c)
    ld   c, a
    ld   de, (_bd_de)
    ld   hl, (_bd_hl)
    call 0xF37D
    ld   (_bd_a), a
    ld   (_bd_hl), hl
    pop  iy
    pop  ix
    ret
    __endasm;
}

static uint8_t bdos(uint8_t c, void *de, uint16_t hl)
{
    bd_c = c;
    bd_de = (uint16_t)de;
    bd_hl = hl;
    p0_bios();
    bdos_call();
    p0_ram();
    return bd_a;
}

#define F_OPEN   0x0F
#define F_CLOSE  0x10
#define F_CREATE 0x16
#define F_SETDTA 0x1A
#define F_WRBLK  0x26
#define F_RDBLK  0x27

static uint8_t fcb[37];
static uint8_t dbuf[CHUNK];              /* page 3: the disk ROM can see it */

static void fcb_init(void)
{
    memset(fcb, 0, sizeof fcb);
    memcpy(fcb + 1, "PROTO   SAV", 11);
}

static void fcb_rec1(void)              /* 1-byte records, from record 0 */
{
    fcb[14] = 1;
    fcb[15] = 0;
    fcb[33] = fcb[34] = fcb[35] = fcb[36] = 0;
}

/* ---- the data ------------------------------------------------------------- */

static uint8_t pat(uint16_t i)
{
    return (uint8_t)(i ^ (i >> 7)) + 0x3D;
}

static uint16_t p0_sum(void)
{
    uint16_t s = 0, i;
    for (i = 0; i < P0_SIZE; ++i)
        s = (s << 1) + (s >> 15) + p0[i];
    return s;
}

static uint8_t p0_is_pattern(void)
{
    uint16_t i;
    for (i = 0; i < P0_SIZE; ++i)
        if (p0[i] != pat(i))
            return 0;
    return 1;
}

void main(void)
{
    uint16_t i, off, n, s1, s2, s3;
    uint32_t want;
    uint8_t rc;

    r2[R_SP] = get_sp();
    r2[R_HIMEM] = HIMEM;
    r2[R_PHYD] = H_PHYD;                 /* 0xC9 RET: no disk ROM */
    r2[R_STKE] = H_STKE[0];              /* 0xF7: we came in through it */
    H_STKE[0] = 0xC9;                    /* and never again */
    r2[R_MAGIC] = 0x4D53;
    r2[R_STAGE] = 1;

    bios_init32();
    puts_at(0, 0, "NEXTHACK MSX: PAGE 0 + SAVE");
    puts_at(0, 1, "HIMEM");
    puts_at(6, 1, hex16(r2[R_HIMEM]));
    puts_at(12, 1, "BDOS");
    puts_at(17, 1, HAVE_DISK ? "OK" : "NONE");

    /* page 0 -> RAM, our ISR in it */
    if (!p0_find()) {
        line(3, "NO RAM FOR PAGE 0", 0);
        goto out;
    }
    p0_ram();
    p0[0] = 0xA5;
    rc = p0[0] == 0xA5;
    p0[0] = 0x5A;
    rc &= p0[0] == 0x5A;
    rc &= *(volatile uint8_t *)0x0038 == 0xC3;
    r2[R_P0_RAM_OK] = rc;
    line(3, "PAGE 0 RAM IN SLOT", rc);
    puts_at(19, 3, hex16(ram_id) + 2);
    r2[R_STAGE] = 2;

    for (i = 0; i < P0_SIZE; ++i)
        p0[i] = pat(i);
    r2[R_P0_SUM0] = p0_sum();

    /* banked code under our ISR */
    r2[R_TICKS] = b3_wait_ticks(10);
    line(4, "OUR ISR, IN BANK 3", r2[R_TICKS] == 10);
    s1 = sig_sum(SIG1);
    s2 = sig_sum(SIG2);
    s3 = sig_sum(SIG3);
    want = chain_model(CHAIN_N, s1, s2, s3);
    r2[R_CHAIN_OK] = b1_chain(CHAIN_N, 7) == want;
    line(5, "CHAIN 1>2>3>1 x10", r2[R_CHAIN_OK]);
    puts_at(0, 6, "STRESS...");
    for (i = 0; i < STRESS_N; ++i)
        if (b1_chain(CHAIN_N, 7) != want)
            ++r2[R_STRESS_ERR];
    line(6, "STRESS 300, NO ERRORS", !r2[R_STRESS_ERR]);
    r2[R_P0_SUM1] = p0_sum();
    line(7, "PAGE 0 DATA INTACT", r2[R_P0_SUM1] == r2[R_P0_SUM0]);
    r2[R_STAGE] = 3;

    if (!HAVE_DISK) {
        puts_at(0, 9, "NO DISK ROM: SAVE SKIPPED");
        goto out;
    }

    /* save page 0 */
    fcb_init();
    r2[R_CREATE_RC] = bdos(F_CREATE, fcb, 0);
    fcb_rec1();
    bdos(F_SETDTA, dbuf, 0);
    for (off = 0; off < P0_SIZE; off += n) {
        n = P0_SIZE - off < CHUNK ? P0_SIZE - off : CHUNK;
        memcpy(dbuf, p0 + off, n);
        rc = bdos(F_WRBLK, fcb, n);
        r2[R_WRITTEN] += bd_hl;
        if (rc) {
            r2[R_WRITE_RC] = 0x100 | rc;
            break;
        }
    }
    r2[R_CLOSE_RC] = bdos(F_CLOSE, fcb, 0);
    line(9, "SAVE 16128 B", !r2[R_CREATE_RC] && !r2[R_WRITE_RC]
                            && r2[R_WRITTEN] == P0_SIZE && !r2[R_CLOSE_RC]);
    r2[R_STAGE] = 4;

    /* wipe page 0, load it back */
    memset(p0, 0, P0_SIZE);
    fcb_init();
    r2[R_OPEN_RC] = bdos(F_OPEN, fcb, 0);
    fcb_rec1();
    bdos(F_SETDTA, dbuf, 0);
    for (off = 0; off < P0_SIZE; off += n) {
        n = P0_SIZE - off < CHUNK ? P0_SIZE - off : CHUNK;
        rc = bdos(F_RDBLK, fcb, n);
        r2[R_READ] += bd_hl;
        if (rc) {
            r2[R_READ_RC] = 0x100 | rc;
            break;
        }
        for (i = 0; i < n; ++i)
            if (dbuf[i] != pat(off + i))
                ++r2[R_READ_BAD];
        memcpy(p0 + off, dbuf, n);
    }
    bdos(F_CLOSE, fcb, 0);
    r2[R_P0_FINAL_OK] = p0_is_pattern();
    line(10, "LOAD BACK INTO PAGE 0", !r2[R_OPEN_RC] && !r2[R_READ_RC]
                                     && r2[R_READ] == P0_SIZE && !r2[R_READ_BAD]
                                     && r2[R_P0_FINAL_OK]);
    r2[R_STAGE] = 5;

out:
    puts_at(0, 12, "STACK");
    puts_at(6, 12, hex16(r2[R_SP]));
    r2[R_DONE] = 1;
    for (;;)
        ;
}
