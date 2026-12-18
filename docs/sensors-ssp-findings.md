# Accelerometer/gyro ("sensors"): real hardware, confirmed 2026-12-18

Status: **research only, no code written yet.** Nothing in this doc has been
tested against a phone. Written after the user asked what it'd take to get
the accelerometer going; confirmed against the real Samsung GPL kernel
source for this SoC, not guessed.

## What's confirmed

Source: `github.com/8890q/android_kernel_samsung_universal8890`
(`arch/arm64/boot/dts/exynos8890-herolte_eur_open_01.dts`, the SM-G935F
board file; `arch/arm64/configs/exynos8890-herolte_defconfig`).

- The accelerometer/gyro are **not** plain I2C chips the AP talks to
  directly. Samsung routes them through a dedicated sensor-hub companion
  chip: **Broadcom BCM4773** (`compatible = "ssp,BCM4773"` in the DTS),
  which also does GNSS (there's a separate `gps { compatible =
  "samsung,exynos54xx-bcm4753"; }` node sharing the same power-enable GPIO
  path). The kernel's own driver selection confirms it:
  `CONFIG_SENSORS_SSP_BBD=y` (the Broadcom transport, `drivers/sensorhub/brcm/`),
  with the STM32 and Atmel sensor-hub variants (`drivers/sensorhub/stm/`,
  `drivers/sensorhub/atmel/`) explicitly off for this board.
- Accelerometer+gyro chip behind the hub: ST **LSM6DS3TR-C**
  (`CONFIG_SENSORS_SSP_K6DS3TR=y`, Samsung's internal name for it).
  Magnetometer: Yamaha YAS537. Barometer: ST LPS25H. Proximity/ALS: ams
  TMD4903. None of these are touched directly by the AP either — all of
  them go through the BCM4773's own firmware, which batches/fuses and
  hands the AP finished samples.
- **Bus:** SPI1, `spi@14d30000` (`spi_1` in the SoC dtsi), SPI mode 3
  (CPOL=1, CPHA=1), 26 MHz, chip-select 0 plus an extra explicit CS GPIO
  (`gpe2-5`) rather than relying on the controller's native CS timing
  alone (`samsung,spi-feedback-delay = <0>`).
- **Handshake GPIOs** (board DTS, exact pins):
  - `ssp-host-req` = GPA3.4 — AP signals the MCU it wants to talk
  - `ssp-mcu-req`  = GPE6.4 — MCU signals the AP it has data
  - `ssp-mcu-resp` = GPG0.2 — MCU ack/response line
  - `ssp-batch-wake-irq` = GPA3.1 — wakes the AP for a batched FIFO read
- Board-specific calibration already baked into the DTS: accelerometer
  mounting rotation `ssp-acc-position = <7>`, magnetometer rotation
  `ssp-mag-position = <4>` and a 3x3 soft-iron calibration array, proximity
  thresholds (hi 2000 / low 1400).
- **SPI1 controller register map** (standard Samsung S3C64XX SPI IP, same
  block used across many Exynos/S3C SoCs — this part has a real, reusable
  reference: `drivers/spi/spi-s3c64xx.c`): `CH_CFG` 0x00, `CLK_CFG` 0x04,
  `MODE_CFG` 0x08, `SLAVE_SEL` 0x0C, `INT_EN` 0x10, `STATUS` 0x14,
  `TX_DATA` 0x18, `RX_DATA` 0x1C, `PACKET_CNT` 0x20, `PENDING_CLR` 0x24,
  `SWAP_CFG` 0x28, `FB_CLK` 0x2C, all off base `0x14d30000`.

## What's not confirmed — the actual blocker right now

The DTS names SPI1's clocks as Samsung internal clock IDs 269 ("spi") and
277 ("spi_busclk0"), resolved through Samsung's own `PWRCAL` clock
management layer. That layer isn't in this public kernel tree (only a
generic, apparently-unused `clk-exynos8890.c` stub is), so the actual
CMU register + bit that gates SPI1's clock on is **not yet known** from
this source. Every other peripheral driver already in this project
(`herolte_gpu.c`, `herolte_touch.c`) writes PMU/CMU registers directly by
address rather than through any clock-framework abstraction, so this is
exactly the next thing a real driver would need and exactly the kind of
register guess this project's practice says not to make blind — getting
a clock-gate bit wrong here doesn't crash cleanly, it just means the SPI
block silently never turns on.

## Scope assessment

This is bigger than every peripheral done so far except the GPU, and for
the same reason: there's no existing SPI controller driver anywhere in
this port to build on (unlike haptics, which reused an existing, already
-working motor driver). A working accelerometer needs, in order:

1. SPI1 controller bring-up (clock gate — blocked above, pins, basic
   byte transfer, polling mode is fine to start).
2. The BCM4773 handshake protocol over that bus (host-req/mcu-req/mcu-resp
   GPIO choreography; `drivers/sensorhub/brcm/ssp_spi.c`,
   `ssp_dev.c` and `ssp_bbd.c` in the Samsung source have the real framing
   but it hasn't been read closely enough yet to document the wire format
   here — that's the next research step, not this one).
3. A BSD device + IOKit service exposing sensor samples.
4. Whatever iOS 16 actually expects underneath CoreMotion — not yet
   investigated at all.

Next concrete step, in order: find the real SPI1 clock-gate register
(likely needs the actual Samsung PWRCAL source, not just this GPL kernel
tree — may need a web search for a leaked/alternate copy, or inference
from a working downstream Android image's boot log), then read
`ssp_spi.c`/`ssp_dev.c` closely enough to document the real frame format
before writing a byte of the protocol driver.
