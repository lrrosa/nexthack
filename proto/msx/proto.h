/* MSX MegaROM banking prototype -- the interface between the resident page
 * (ROM bank 0, 0x4000-0x7FFF) and the three switchable banks (0x8000-0xBFFF,
 * ASCII16 mapper register at 0x7000).
 *
 * Every banked entry point is __banked; the bank a function lives in comes
 * from the --codeseg CODE_n / --constseg RODATA_n the build passes, exactly as
 * banks.json does for the Spectrum targets -- no #pragma in the sources.
 */
#ifndef PROTO_H
#define PROTO_H

#include <stdint.h>

/* The three signature strings, one per bank (each bank keeps its own copy in
 * its own RODATA; resident keeps another to know what the sums must be). */
#define SIG1 "NEXTHACK MEGAROM BANK ONE: consts live beside their code"
#define SIG2 "NEXTHACK MEGAROM BANK TWO -- read with the bank paged in"
#define SIG3 "NEXTHACK MEGAROM BANK THREE, the leaf of every chain..."

/* bank 1 */
uint16_t b1_sig(void) __banked;
int16_t  b1_add(int16_t a, int16_t b) __banked;
uint32_t b1_chain(uint8_t n, uint32_t acc) __banked;
uint16_t b1_bigsum(void) __banked;

/* bank 2 */
uint16_t b2_sig(void) __banked;
uint32_t b2_chain(uint8_t n, uint32_t acc) __banked;

/* bank 3 */
uint16_t b3_sig(void) __banked;
uint32_t b3_chain(uint8_t n, uint32_t acc) __banked;
uint8_t  b3_wait_ticks(uint8_t ticks) __banked;

/* resident helpers the banks may call back into (plain calls: page 1 is
 * always mapped) */
uint16_t sig_sum(const char *s);

#endif
