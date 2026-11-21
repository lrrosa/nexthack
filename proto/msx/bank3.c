/* Bank 3 (CODE_3 / RODATA_3). */
#include "proto.h"

static const char sig[] = SIG3;

uint16_t b3_sig(void) __banked
{
    return sig_sum(sig);
}

uint32_t b3_chain(uint8_t n, uint32_t acc) __banked
{
    if (n == 0)
        return acc;
    acc = acc * 3 + 3 + sig_sum(sig);
    return b1_chain(n - 1, acc);
}

/* Spin until the BIOS interrupt has bumped JIFFY `ticks` times, all while
 * this bank is the one in page 2: if the ISR disturbed the mapping, the
 * return into this loop would land in another bank's code. */
uint8_t b3_wait_ticks(uint8_t ticks) __banked
{
    volatile uint8_t *jiffy = (volatile uint8_t *)0xFC9E;
    uint8_t seen = 0;
    uint8_t last = *jiffy;
    uint16_t guard = 0;

    while (seen < ticks && ++guard) {
        uint8_t now = *jiffy;
        if (now != last) {
            last = now;
            ++seen;
        }
    }
    return seen;
}
