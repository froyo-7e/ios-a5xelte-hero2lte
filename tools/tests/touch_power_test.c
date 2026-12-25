/* Host-side test of herolte_apm_touch_power() (xnu patch 0417) against a mock PMIC.
 * Build: extract the function (the lines from "bool herolte_apm_touch_power(bool on);" up to
 * its closing brace in herolte_touch.c) into touch_fn.c next to this file, then
 * cc -Wall -Wextra touch_power_test.c -o t && ./t */
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#define S2MPS16_L32CTRL 0x5c
#define S2MPS16_L33CTRL 0x5d
#define S2MPS16_ENABLE 0xc0
static bool apm_ready = true;
static uint8_t reg[256]; static int log_n; static uint8_t log_r[16], log_v[16];
static bool apm_pmic_read(uint8_t r, uint8_t *v){ *v = reg[r]; return true; }
static bool apm_pmic_write(uint8_t r, uint8_t v){ reg[r]=v; log_r[log_n]=r; log_v[log_n++]=v; return true; }
static void delay(int u){ (void)u; }
#include "touch_fn.c"
static int fails;
#define CHECK(c) do{ if(!(c)){ printf("FAIL %d: %s\n", __LINE__, #c); fails++; } }while(0)
int main(void){
  reg[0x5c]=0xc0|0x12; reg[0x5d]=0xc0|0x2a;          /* both on, with voltage bits */
  CHECK(herolte_apm_touch_power(false));
  CHECK(log_n==2 && log_r[0]==0x5d && log_r[1]==0x5c);  /* L33 first, then L32 */
  CHECK(reg[0x5c]==0x12 && reg[0x5d]==0x2a);            /* voltage bits untouched, enable cleared */
  log_n=0;
  CHECK(herolte_apm_touch_power(false) && log_n==0);    /* already off: no writes */
  CHECK(herolte_apm_touch_power(true));
  CHECK(log_n==2 && log_r[0]==0x5c && log_r[1]==0x5d);  /* L32 first, then L33 */
  CHECK(reg[0x5c]==(0xc0|0x12) && reg[0x5d]==(0xc0|0x2a));
  apm_ready=false; log_n=0;
  CHECK(!herolte_apm_touch_power(true) && log_n==0);    /* APM not ready: refuse, write nothing */
  printf(fails?"%d FAILED\n":"ALL PASSED\n", fails); return fails!=0;
}
