# Bluetooth (BCM4359 combo chip): real hardware, confirmed 2026-12-22

Status: **research only, no code written yet.** Nothing in this doc has been
tested against a phone. There is currently **zero** Bluetooth code anywhere
in this port (grepped the whole repo — only unrelated string matches in
`gpu/hakios-audio/audio_plugin.c` and a test tool comment). Written after
self-assigning "whatever's next and useful" while the 4 handed-off briefs
(Metal scaffolding, AIR reader, IOSurface selector 6, SPI1 clock-gate) are
still being connected. Confirmed against the real Samsung GPL kernel source
for this exact SoC/board, not guessed, same methodology as
`sensors-ssp-findings.md`.

## What's confirmed

Source: `github.com/8890q/android_kernel_samsung_universal8890`, board
`exynos8890-hero2lte_eur_open_01.dts` (includes
`exynos8890-herolte_common.dtsi`, which both herolte and hero2lte share —
same confirmation approach as the sensor-hub doc), `drivers/bluetooth/
bcm4359.c`, `arch/arm64/configs/exynos8890-hero2lte_defconfig`.

- **Chip:** Broadcom BCM4359 — the same combo Wi-Fi+BT+NFC-capable chip
  already partially working for Wi-Fi in this port
  (`bsd/dev/herolte_wifi.c`, confirmed `BCM43596 C0` in
  `HEROLTE_PROGRESS.md`). Bluetooth is a **separate logical interface on
  the same die**, not sharing a register block with the Wi-Fi SDIO/PCIe
  path — it talks over its own UART.
- **Driver model confirmed from `defconfig`:** `CONFIG_BT_BCM4359=y` is a
  vendor platform driver, not the generic Linux `CONFIG_BT_HCIUART` /
  `CONFIG_BT_HCIBTSDIO` (both explicitly unset). It only does power
  sequencing and low-power-mode GPIO choreography
  (`drivers/bluetooth/bcm4359.c`, 406 lines, read in full) — the actual
  HCI transport is plain **Linux line-discipline UART** underneath
  (`serial_s3c.h`, `s3c2410_serial_wake_peer[]`), carrying standard
  **Bluetooth HCI H4 UART framing** — this is the single most-documented
  wireless transport protocol in existence (Bluetooth Core Spec Vol 4,
  Part A; used by nearly every Android phone's BT chip). This is a real
  advantage over both the GPU (which needed a guessed/confirmed register
  spec) and the accelerometer (closed-source RPC): the wire protocol here
  is a public standard, not something to reverse-engineer.
- **Device tree node** (`exynos8890-herolte_common.dtsi:3026-3034`,
  included by hero2lte's own board file — checked directly, not assumed):
  ```
  compatible = "broadcom,bcm4359";
  gpios = <&gpj1 7 0   /* BT_EN */
           &gpi2 3 0   /* BT_WAKE */
           &gpa2 3 0xF /* BT_HOST_WAKE, active both edges */>;
  ```
  Matches the GPIO pin names already seen in `exynos8890-hero2lte_gpio_03.dtsi`
  (`BT_WAKE` on `gpi2-3`, `BT_EN` on `gpj1-7`) — cross-confirmed from two
  independent DTS files, not just one.
- **UART bus:** `serial_1: uart@14C20000` (`exynos8890.dtsi:654-663`),
  standard Samsung `exynos-uart` IP — the *same* controller family used by
  many public Exynos kernels (`drivers/tty/serial/samsung.c` upstream),
  not a vendor-exotic block like the SSP/SPI1 path. Register layout for
  this IP is genuinely public (ULCON/UCON/UFCON/UMCON/UTRSTAT/UTXH/URXH/
  UBRDIV, standard S3C/Exynos UART offsets, unlike PWRCAL clock tables).
  Board override (`herolte_common.dtsi:317-319`): `samsung,uart-logging`,
  `status = "okay"`. Two pinctrl states are named `"btdefault"`/`"btsleep"`
  (`exynos8890.dtsi:656-658`) — the sleep state presumably floats/idles
  UART1's RTS line, a standard Broadcom-BT low-power trick (RTS deasserted
  tells the chip the AP is asleep) corroborated by `bcm4359.c`'s own
  `host_wake_isr()`/`bcm_bt_lpm_exit_lpm_locked()` hrtimer-based LPM logic.
  Clocks: `gate_pclk1` = clock ID 258, `gate_uart1`/`sclk_uart1` = clock ID
  263 (`exynos8890.dtsi:656`).
- **Power/wake GPIO sequence, fully readable from `bcm4359.c`:**
  `BT_EN` high + 100 ms settle to power the chip on; `BT_WAKE` (AP→chip,
  "I have data") driven by the driver's LPM state machine (asserted before
  sending HCI data, auto-deasserted via a 1-second one-shot `hrtimer` after
  the UART goes idle); `BT_HOST_WAKE` (chip→AP, "I have data for you") is
  an edge-triggered GPIO IRQ (initially rising, then flipped to the
  opposite edge after each trigger — a toggle-detect pattern) that takes a
  wakelock for 1 second. None of this needs any undocumented register —
  it's GPIO + a UART line's flow-control pin, same style as the touch
  controller bring-up already done in this port.

## What's not confirmed — the actual blocker right now

Same shape of problem as SPI1, but on UART1 instead: clock IDs 258
("pclk1") and 263 ("sclk_uart1") are resolved through Samsung's internal
PWRCAL clock-management layer, which — same as before — is **not present**
in this public kernel tree (only the generic, unused `clk-exynos8890.c`
stub exists). Until the real CMU register/bit is known, UART1 can't be
clocked on, so no byte moves on this bus either.

This is very likely the **same CMU block** that gates SPI1 (both are
peripheral-bus clocks off the same CMU_PERIC-style domain on this SoC
family), so whoever resolves the SPI1 clock-gate register for Brief 4
should check whether the same CMU register also has UART1's bit — worth
flagging explicitly to that brief if/when it's connected, since it could
solve two blockers with one finding.

Two things *not* blocked, unlike the accelerometer:

- The HCI wire protocol itself (H4 framing, command/event/ACL packet
  types) is a complete, stable public spec — no closed-source RPC problem
  like the BCM4773's `lhd` daemon. Once bytes can move on UART1, the
  framing to implement is fully documented.
- The GPIO power/wake sequencing is fully readable from `bcm4359.c` above,
  with no PWRCAL-style gap — GPIO direction/value registers are already
  written directly by this port's existing drivers (e.g. the touch
  controller), so the same pattern applies here once GPIO numbers are
  mapped to this port's own GPIO bank addressing.

A separate, so-far-unchecked open question: BCM4359's Bluetooth firmware
needs a vendor "patchram" (`.hcd`) file loaded over UART at init (standard
for all Broadcom BT chips). `HEROLTE_PROGRESS.md` already mentions a
VENDOR firmware drop zone used for the Wi-Fi `brcmfmac` blob — worth
checking whether a BT `.hcd` file is sitting in the same drop zone already,
before assuming one needs to be sourced separately. Not checked this
session.

## Scope assessment

Comparable in size to the accelerometer work, but with one fewer genuine
unknown (no closed-source wire-protocol gap) and one shared unknown (the
clock-gate register, possibly solvable together with SPI1). In order:

1. UART1 clock-gate bring-up — blocked on the same PWRCAL gap as SPI1;
   check whether Brief 4's research (if it lands on a real CMU register
   for SPI1) also covers UART1's bits on the same block.
2. GPIO power/LPM sequencing (`BT_EN`/`BT_WAKE`/`BT_HOST_WAKE`) — not
   blocked, same GPIO-write pattern as existing drivers in this port.
3. A BSD UART driver speaking H4 framing (standard, public spec) + the
   interface iOS's `bluetoothd`/`BlueTool` expect underneath.
   **The real target shape is now confirmed, from public iOS jailbreak/
   device-node documentation (theiphonewiki.com/wiki/Device_Nodes,
   theapplewiki.com/wiki/Bluetooth, and a 2009 BTstack mailing-list post
   confirming the same from the userland side) — not guessed:** real
   iPhones do NOT expose Bluetooth through a custom IOKit
   `IOBluetoothHCIController`-style matching service that userland talks
   to via some bespoke API. Userland (`BlueTool`, `BTServer`/`bluetoothd`)
   just opens a **plain BSD tty device node**, `/dev/tty.bluetooth` (and
   `/dev/cu.bluetooth` for the non-blocking-open variant, the usual
   `tty.*`/`cu.*` pairing every BSD serial device has) — same device-node
   style already confirmed for `tty.debug`/`tty.iap` on real hardware.
   `BlueTool` configures it via a script
   (`/etc/bluetool/iPhone1,1.init.script` historically) and from there
   it's termios + raw read/write of H4 bytes, same as any other serial
   port — all HCI framing/parsing is almost certainly done entirely in
   `bluetoothd` userland, not by anything in the kernel.
   This matters a lot for scope: it means **no custom IOKit transport
   service needs reverse-engineering at all** — the kernel-side job is
   "register a tty device node backed by UART1's byte stream," which is a
   much smaller and more standard piece of work than the Wi-Fi bring-up's
   custom `SweetWLAN.cpp`/`IONetworkStack` substitute needed (there is no
   IOKit-level `wifid`-style `_LimitLoadToDeviceTree` matching to solve
   here — `bluetoothd` just needs the tty node to exist and be openable).
   It also means the H4 framer below may turn out to be unnecessary on
   the kernel side (if `bluetoothd` does all its own framing on the raw
   byte stream, as the real BTstack/BTdaemon precedent above suggests) —
   worth keeping, since it's free/harmless and useful for kernel-side
   diagnostics regardless, but don't assume it's load-bearing for the
   real transport until that's actually checked against how `bluetoothd`
   opens and reads the node on this iOS version.
   **The H4 framing half is done**, patch `0416-herolte-bt-hci-framer.patch`:
   `bsd/dev/herolte_bt_hci.c`, a standalone, hardware-independent
   byte-stream state machine (`herolte_bt_hci_framer_feed()`) that frames
   COMMAND/ACL/SCO/EVENT H4 packets per the Core Spec header shapes. It
   does not touch UART1 or any register — it has no byte source to read
   from yet (blocked on the clock gate above) and is not linked into any
   init path, so it's safe to land now and wire up once a byte source
   exists. Brace-balanced, round-trip patch-verified; not boot-tested
   (nothing calls it yet, so there's nothing to boot-test).
   **Host-tested 2026-12-25** with a real compiler (`-Wall -Wextra`,
   ASan/UBSan): `tools/tests/bt_hci_framer_test.sh` extracts the file from
   the patch itself and checks all four packet types, a 300-byte ACL,
   zero-length packets, back-to-back packets with leading noise, and an
   oversize length (dropped, framer recovers). All pass.
4. Locating or confirming the BCM4359 `.hcd` patchram firmware — check the
   existing Wi-Fi firmware drop zone first.

Next concrete step: once SPI1's clock-gate research (Brief 4) comes back,
check its CMU register against UART1's clock IDs (258/263) before treating
UART1 as a separate clock-gate research task.

**Higher-priority next step, found while writing this doc:** `HEROLTE_PROGRESS.md`
records that the haptics PWM clock-gate bits (`CMU_PERIC0 +0x800 bit 8,
+0x844 bit 0`) were found not from the public kernel source but from the
phone's own **live device tree** (`/proc/device-tree` via TWRP, kept locally
at `priv\dt-twrp`, outside git per `AGENTS.md`). That dump is not in this
sandbox, so I can't check it myself, but if it also exposes the real SPI1
and UART1 clock nodes (likely, since they're probably resolved by the
phone's own S-Boot/kernel before Android even starts), that would resolve
**both** the SPI1 (sensors) and UART1 (Bluetooth) clock-gate blockers
directly from something the user already has on disk — no web search, no
guessing, no Brief 4 needed. Worth checking `priv\dt-twrp` for
`spi@14d30000`/`uart@14C20000` clock properties before spending more
research effort elsewhere.
