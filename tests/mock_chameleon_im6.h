#ifndef MOCK_CHAMELEON_IM6_H
#define MOCK_CHAMELEON_IM6_H

#include <stdint.h>
#include <stddef.h>
#include "via_chameleon_im6.h"

/* Host model of an IM6 module, the board clock and the I2C bus.
 *
 * Clock: a monotonic simulated time in ms (mock_im6_sim_ms) that advances on
 * sleeps and on every I2C call by its simulated duration. The board RTC value
 * is (origin + sim) modulo 4 194 304 000, the RTC ms modulus of the target.
 *
 * Module: a trigger clears FRESH at once and sets it again after the ready
 * delay (datasheet-conformant cycle). Register reads return the stale set
 * until that completion, the current set afterwards. */

#define MOCK_IM6_RTC_MOD_MS 4194304000ULL

typedef struct {
    uint8_t  reg;           /* register read, or 0x40 for a trigger write, 0xFF for the 0-byte probe write */
    uint8_t  is_write;
    uint32_t timeout_ms;    /* timeout the caller supplied */
    uint64_t start_ms;      /* sim time at call start */
    uint64_t end_ms;        /* sim time at call end */
    uint32_t rtc_start_ms;
    uint32_t rtc_end_ms;
    uint8_t  scoped;        /* a tick scope was open during the call */
    uint32_t tick_end_ms;   /* scoped HAL tick (RTC elapsed since scope start) at call end */
    uint8_t  saw_ready;     /* this status read observed FRESH after the clear */
    uint8_t  failed;        /* returned an error */
} mock_im6_call_t;

void     mock_im6_reset(void);

/* clock */
uint64_t mock_im6_sim_ms(void);
void     mock_im6_set_rtc_origin(uint32_t origin_ms);
size_t   mock_im6_sleep_total_ms(void);

/* module */
void mock_im6_set_present(int present);
void mock_im6_set_ready_delay_ms(uint32_t ms);
void mock_im6_set_status_ready(uint8_t v);              /* status once ready, default 0x07 */
void mock_im6_set_status_stuck(int on, uint8_t v);      /* status register always reads v */
void mock_im6_set_temp_x100(int16_t v);
void mock_im6_set_comp(uint8_t ch, uint32_t ohm);
void mock_im6_set_raw(uint8_t ch, uint32_t ohm);
void mock_im6_set_ref(uint32_t ohm);
void mock_im6_set_id(const uint8_t id[8]);
void mock_im6_set_battery_mv(uint16_t mv);

/* bus */
void mock_im6_set_call_ms(uint32_t ms);                 /* duration of a successful call */
void mock_im6_set_extra_ms_on_ready_read(uint32_t ms);  /* HAL wait inside the first ready status read */
void mock_im6_stuck_bus(int on);                        /* every call times out */
void mock_im6_timeout_next_read_of(uint8_t reg);        /* one-shot timeout */
void mock_im6_nack_reg(uint8_t reg);                    /* persistent NACK on reads of reg */
void mock_im6_nack_trigger(int on);
void mock_im6_set_delay_overshoot_ms(uint32_t ms);      /* every board delay ends this much late (RTC tick granularity) */
void mock_im6_set_extra_ms_on_reg(uint8_t reg, uint32_t ms); /* reads of reg run this much longer than the caller's bound */
void mock_im6_set_status_script(const uint8_t *seq, size_t n); /* status reads return seq[0..n-1] in turn after the trigger, then the ready value */

/* diagnostic image hooks */
void mock_im6_diag_print_cost(uint32_t ms);            /* every accepted print takes this long (9600 baud ~ 25 ms a line) */
void mock_im6_diag_stall(int on);                       /* chameleon_board_diag_try always fails */
size_t mock_im6_diag_line_count(void);
const char *mock_im6_diag_tag(size_t i);
uint32_t mock_im6_diag_a(size_t i);
uint32_t mock_im6_diag_b(size_t i);
uint32_t mock_im6_diag_c(size_t i);
uint64_t mock_im6_diag_at_ms(size_t i);
size_t mock_im6_diag_dropped(void);
size_t mock_im6_wdg_count(void);
int    mock_im6_fault_at_call(int n);                   /* the n-th I2C call (0-based) times out; -1 off */

/* observers */
const mock_im6_call_t *mock_im6_calls(size_t *n);
size_t mock_im6_reads_of(uint8_t reg);
size_t mock_im6_trigger_count(void);
size_t mock_im6_reinit_count(void);
size_t mock_im6_calls_outside_scope(void);
int    mock_im6_scope_open(void);
size_t mock_im6_scope_enters(void);
size_t mock_im6_scope_exits(void);
int    mock_im6_first_ready_call(void);                 /* index into calls, or -1 */

#endif
