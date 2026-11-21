/* Bank 1 (CODE_1 / RODATA_1, mapped at 0x8000 when called). */
#include "proto.h"

static const char sig[] = SIG1;

/* 4 KB of const, to give the bank weight and to prove a big table reads
 * whole from inside its own bank. Values 0..255 sixteen times. */
#define B4(n)   (n), (n) + 1, (n) + 2, (n) + 3
#define B16(n)  B4(n), B4((n) + 4), B4((n) + 8), B4((n) + 12)
#define B64(n)  B16(n), B16((n) + 16), B16((n) + 32), B16((n) + 48)
#define B256(n) B64(n), B64((n) + 64), B64((n) + 128), B64((n) + 192)
static const uint8_t big[4096] = {
    B256(0), B256(0), B256(0), B256(0), B256(0), B256(0), B256(0), B256(0),
    B256(0), B256(0), B256(0), B256(0), B256(0), B256(0), B256(0), B256(0)
};

/* A pointer into this bank's consts handed to a RESIDENT leaf: legal, because
 * this bank stays paged in for the whole of a plain call to resident code. */
uint16_t b1_sig(void) __banked
{
    return sig_sum(sig);
}

int16_t b1_add(int16_t a, int16_t b) __banked
{
    return a + b;
}

uint16_t b1_bigsum(void) __banked
{
    uint16_t s = 0;
    const uint8_t *p = big;
    uint16_t i;
    for (i = 0; i < sizeof big; ++i)
        s += *p++;
    return s;
}

/* 1 -> 2 -> 3 -> 1 ... : every hop is a bank switch, and every return
 * unwinds one. */
uint32_t b1_chain(uint8_t n, uint32_t acc) __banked
{
    if (n == 0)
        return acc;
    acc = acc * 3 + 1 + sig_sum(sig);
    return b2_chain(n - 1, acc);
}
