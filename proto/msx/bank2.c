/* Bank 2 (CODE_2 / RODATA_2). */
#include "proto.h"

static const char sig[] = SIG2;

uint16_t b2_sig(void) __banked
{
    return sig_sum(sig);
}

uint32_t b2_chain(uint8_t n, uint32_t acc) __banked
{
    if (n == 0)
        return acc;
    acc = acc * 3 + 2 + sig_sum(sig);
    return b3_chain(n - 1, acc);
}
