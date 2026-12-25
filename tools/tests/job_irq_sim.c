/*
 * Host-side model of the JOB_IRQ_RAWSTAT protocol used by xnu patch 0414
 * (herogpu_batch): kick JS1 (tiler) then JS0 (fragment, Dependency 1 = tiler
 * Index), then wait for each slot's own done/error bit.
 *
 * Models ONLY what the driver code does with the register (set by hardware,
 * cleared by writing 1s to JOB_IRQ_CLEAR, polled by RAWSTAT) -- not the GPU.
 * Shows why hg_wait_slot() must clear only its own slot's bits: the old
 * hg_run() full clear (0xffffffff) loses the other slot's completion if the
 * fragment job finished while the CPU was still waiting for the tiler job.
 *
 * Build/run: cc -Wall -Wextra job_irq_sim.c -o sim && ./sim
 */
#include <stdint.h>
#include <stdio.h>
#include <stdbool.h>

static uint32_t rawstat;
#define DONE(js) (1u << (js))
#define FAIL(js) (1u << ((js) + 16))

/* One wait, as hg_wait_slot() does it: poll own bits, then clear. */
static bool wait_slot(unsigned js, bool scoped_clear)
{
	bool seen = (rawstat & (DONE(js) | FAIL(js))) != 0;   /* poll result */
	bool ok = (rawstat & DONE(js)) && !(rawstat & FAIL(js));
	/* the real loop times out (200 ms) when the bit never shows up */
	if (!seen) {
		return false;
	}
	rawstat &= ~(scoped_clear ? (DONE(js) | FAIL(js)) : 0xffffffffu);
	return ok;
}

int main(void)
{
	int bad = 0;
	/* Every way the two completions can be visible to the first wait. */
	for (int scoped = 0; scoped <= 1; scoped++) {
		/* case A: tiler done only (fragment still running) -> wait(1) ok, then fragment lands */
		rawstat = DONE(1);
		bool a1 = wait_slot(1, scoped);
		rawstat |= DONE(0);                    /* fragment finishes later */
		bool a0 = wait_slot(0, scoped);
		/* case B: BOTH done before the first wait looks (the race) */
		rawstat = DONE(1) | DONE(0);
		bool b1 = wait_slot(1, scoped);
		bool b0 = wait_slot(0, scoped);
		/* case C: stale bit from a previous frame is cleared up front by the caller */
		rawstat = 0;
		printf("%s clear: A=%d%d  B(race)=%d%d\n", scoped ? "scoped (0414)" : "full (old hg_run)",
		    a1, a0, b1, b0);
		if (scoped && !(a1 && a0 && b1 && b0)) { bad++; }
		if (!scoped && b0) { printf("  (unexpected: old design survived the race)\n"); bad++; }
	}
	/* tiler error: its own wait fails, fragment wait still has to be consumed */
	rawstat = FAIL(1) | DONE(0);
	bool e1 = wait_slot(1, true);
	bool e0 = wait_slot(0, true);
	printf("tiler error: tiler ok=%d (expect 0), fragment consumed ok=%d, leftover bits=%#x (expect 0)\n",
	    e1, e0, rawstat);
	if (e1 || rawstat != 0) { bad++; }
	/* bits of the third slot (compute, JS2) must survive both waits */
	rawstat = DONE(1) | DONE(0) | DONE(2);
	wait_slot(1, true); wait_slot(0, true);
	printf("unrelated slot 2 bit kept: %s\n", (rawstat == DONE(2)) ? "yes" : "NO");
	if (rawstat != DONE(2)) { bad++; }
	printf(bad ? "FAILED (%d)\n" : "ALL PASSED\n", bad);
	return bad != 0;
}
