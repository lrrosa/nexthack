/* Resident helpers shared by both prototype ROMs. Resident = ROM bank 0, page
 * 1 (0x4000-0x7FFF), mapped for the whole run -- also while page 0 is RAM and
 * while a BDOS call has page 1 on the disk ROM (we only run again after it
 * returns through the inter-slot call). */
#include <stdint.h>
#include "proto.h"
#include "common.h"

__sfr __at 0x98 VDP_DATA;
__sfr __at 0x99 VDP_CTRL;

/* Banks hand pointers into their own consts here: legal, because a plain call
 * to resident code leaves the caller's bank in page 2. */
uint16_t sig_sum(const char *s)
{
    uint16_t sum = 0;
    while (*s)
        sum = (sum << 1) + (sum >> 15) + (uint8_t)*s++;
    return sum;
}

uint32_t chain_model(uint8_t n, uint16_t s1, uint16_t s2, uint16_t s3)
{
    uint32_t acc = 7;
    uint8_t k = 1;
    while (n--) {
        acc = acc * 3 + k + (k == 1 ? s1 : k == 2 ? s2 : s3);
        k = k == 3 ? 1 : k + 1;
    }
    return acc;
}

uint16_t get_sp(void) __naked
{
    __asm
    ld   hl, 2          ; SP as the caller sees it
    add  hl, sp
    ret
    __endasm;
}

/* The trampoline's __current_bank is not PUBLIC in rom.asm; GET_P2 is, and
 * exists only when the ASCII16 mapper path was assembled in. */
uint8_t cur_bank(void) __naked
{
    __asm
    EXTERN GET_P2
    call GET_P2
    ld   l, a
    ret
    __endasm;
}

void bios_init32(void) __naked
{
    __asm
    push ix
    push iy
    call 0x006F         ; INIT32: SCREEN 1, 32x24, font loaded into VRAM
    pop  iy
    pop  ix
    ei
    ret
    __endasm;
}

static void vdp_at(uint8_t x, uint8_t y)
{
    uint16_t a = 0x1800 + (uint16_t)y * 32 + x;   /* SCREEN 1 name table */
    __asm__("di");                                /* the ISR reads 0x99 */
    VDP_CTRL = a & 0xFF;
    VDP_CTRL = (a >> 8) | 0x40;
}

void puts_at(uint8_t x, uint8_t y, const char *s)
{
    vdp_at(x, y);
    while (*s)
        VDP_DATA = *s++;
    __asm__("ei");
}

static char buf[8];

const char *hex16(uint16_t v)
{
    static const char hx[] = "0123456789ABCDEF";
    buf[0] = hx[v >> 12];
    buf[1] = hx[(v >> 8) & 15];
    buf[2] = hx[(v >> 4) & 15];
    buf[3] = hx[v & 15];
    buf[4] = 0;
    return buf;
}

const char *dec16(uint16_t v)
{
    char *p = buf + 7;
    *p = 0;
    do {
        *--p = '0' + v % 10;
        v /= 10;
    } while (v);
    return p;
}

void line(uint8_t y, const char *label, uint8_t ok)
{
    puts_at(0, y, label);
    puts_at(22, y, ok ? "OK  " : "FAIL");
}
