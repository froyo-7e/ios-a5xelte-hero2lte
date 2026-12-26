/* Run through touch_power_test.sh. */
#include <stdint.h>
#include <stdbool.h>
#define S2MPS16_L32CTRL 0x5c
#define S2MPS16_L33CTRL 0x5d
#define S2MPS16_SEL_1V85 0x2e
#define S2MPS16_SEL_3V3 0x3c
#define S2MPS16_ENABLE 0xc0u
void delay(int us);
void ht_msleep(unsigned ms);
bool herolte_std_pmic_read(uint8_t r, uint8_t *v);
bool herolte_std_pmic_write(uint8_t r, uint8_t v);
bool herolte_apm_pmic_read(uint8_t r, uint8_t *v);
bool herolte_apm_pmic_write(uint8_t r, uint8_t v);
#include "touch_fn.c"

#ifndef KERNEL_PART_ONLY
#include <stdio.h>
static uint8_t reg[256], log_r[32];
static int log_n, fail_write_reg = -1, std_used, apm_used;
static bool thread_alive = true, writes_unparked;

void delay(int us) { (void)us; }
void ht_msleep(unsigned ms) { (void)ms; if (thread_alive) { ht_parked = ht_suspend; } }
static bool rd(uint8_t r, uint8_t *v) { *v = reg[r]; return true; }
static bool wr(uint8_t r, uint8_t v)
{
	if (r == fail_write_reg) { return false; }
	if (!(v & S2MPS16_ENABLE) && !ht_parked) { writes_unparked = true; }
	reg[r] = v; log_r[log_n++] = r; return true;
}
bool herolte_std_pmic_read(uint8_t r, uint8_t *v) { std_used++; return rd(r, v); }
bool herolte_std_pmic_write(uint8_t r, uint8_t v) { std_used++; return wr(r, v); }
bool herolte_apm_pmic_read(uint8_t r, uint8_t *v) { apm_used++; return rd(r, v); }
bool herolte_apm_pmic_write(uint8_t r, uint8_t v) { apm_used++; return wr(r, v); }

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %d: %s\n", __LINE__, #c); fails++; } } while (0)

static void fresh(void)
{
	reg[0x5c] = 0xc0 | 0x2e; reg[0x5d] = 0xc0 | 0x3c;
	log_n = 0; fail_write_reg = -1; std_used = apm_used = 0;
	ht_suspend = ht_parked = false; ht_sensing = true; thread_alive = true;
}

int main(void)
{
	for (int std = 0; std <= 1; std++) {
		ht_std_pmic = std;
		fresh();
		CHECK(herolte_touch_power(false));
		CHECK(log_n == 2 && log_r[0] == 0x5d && log_r[1] == 0x5c);   /* L33 first */
		CHECK(reg[0x5c] == 0x2e && reg[0x5d] == 0x3c && ht_suspend);
		log_n = 0;
		CHECK(herolte_touch_power(true));
		CHECK(log_n == 2 && log_r[0] == 0x5c && log_r[1] == 0x5d);   /* L32 first */
		CHECK(reg[0x5c] == 0xee && reg[0x5d] == 0xfc && !ht_suspend);
		CHECK(std ? (std_used && !apm_used) : (apm_used && !std_used));
	}
	fresh(); ht_sensing = false;                       /* thread never started sensing */
	CHECK(!herolte_touch_power(false) && log_n == 0);
	fresh(); thread_alive = false;                     /* thread never parks */
	CHECK(!herolte_touch_power(false) && log_n == 0 && !ht_suspend);
	fresh(); reg[0x5d] = 0xc0 | 0x10;                  /* unexpected L33 voltage */
	CHECK(!herolte_touch_power(false) && reg[0x5c] == 0xee && !ht_suspend);
	fresh(); fail_write_reg = 0x5c;                    /* L32 off fails: L33 restored */
	CHECK(!herolte_touch_power(false) && reg[0x5d] == 0xfc && !ht_suspend);
	fresh(); CHECK(herolte_touch_power(false));
	fail_write_reg = 0x5d;                             /* power-on fails: stays parked */
	CHECK(!herolte_touch_power(true) && ht_suspend);
	fail_write_reg = -1;
	CHECK(herolte_touch_power(true) && !ht_suspend);   /* retry works */
	CHECK(!writes_unparked);                           /* never cut power under I2C */
	printf(fails ? "%d FAILED\n" : "ALL PASSED\n", fails);
	return fails != 0;
}
#endif
