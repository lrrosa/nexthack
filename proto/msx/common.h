/* Resident helpers shared by both prototype ROMs (proto.rom, disk.rom). */
#ifndef COMMON_H
#define COMMON_H

#include <stdint.h>

#define JIFFY  (*(volatile uint16_t *)0xFC9E)
#define HIMEM  (*(volatile uint16_t *)0xFC4A)

#define CHAIN_N 10

void bios_init32(void);                 /* SCREEN 1 via the BIOS */
void puts_at(uint8_t x, uint8_t y, const char *s);
void line(uint8_t y, const char *label, uint8_t ok);
const char *hex16(uint16_t v);
const char *dec16(uint16_t v);
uint16_t get_sp(void);
uint8_t cur_bank(void);                 /* the trampoline's page-2 bank */
uint32_t chain_model(uint8_t n, uint16_t s1, uint16_t s2, uint16_t s3);

#endif
