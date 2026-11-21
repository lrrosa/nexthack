/* MSX MegaROM banking prototype -- proto.rom's resident half (ROM bank 0,
 * page 1). Starts straight from the cartridge's INIT, so a disk ROM in a
 * later slot never initialises: the full 0xC000-0xF380 is ours.
 *
 * Proves, on any MSX, what the NextHack port would rest on:
 *   1. __banked calls resident -> bank, with 8/16/32-bit args and returns;
 *   2. bank -> bank -> bank nesting (1 -> 2 -> 3 -> 1 ...), unwinding right;
 *   3. each bank reads its own consts, and may hand a pointer to them to a
 *      resident leaf (sig_sum);
 *   4. initialised DATA copied to RAM (0xC000), BSS zeroed;
 *   5. the BIOS interrupt running while a bank is paged and while the
 *      trampoline is on its private stack, thousands of times over;
 * and measures the trampoline's cost and the RAM left for game data.
 *
 * Results go to `res` (BSS, RAM) for test.tcl to read, and to the screen.
 */
#include <stdint.h>
#include "proto.h"
#include "common.h"

struct result {
    char     magic[6];     /* "PROTO" once main has started */
    uint8_t  done;         /* 1 when every test has run */
    uint8_t  sig_ok;       /* bit n-1: bank n's signature sum matched */
    uint8_t  add_ok;
    uint8_t  big_ok;
    uint8_t  chain_ok;
    uint8_t  data_ok;      /* initialised DATA arrived in RAM */
    uint8_t  bss_ok;       /* BSS was zeroed */
    uint8_t  bank_ok;      /* __current_bank back where it started */
    uint8_t  ticks_seen;   /* JIFFY ticks counted from inside bank 3 */
    uint8_t  bank_at_start;
    uint8_t  bank_at_end;
    uint16_t stress_loops;
    uint16_t stress_errors;
    uint16_t t_resident;   /* JIFFY ticks for CALLS resident calls */
    uint16_t t_banked;     /* JIFFY ticks for CALLS banked calls */
    uint16_t himem;
    uint16_t sp_at_main;
    uint32_t chain_got;
    uint32_t chain_want;
};

struct result res;                     /* BSS */
static uint8_t zeros[16];              /* BSS, must read 0 */
uint16_t init_word = 0xBEEF;           /* DATA, copied from ROM */

#define STRESS_N  2000
#define CALLS     10000

int16_t r_add(int16_t a, int16_t b)
{
    return a + b;
}

void main(void)
{
    uint16_t s1, s2, s3, i, t0;
    int16_t acc;
    uint8_t ok;

    res.sp_at_main = get_sp();
    res.himem = HIMEM;
    res.bank_at_start = cur_bank();
    res.magic[0] = 'P'; res.magic[1] = 'R'; res.magic[2] = 'O';
    res.magic[3] = 'T'; res.magic[4] = 'O'; res.magic[5] = 0;

    bios_init32();
    puts_at(0, 0, "NEXTHACK MSX MEGAROM PROTOTYPE");

    /* 4. DATA and BSS */
    res.data_ok = init_word == 0xBEEF;
    ok = 1;
    for (i = 0; i < sizeof zeros; ++i)
        if (zeros[i])
            ok = 0;
    res.bss_ok = ok;
    line(2, "DATA COPIED, BSS ZERO", res.data_ok && res.bss_ok);

    /* 1 + 3. one call into each bank, each summing its own consts */
    s1 = sig_sum(SIG1);
    s2 = sig_sum(SIG2);
    s3 = sig_sum(SIG3);
    res.sig_ok = (b1_sig() == s1) | (b2_sig() == s2) << 1 | (b3_sig() == s3) << 2;
    line(3, "BANK 1/2/3 CONSTS", res.sig_ok == 7);

    res.add_ok = b1_add(-1234, 5678) == 4444;
    line(4, "ARGS + 16-BIT RETURN", res.add_ok);

    res.big_ok = b1_bigsum() == 0xF800;
    line(5, "4 KB TABLE IN BANK 1", res.big_ok);

    /* 2. nesting, 32-bit through ten bank switches each way */
    res.chain_want = chain_model(CHAIN_N, s1, s2, s3);
    res.chain_got = b1_chain(CHAIN_N, 7);
    res.chain_ok = res.chain_got == res.chain_want;
    line(6, "CHAIN 1>2>3>1 x10", res.chain_ok);

    /* 5. the ISR while bank 3 is paged in */
    res.ticks_seen = b3_wait_ticks(10);
    line(7, "10 INTERRUPTS IN BANK 3", res.ticks_seen == 10);

    /* 5. stress: the chain over and over with interrupts on */
    puts_at(0, 9, "STRESS...");
    for (i = 0; i < STRESS_N; ++i) {
        if (b1_chain(CHAIN_N, 7) != res.chain_want)
            ++res.stress_errors;
        ++res.stress_loops;
    }
    puts_at(0, 9, "STRESS LOOPS");
    puts_at(13, 9, dec16(res.stress_loops));
    puts_at(19, 9, "ERR");
    puts_at(23, 9, dec16(res.stress_errors));

    /* cost: the same add, resident vs banked */
    acc = 0;
    t0 = JIFFY;
    for (i = 0; i < CALLS; ++i)
        acc = r_add(acc, (int16_t)i);
    res.t_resident = JIFFY - t0;
    t0 = JIFFY;
    for (i = 0; i < CALLS; ++i)
        acc = b1_add(acc, (int16_t)i);
    res.t_banked = JIFFY - t0;
    puts_at(0, 11, "10000 CALLS: RES");
    puts_at(17, 11, dec16(res.t_resident));
    puts_at(21, 11, "BNK");
    puts_at(25, 11, dec16(res.t_banked));

    res.bank_at_end = cur_bank();
    res.bank_ok = res.bank_at_end == res.bank_at_start;

    puts_at(0, 13, "HIMEM");
    puts_at(6, 13, hex16(res.himem));
    puts_at(12, 13, "SP");
    puts_at(15, 13, hex16(res.sp_at_main));

    puts_at(0, 15, res.sig_ok == 7 && res.add_ok && res.big_ok && res.chain_ok
                   && res.ticks_seen == 10 && !res.stress_errors && res.bank_ok
                   && res.data_ok && res.bss_ok
                   ? "ALL PASSED" : "SOMETHING FAILED");
    res.done = 1;

    for (;;)
        ;
}
