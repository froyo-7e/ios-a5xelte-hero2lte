# GPU / Display Rewrite Roadmap (hero2lte, iOS 16.7.16)

This document collects the remaining work on the Mali-T880 → DECON/VGR0 path.
It replaces the scattered local notes: everything here is in this repository.

## Hardware baseline

- **CPU:** 4× Exynos M1 (Mongoose) + 4× Cortex-A53 (ARMv8.0, no LSE, not
  I/O-coherent with GPU/DECON/UFS).
- **GPU:** Mali-T880 MP12, Midgard, 12 cores, 16×16 tiles, OpenGL ES 3.2.
  No native Metal.
- **Display:** DECON-F with hardware VGR0 scaler (750×1334 → 1440×2560),
  IDMA, s6e3hf4 panel.
- **Storage:** UFS 2.0 at 0x155A0000, 4 KiB sectors, up to 32 tags.
- **PMIC:** S2MPS16 on HSI2C15 (0x10550000).

## Current status and known problem

The phone boots to a usable Home screen with GPU, Wi-Fi, sound, touch and
physical keys. One cosmetic defect remains: flashing/rectangular "analog TV"
noise in the status-bar band, triggered when that band is repainted (Wi-Fi
spinner, Safari page load, scrolling, Home page 3+), at the lock screen and
before the Apple logo. The first two Home pages stay clean.

Evidence collected so far (all negative, so the work below starts from facts):

- CPU sampling of the IOSurfaces shows they contain data (seed stays 1).
- Clearing the D-cache on every bind (`shared_picture_fresh`) does not help.
- Forcing the CoreAnimation blur functions red colours the translucent
  backgrounds (dock, search, Safari bottom bar), not the noise.
- `glfetch=0`, `glzero_empty=1`, `herogpu_flush=0`, `glwait=0`,
  `herofb2=0`, zeroing FB2, `glskipblur=2` and iOS 18 were all tested.
- Android and LineageOS on the same panel are clean: the defect is in our
  software, not the hardware.

Gate before Level 1: a one-shot kernel snapshot of the 750×1334 source buffer
(`herosnap=N`, XNU patch `0388`) tells whether the noise is already in the
Mali-written frame or appears later in DECON/VGR0.

## Level 1 — GPU → Display (1–3 weeks)

### 1. Job batching and a kernel fence instead of `glFinish()`

`frame_end()` in `gpu/hakios-gl/src/eagl.c` currently calls `glFinish()`,
blocking the CPU ~4 ms/frame, and an animation produces ~1600 synchronous
submit ioctls/s (~0.5 ms each including syscall, lock and cache flush).

Midgard has three job slots (JS0 fragment, JS1 vertex/tiler, JS2 compute) with
HEAD/HEAD_NEXT/COMMAND_NEXT registers and a `next_job` pointer in each job
descriptor. Rewrite `herolte_gpu.c` to accept a batch of descriptors per frame
(in the style of `panfrost_ioctl_submit`), chain JS1 → JS0 inside the kernel,
and return a `fence_seqno`. Then:

1. Have `SweetFramebuffer.cpp` wait for that fence before the display flip
   (`PINGPONG_UPDATE` / VGR0 base address update).
2. **Only then** publish `HakiosWaitsForGPU = true` on the IOMobileFramebuffer
   registry entry: `display_waits()` in `eagl.c` then returns true and
   `wait_for_frames` goes to 0 without any boot argument.
3. Use `SHADER_PRESENT_LO = 0xff0f` only with a 5–10 ms power-off hysteresis;
   otherwise power-cycling 12 cores hundreds of times per second costs more
   than it saves on small UI quads.

Expected: ~4 ms/frame back to the CPU, one or two submits per frame.

### 2. Zero-copy swapchain on VGR0

`target_to_surface()` copies the whole 750×1334 frame (~4 MB, up to 240 MB/s,
1–16 ms spikes) into the display surface before VGR0 reads it again.

Allocate 2–3 physical buffers of ~4 MiB each (750×1334×4) and expose them to
`eagl.c` as the direct backing of backboardd's renderbuffers via SyncBO /
IOSurface. `frame_end()` then sends only fence + slot index to `SwapEnd`.

Partial damage is mandatory: CoreAnimation does not repaint every region each
frame (the `glsbcbar=1` black hole proved it). Either expose
`EGL_EXT_buffer_age`, force full-frame drawing (only ~1 M pixels on 12 cores
with VGR0), or blit the non-damaged tiles from buffer k-1 into k.

With VGR0 doing the scaling, 900×1600 or 1080×1920 sources become affordable.

### 3. Clean IOSurface transport

Today the seed is almost always 1, `WrapClientImage` (selector 6) is refused,
and `surface_changed()` samples one eighth of the rows per frame and skips
surfaces with planes > 0.

- ~~In `IOSurfaceUnlock` (trap 3) increment the seed...~~ **Already done,
  found 2026-12-19 while checking this section's own claims against the
  code**: `trapUnlock()` already calls `sweet_surface_seed_out(s, seedOut,
  !((uintptr_t)options & kIOSurfaceLockReadOnly))` — this doc just hadn't
  been updated to say so.
- **Correction 2026-12-25 (read the code again):** there is no working
  selector 7 to model selector 6 on — `case 6` and `case 7` in
  `SweetSurface.cpp` share one body and are *both* refused
  (`kIOReturnUnsupported`), by design, so the library returns NULL and
  CoreAnimation takes its copying path. Wrapping the client's own memory
  already works, just through a different door: `create()` honours the
  `IOSurfaceAddress` property (page-aligned only) with
  `IOMemoryDescriptor::withAddressRange(... fTask)` + `prepare()`, so the
  surface *is* the client's pages. What 6/7 would add is the
  lock-result-shaped reply that becomes an `IOSurfaceClient`, whose exact
  field layout (it faulted at `NULL+0x30` in `IOSurfaceGetBulkAttachments`)
  is not documented anywhere here, so implementing it would be guessing,
  and nothing observed is broken by the refusal. Left refused. A future
  attempt needs the real `IOSurfaceClient` layout from a disassembly of
  IOSurface.framework first.
- (original note, superseded) Implement selector 6 in `SweetSurface.cpp` on the model of selector 7:
  **still refused, confirmed still accurate.** The code's own comment
  explains why: an earlier attempt returned a client with null pointers and
  `IOSurfaceGetBulkAttachments` faulted on it. Needs a real implementation,
  not a retry of the same shape.
- ~~always populate `planes[0]`...~~ **Done 2026-12-19**, patch
  `0415-sweetsurface-plane0.patch`: `sweet_surface_fill_result()` only
  filled per-plane entries when `planeCount > 0`; an ordinary single-plane
  RGBA surface (everything backboardd draws) left `planes[0]` all zero,
  which `-texImageIOSurface:` reads unconditionally. Now synthesizes
  `planes[0]` from the surface's own top-level geometry when
  `planeCount == 0`. Purely additive, not boot-tested.
- ~~Replace blind cache flushes with dirty-range maintenance...~~ **Investigated
  2026-12-20, closed as not a kernel bug.** Found two `dc cvac` sites:
  `AppleCLCD::gpuPresent()` in `SweetFramebuffer.cpp` and `hg_gpu_copy_test()`
  (a `herogpu=7` debug tool, always full-screen by design — correct as-is)
  in `herolte_gpu.c`. `gpuPresent()`'s flush loop already walks only
  `[sx,sy)..(sx+w,sy+h)` from the swap record's own rect — it is not
  hardcoded to the whole surface. But the GPU-present path is only taken
  when `w == fLogicalW && h == fLogicalH` (`SweetFramebuffer.cpp:1013-1014`),
  so in practice it is *always* called with the full panel rect; tracing the
  rect back (`SweetFramebuffer.cpp:~930-943`) confirms `sx/sy/dx/dy/w/h` are
  the real per-frame swap record from userland (backboardd/CoreAnimation),
  not a kernel-side shortcut — the kernel is honestly flushing exactly the
  rect it was told is dirty. A smaller flush would require true damage-rect
  tracking in CoreAnimation's render server (backboardd) so it stops sending
  full-panel rects for partial UI updates, which is a userland compositor
  change, not a kernel cache-maintenance bug, and out of scope for an
  isolated, hardware-untested kernel patch. No code changed for this item.

## Level 2 — Exynos 8890 subsystems (3–8 weeks)

### 4. Heterogeneous scheduler, DVFS and TMU

- Model two clusters in `osfmk/kern/sched_*.c`: P = CPU 4..7 (Mongoose),
  E = CPU 0..3 (Cortex-A53).
- Keep backboardd, SpringBoard, mediaserverd (real-time audio), the UIKit /
  WebContent main thread and the touch thread on Mongoose; confine
  mobileassetd, installd, indexing and downloads to A53.
- Touch boost: raise the Mongoose frequency floor for 100–150 ms on the
  sec_ts/GPA1-0 interrupt.
- DVFS beyond vdd_mngs (BUCK2) and vdd_g3d (BUCK6): also govern MIF (LPDDR4 up
  to 1794 MHz, BUCK1/CMU_MIF) and INT (BUCK4/CMU_CCORE), because Mali and
  DECON both depend on memory bandwidth. Single lock on HSI2C15: raise voltage
  then `udelay(50-100 µs)` then PLL; on the way down reverse the order.
- TMU sensors for MNGS/APOLLO/G3D from the DTB, polled every 250 ms, with
  progressive step-down above 75–85 °C instead of abrupt throttling.

### 5. UFS 2.0 multi-queue

Use the 32 UTRD slots of UTRLDBR, interrupt-driven completion (IS.UTRCS on the
GIC) and a bitmask of in-flight tags so IOBlockStorageDriver can issue up to
32 concurrent requests. Build the PRDT directly from the physical pages of the
IOMemoryDescriptor (4 KiB sectors are already page-aligned): no bounce buffer.
This targets app launch, dyld_shared_cache reads and VM compressor paging.

### 6. Real display sleep

Stop SwapEnd/VGR0/GPU, send DCS `0x28` (display off) then `0x10` (sleep in)
with ~120 ms wait, put DSI into ULPS, clock-gate DECON/DSIM/G3D, switch off
LDO32/LDO33 (sec_ts), BUCK6 and S2MPB02 LDO16, then WFI/power-collapse the
clusters, waking on GPA0-5 (Home) / GPA2-4 (Power). Wake reverses the sequence:
`0x11` SLPOUT, re-init sec_ts, `0x29` display on, SwapEnd.

**Update 2026-12-22/23: scoped down and partially implemented.** Looked at
what's genuinely safe to do without guessing a register this port has
never confirmed, versus what's new, first-of-its-kind territory:

- The panel DCS commands (`0x28`/`0x10`/`0x29`/`0x11`), DSI ULPS, and
  clock-gating DECON/DSIM/G3D are **not implemented** — this kernel has
  never once sent a command to the panel (S-Boot does all panel init
  before XNU boots; everywhere this port touches DECON/DSIM today is a
  read, for diagnostics). Writing a first-of-its-kind DSI command
  transmission on a guess risks a stuck/unresponsive panel, not just a
  clean hang — worse than this project's usual "hangs safely, reboot
  fixes it" risk profile. Not attempted; needs either a confirmed DSIM
  command-FIFO reference or a real boot to iterate against.
- `BUCK6` (vdd_g3d) on/off and `S2MPB02 LDO16` are also **not
  implemented** — only `0x26` (BUCK6's voltage-output register) is
  confirmed in this codebase (`herolte_gpu.c`'s own comment calls it
  `PMIC_G3D_OUT`); the separate on/off `CTRL` register Samsung's S2MPS16
  normally keeps next to it has never been read or written here, so
  guessing its address is the same category of risk this project already
  declines elsewhere (SPI1/UART1 clock-gate, BCM4773 wire RPC).
  Decided not to guess it.
- **Implemented, patch `0417-herolte-touch-sleep.patch`:** LDO32/LDO33
  (tsp_io/tsp_avdd, the touch IC's own supplies) now power down a few
  seconds after the screen goes off and back up the instant it doesn't,
  via `herolte_apm_touch_power()` in `herolte_touch.c` — reusing the
  exact register addresses and ENABLE bit (`0xc0`) `apm_touch_power_on()`
  already proves safe on this hardware, just toggled off instead of only
  ever on. Wired into `herolte_gpu.c`'s existing `hg_power_thread`,
  edge-triggered on the same `screen_off` flag the GPU DVFS throttle
  already uses. Gated behind `herotouchsleep` (default 0, off) — this is
  new, additive power-saving, not a dependency of anything else, so
  there's no reason to risk it before a real boot confirms it.
  Not boot-tested.

Net: this item is now "the genuinely safe slice landed; the rest stays
blocked on confirmed registers, same as the sensor/Bluetooth clock-gate
items" rather than fully open.

### 7. Recover physical RAM and tune the VM compressor

Audit `/reserved-memory` in the live DTB: return unused carveouts (CP shared
memory if the modem is off, camera ISP, secure media heaps) while never
touching el3_mon/TZ, 0xE2A00000 (S-Boot framebuffer), 0x91000000 (FB2/VGR0)
or ramoops. Target ~3.6–3.7 GiB usable instead of ~3.3 GiB. Tune WKdm/LZ4
thresholds so WebContent/SpringBoard large allocations do not stall
`vm_pageout`.

## Level 3 — Native Metal (2–4+ months)

Replace the legacy GLES bridge entirely: implement an MTLDevice /
MTLCommandQueue / MTLCommandBuffer / MTLRenderCommandEncoder /
MTLComputeCommandEncoder / MTLBuffer / MTLTexture shim backed by zero-copy
IOSurfaces/SyncBO, plus the QuartzCore SPIs (`[[color(0)]]`, presentDrawable:
into the VGR0 swapchain).

Compile Apple AIR (LLVM bitcode with `air.*` intrinsics) into Mesa NIR, then
use the existing `midgard_compile_shader_nir()` in
`mesa/src/panfrost/midgard/`. Midgard differs from Bifrost (VLIW vec4, rigid
sampler/UBO slots, no true bindless), so Metal 2 argument buffers need a
flattening pass in NIR. Framebuffer fetch maps to `LD_TILE` /
`nir_intrinsic_load_output`, which structurally removes the GLES
`gl_LastFragData` workarounds and opens the way to iOS 26 where the GLES path
no longer exists.

Start with a single CAMetalLayer triangle, then move QuartzCore to native Metal.

## Failed experiment: single-texture frame preservation (glpreserve)

A full-frame redraw was attempted by keeping one texture with the previous
frame and blitting it into the target at the start of every frame, so every
pixel would be written even where CoreAnimation does partial updates.
Result: **much worse** — most of the UI missing, flickering, chunks of screen
appearing and disappearing. Reason: the display uses **two rotating 750×1334
targets** (framebuffer 6 / texture 8 and framebuffer 7 / texture 11), while the
kept texture is single. At `frame_end` it saved buffer A, at `frame_begin` it
blitted that content into buffer B (and vice versa), so each buffer received
the *other* buffer's stale frame. The log confirmed increased texture/FBO churn
(`empty 0x1908` 122 vs 77, many more `glBindFramebuffer`) with no crash.

Lesson: preservation must be **per-buffer**, or the swapchain must render
genuinely full frames. Recycling one stale frame cannot fix a stale-content
bug — it propagates it. The code has been removed.

## Level 1.1 — implementation plan (kernel fence first)

Measured baseline (`boot-0382.txt`): ~1410 submits/s,
`GPU 2719 ms / submit calls 3209 ms` over 5 s, `glFinish()` ~4 ms/frame in
`eagl.c:frame_end()`. Mesa already has a userland async queue
(`HERO_ASYNC=1` in `gpu/mesa/herodrm.c:412-500`), so the caller no longer
blocks on each submit — but `glFinish()` still blocks the frame thread.

Order chosen to keep the boot stable:

1. **Kernel fence primitive (isolated, no behaviour change).**
   - `xnu/bsd/dev/herolte_gpu.c`: add `static uint64_t hg_seq;` incremented
     after every successful `hg_run()` in `herolte_gpu_submit()`; export
     `uint64_t herolte_gpu_fence(void)`.
   - `xnu/iokit/Kernel/arm/HeroGPU.cpp`: new selectors
     `kHeroGPUFence = 8` (returns the current seq) and
     `kHeroGPUWaitFence = 9` (input seq, waits under `hg_mtx` with a
     `pthread_cond`/`wait_result` until `hg_seq >= seq`; bounded, asleep).
   - `gpu/mesa/herodrm.c`: two thin wrappers around the new selectors;
     no caller yet.
   - Test: `hero_mtl_test`-style userland client reads the fence before and
     after a submit, checks it advances by one; `glframes=1` frame counters
     unchanged.

2. **Wire the fence into the display path.**
   - `gpu/hakios-gl/src/eagl.c:frame_end()`: when
     `HakiosWaitsForGPU` is published, skip `glFinish()` and hand the fence
     seq to `SwapEnd` instead.
   - `xnu/iokit/Kernel/arm/SweetFramebuffer.cpp`: before
     `PINGPONG_UPDATE` / VGR0 base-address change, wait for that seq.
   - Publish `HakiosWaitsForGPU = true` only after step 2 is working —
     otherwise DECON would read half-rendered frames (Gemini's ordering rule).
   - Measure: median frame time from `tools/compare_frame_times.py` must drop
     from ~10 ms without losing frames or breaking touch/Wi-Fi.

   **Status found 2026-12-16, not yet fixed on a phone: this ordering rule was
   violated.** Patch 0391 already publishes `HakiosWaitsForGPU = true`
   unconditionally, but `SweetFramebuffer.cpp`'s present path has no call to
   `herolte_gpu_wait_fence()` (selector 9) anywhere — the kernel side of this
   step was never written. `eagl.c`'s side is correct and deliberate: with
   `HakiosWaitsForGPU` set it uses `glFenceSync` + a zero-timeout
   `glClientWaitSync` specifically to flush Mesa's batched commands to the
   kernel *without* waiting for the GPU (comment: "the GPU is not waited
   for"), trusting the display driver to wait before it flips. That trust is
   currently misplaced. It is a **dormant** bug, not an active one: the
   default submit path (`herolte_gpu_submit()`) blocks in-kernel until the
   job finishes before returning, and Mesa's async queue (`HERO_ASYNC=1` in
   `gpu/mesa/herodrm.c`) defaults off, so every submit today is complete by
   the time `frame_end()` returns regardless. The gap only opens if
   `HERO_ASYNC=1` is ever turned on (or any other change makes submission
   genuinely asynchronous): then nothing stops DECON/VGR0 from flipping to a
   buffer the GPU hasn't finished writing. Do not enable `HERO_ASYNC` or any
   other asynchronous submission path until `SweetFramebuffer.cpp`'s present
   path actually calls `herolte_gpu_wait_fence()` on the seq recorded for the
   surface being flipped — this needs new per-surface fence bookkeeping
   (frame_end() must hand the kernel the seq that corresponds to the surface
   it just flushed) plus the present-path wait itself, both register/timing
   -sensitive and both needing a real phone boot to verify before they can be
   trusted, per this doc's own rule above.

   **Update 2026-12-18, still not phone-tested: the gap above is now closed in
   code, gated off by default.** Patch `0413-herogpu-display-fence-wait.patch`
   adds `herolte_gpu_mark_display_fence()` (kernel, records which seq a
   soon-to-be-presented frame depends on) and wires `herolte_gpu_present_draw()`
   to call the already-existing `herolte_gpu_wait_fence()` before its locked
   section — but only when boot-arg `herogpu_waitflip=1` is passed; default is
   0, so today's flip timing is unchanged until that's deliberately tried.
   `herodrm.c` got the fence-selector wrappers this doc's step 1 claimed
   already existed (`herodrm_gpu_fence()`, `herodrm_mark_display_fence()` —
   grep had confirmed neither was ever written), and `eagl.c`'s `frame_end()`
   now calls `herodrm_mark_display_fence(herodrm_gpu_fence())` right after its
   existing zero-timeout flush, every frame, unconditionally (cheap: just a
   counter store). **Still needed before `HERO_ASYNC=1` or real job batching
   are safe to try:** a phone boot with `herogpu_waitflip=1` to confirm the
   wait doesn't regress frame pacing or hang on the 200 ms bound, since the
   lock-ordering here (wait_fence must run *before* `present_draw()` takes
   `hg_mtx`, never inside it) was fixed by inspection, not by testing on
   hardware.

3. **Job batching.**

   **Update 2026-12-18: this step's own mechanism (above) was wrong, and the
   real one is now confirmed, not guessed.** `JSn_HEAD_NEXT`/descriptor
   `next_job` chains jobs *within one job slot only* (confirmed from Mesa's
   own job-chain code, `src/panfrost/lib/pan_jc.h`, and its genxml register
   spec, `src/panfrost/lib/genxml/v5.xml`'s `Job Header` struct — both pulled
   from `github.com/mmind/mesa`, branch `24.3`, a known-good upstream mirror,
   not guessed). It cannot bridge JS1 (tiler) to JS0 (fragment): those are
   two separate hardware queues with their own HEAD/HEAD_NEXT registers, so
   a `next_job` pointer written into JS1's chain is never looked at by JS0.

   The real mechanism — and it's one this driver already partially uses —
   is Mali's **global dependency scoreboard**: every job header carries a
   16-bit `Index` (its own ID) and two 16-bit `Dependency` fields (other
   jobs' IDs it must wait for), and these are tracked by the job manager
   *across all three slots*, not per-slot. So the real fix for
   `hgp_draw_locked()`'s present path (`bsd/dev/herolte_gpu.c`, currently two
   sequential `hg_run()` calls with a full CPU wait between them) is: give
   the tiler job (JS1) a nonzero `Index`, set the fragment job's (JS0)
   `Dependency 1` to that same value, then kick both slots' `START` without
   waiting between them, and only then wait for both. Confirmed exact byte
   layout of the 32-byte Job Header (cross-checked against this file's own
   existing `hg_job_write_value()`, which already encodes `Is64b`/`Type` at
   byte 16 and `Index` at byte 18 exactly matching the real spec — good
   independent confirmation the two agree):
   - `+0x00` Exception Status (32-bit, `u32`)
   - `+0x04` First Incomplete Task (32-bit)
   - `+0x08` Fault Pointer (64-bit address)
   - `+0x10` bit0 Is64b(default 1), bits1-7 Type (Write Value=2, Cache
     Flush=3, Compute=4, Vertex=5, Tiler=7, Fragment=9), bit8 Barrier,
     bit9 Invalidate Cache, bit11 Suppress Prefetch, bit12 Enable Texture
     Mapper, bit14/15 Relax Dependency 1/2, bits16-31 Index (16-bit)
   - `+0x14` bits0-15 Dependency 1, bits16-31 Dependency 2 (16-bit each)
   - `+0x18` Next (64-bit address; same-slot chaining only, per above)

   **Update 2026-12-19, implemented, not phone-tested: the subtlety above is
   fixed, and this is now real code behind a boot-arg.** Patch
   `0414-herogpu-job-batching.patch` adds `hg_kick()`/`hg_wait_slot()` as
   brand new functions — `hg_run()` itself is untouched, still one combined
   kick-then-wait call, still used exactly as before by its three other
   callers (`hg_job_write_value()`, the "DRAW"/"all cores" paths,
   `herolte_gpu_submit()`). The IRQ-clear race is fixed by scoping:
   `hg_wait_slot()` clears only its own slot's done/error bits
   (`(1u << js) | (1u << (js + 16))`) instead of the whole register, so
   waiting on the tiler job can no longer clobber the fragment job's
   completion bit if it raced ahead. (Host-modelled 2026-12-25 in
   `tools/tests/job_irq_sim.c`: the old full clear loses the fragment bit in the
   both-done race, the scoped clear doesn't; models the register protocol only,
   not the GPU.) `hgp_draw_locked()`'s present path now
   branches on a new boot-arg, `herogpu_batch` (default 0): off, it's the
   exact two `hg_run()` calls this file has always made, byte for byte; on,
   it gives the tiler job a distinct `Index` (2, instead of sharing the
   fragment job's `Index` of 1 as both have had since one-time setup), sets
   the fragment job's `Dependency 1` to that 2, kicks both slots, then waits
   on both. **Still needed:** a phone boot with `herogpu_batch=1` — nothing
   here has been verified on real hardware, and this is squarely the kind
   of change (two job slots genuinely running at once, a scoreboard
   dependency doing the ordering instead of a CPU wait) that needs its own
   boot to trust. Revert by dropping the boot-arg if it hangs or corrupts
   a frame.
   - `gpu/mesa/herodrm.c:submit()` emits one batch per frame instead of one
     call per job; keep the existing single-submit path as fallback.
   - Core affinity `SHADER_PRESENT_LO = 0xff0f` only with 5–10 ms power-off
     hysteresis.
   - Target: from ~1410 submits/s to 60–120 submits/s.

4. **Only then**: zero-copy VGR0 swapchain with dirty-rect preservation
   (Level 1.2) and clean IOSurface seed/wrap (Level 1.3).

Each step is a separate commit and a separate flash. Revert immediately if
frame time gets worse, frames tear, touch dies or Wi-Fi disconnects.

## Execution order

1. Close the `herosnap` gate.
2. Level 1: job batching + kernel fence, then clean IOSurface seed/wrap, then
   zero-copy swapchain.
3. Level 2: UFS multi-queue, scheduler/DVFS/TMU, real display sleep, RAM.
4. Level 3: AIR → NIR → Midgard prototype.

Every step must keep the boot stable, Wi-Fi and touch working, and must be
measured against `tools/herolte-log-pull.py` frame counters before and after.

### Level 3 groundwork: `tools/air/air_inspect.py` (2026-12-25, host-only)

Finds LLVM bitcode inside a `.metallib` by scanning for the bitcode magics
(raw `BC C0 DE` and the `0x0B17C0DE` wrapper), runs `llvm-dis`, and reports the
triple, `air.vertex/fragment/kernel` entry points and every `air.*` intrinsic
used, i.e. the list a NIR frontend has to implement. Tested only on
hand-written AIR-shaped modules in a fake container
(`tools/air/tests/test_air_inspect.sh`). Not yet run on a real Apple-compiled
`.metallib`: the real container header (function name/tag table) is not parsed,
and real AIR metadata may be shaped differently from the hand-written samples.

### Audit of 0416/0417 (2026-12-26, host-only): three bugs, fixed in 0418

- 0417 could never work on hero2lte: it used the APM mailbox, which never
  answers there. 0418 uses the standard HSI2C PMIC path on hero2lte.
- 0417 powered the touch IC back on without `SENSE_ON`, so touch would likely
  have stayed dead after wake. The poll thread is now parked before power-off
  and resumes sensing afterwards.
- 0416 underflowed its byte counter if a finished packet was not followed by
  `reset()`, and the file was not in `bsd/conf/files`, so no build compiled it.

All 0001-0418 patches apply to clean `xnu-8796.141.3` (the only skips are four
of darwin-xnu-build's own patches). No full kernel compile yet (CI runners not
acquiring jobs). Test on herolte and hero2lte separately with
`herotouchsleep=1`: screen off, 10 s, screen on, check touch.

### Audit of 0413 (2026-12-26): `herogpu_waitflip` is effectively a no-op

`herolte_gpu_submit()` runs each job to completion before returning, so any
fence value a client can hold is already complete, and no userland in this repo
calls selector 10. Don't spend phone time testing `herogpu_waitflip=1`; it only
becomes meaningful once submit is asynchronous. 0419 also stops
`herolte_gpu_wait_fence()` sleeping with `hg_mtx` held (a wait for a future
seq stalled the GPU for 200 ms).
