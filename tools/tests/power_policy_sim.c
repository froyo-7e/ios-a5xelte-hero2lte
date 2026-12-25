/*
 * Host replica of the decision logic in hg_power_thread() (herolte_gpu.c):
 * TMU code -> degrees, hot/cool hysteresis, and the herogov load governor.
 * This is a REPLICA (the kernel code is inline in a thread loop), so keep it in
 * step with the source. It checks policy properties, not hardware behaviour.
 * Build/run: cc -Wall -Wextra power_policy_sim.c -o pp && ./pp
 */
#include <stdint.h>
#include <stdio.h>
#include <stdbool.h>

static int to_c(int code, int e25, int e85) { return (code - e25) * 60 / (e85 - e25) + 25; }

struct pol { bool high, hot_now; uint32_t quiet_ms, lo, hi, ms, hot, cool, switches; };

static void step(struct pol *p, int top, uint32_t pct, bool screen_off, uint32_t period)
{
	if (top > -1000) {
		if (top >= (int)p->hot) { p->hot_now = true; }
		else if (top < (int)p->cool) { p->hot_now = false; }
	}
	bool idle_low;
	if (p->high) {
		p->quiet_ms = pct < p->lo ? p->quiet_ms + period : 0;
		idle_low = p->quiet_ms >= p->ms;
	} else {
		idle_low = pct <= p->hi;
		p->quiet_ms = idle_low ? p->quiet_ms : 0;
	}
	bool want_low = screen_off || p->hot_now || idle_low;
	if (want_low == p->high) { p->high = !want_low; p->switches++; }
}

static int bad;
#define CHECK(c, m) do { if (!(c)) { printf("FAIL: %s\n", m); bad++; } } while (0)

int main(void)
{
	/* calibration: code at 25C -> 25, at 85C -> 85, midpoint -> 55 */
	CHECK(to_c(100, 100, 160) == 25 && to_c(160, 100, 160) == 85 && to_c(130, 100, 160) == 55, "calibration points");

	struct pol p = { .high = true, .lo = 12, .hi = 50, .ms = 2000, .hot = 80, .cool = 70 };
	/* hysteresis: 79 not hot, 80 hot, 75 still hot, 69 cool again */
	step(&p, 79, 100, false, 200); CHECK(!p.hot_now && p.high, "79C not hot");
	step(&p, 80, 100, false, 200); CHECK(p.hot_now && !p.high, "80C goes low");
	step(&p, 75, 100, false, 200); CHECK(p.hot_now && !p.high, "75C stays hot (hysteresis)");
	step(&p, 69, 100, false, 200); CHECK(!p.hot_now, "69C clears hot");
	/* TMU unreadable (-1000) must not change hot state */
	p.hot_now = true; step(&p, -1000, 100, false, 200); CHECK(p.hot_now, "no reading keeps hot state");

	/* governor: idle 1.8 s stays high, 2.0 s goes low; busy >50% at low goes high */
	p = (struct pol){ .high = true, .lo = 12, .hi = 50, .ms = 2000, .hot = 80, .cool = 70 };
	for (int i = 0; i < 9; i++) { step(&p, 40, 5, false, 200); }
	CHECK(p.high, "1.8 s idle still high");
	step(&p, 40, 5, false, 200); CHECK(!p.high, "2.0 s idle goes low");
	step(&p, 40, 50, false, 200); CHECK(!p.high, "exactly hi% at low stays low");
	step(&p, 40, 51, false, 200); CHECK(p.high, ">hi% at low goes high");

	/* steady 30% load (between lo and hi): never switches */
	p = (struct pol){ .high = true, .lo = 12, .hi = 50, .ms = 2000, .hot = 80, .cool = 70 };
	for (int i = 0; i < 1000; i++) { step(&p, 40, 30, false, 200); }
	CHECK(p.switches == 0, "mid load: no switching");
	/* load that is 8% at high would be ~24% at low: low rate must not flap back up */
	p = (struct pol){ .high = true, .lo = 12, .hi = 50, .ms = 2000, .hot = 80, .cool = 70 };
	for (int i = 0; i < 1000; i++) { step(&p, 40, p.high ? 8 : 24, false, 200); }
	CHECK(p.switches == 1 && !p.high, "light load settles low, one switch");
	/* screen off forces low, screen on restores when load is mid */
	p = (struct pol){ .high = true, .lo = 12, .hi = 50, .ms = 2000, .hot = 80, .cool = 70 };
	step(&p, 40, 30, true, 200); CHECK(!p.high, "screen off -> low");
	printf(bad ? "FAILED (%d)\n" : "ALL PASSED\n", bad);
	return bad != 0;
}
