# Accelerometer/gyro ("sensors"): real hardware, confirmed 2026-12-18, updated 2026-12-20

Status: **research only, no code written yet.** Nothing in this doc has been
tested against a phone. Written after the user asked what it'd take to get
the accelerometer going; confirmed against the real Samsung GPL kernel
source for this SoC, not guessed.

**2026-12-20 update: a second, more serious blocker found** (see "AP-side
wire format vs. the real SPI wire format" below) — the public kernel source
documents the *logical* command/data framing between the kernel driver and
the BCM4773, but the actual bytes that cross the SPI pins are built by a
closed-source userspace daemon, not this driver. This changes step 2 of
the scope assessment from "needs more reading" to "not available in any
public source found so far."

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

## AP-side wire format vs. the real SPI wire format

Read `drivers/sensorhub/brcm/{ssp_spi.c,ssp_dev.c,ssp_bbd.c,ssp_data.c}` and
`drivers/sensorhub/brcm/bbdpl/bbd.c` closely. Two different things both
look like "the protocol," and only one of them is real:

- **The AP-side logical framing (fully confirmed, documented here):**
  - Commands/writes from the AP (`struct ssp_msg`, `ssp.h:603`): a 9-byte
    packed header — `cmd`(1) + `length`(2) + `options`(2) + `data`(4) —
    is what `bbd_do_transfer()` hands off as one packet
    (`SSP_INSTRUCTION_PACKET` = 9).
  - Data coming back from the hub (`ssp_bbd.c`, `callback_bbd_on_packet()`):
    a 4-byte header — `options`(2, low 2 bits are the packet type via
    `SSP_SPI_MASK = 3<<0`) + `length`(2) — followed by `length` bytes of
    payload. Packet types (`ssp.h:617`): `AP2HUB_READ=0`, `AP2HUB_WRITE=1`,
    `HUB2AP_WRITE=2` (async sensor data push), `AP2HUB_READY=3`,
    `AP2HUB_RETURN=4` (ORed in when the hub should ack a write).
  - Inside a `HUB2AP_WRITE` payload (`ssp_data.c:parse_dataframe()`), each
    frame starts with one instruction byte (`MSG2AP_INST_*`); for
    `MSG2AP_INST_BYPASS_DATA` the next byte is the sensor-type index, then
    a per-sensor-type payload read by a callback table
    (`data->get_sensor_data[sensor_type]`):
    - Accelerometer (`get_3axis_sensordata`): 6 bytes = 3× `s16` (x, y, z),
      raw LSM6DS3TR-C counts, **no scaling applied in-kernel** — scale/bias
      is an IIO-side or userspace HAL concern, not in this driver.
    - Gyroscope (`get_gyro_sensordata`, Android 8+ variant): 12 bytes = 3×
      `s32`.
    - A timestamp follows via `get_timestamp()`, variable-width depending
      on batching mode.
  - This confirms the earlier `0413`-style design instinct (self-describing
    tagged frames, a small fixed header + length-prefixed payload) was the
    right shape to expect.

- **The real SPI wire format (NOT in this source tree — genuine blocker):**
  `bbd_send_packet()`/`bbd_pull_packet()` — the functions that actually
  move the bytes above — do **not** call `spi_sync()` on the BCM4773's
  `spi_device` at all. `bbd_send_packet()` pushes the packet into a ring
  buffer behind the character device `/dev/bbd_sensor`
  (`drivers/sensorhub/brcm/bbdpl/bbd.c:361`, its own doc comment says so
  outright: *"pushed into /dev/bbd_sensor to be read by gpsd/lhd. gpsd/lhd
  wrap the packet into RPC and sends to chip directly"*). The only
  `spi_sync`/`spi_setup` calls in this whole subsystem are in `ssp_probe()`
  (bus registration) and one legacy `ssp_spi_sync()` callsite in
  `ssp_dev.c:662` used for a single timestamp-offset message — normal
  sensor command/data traffic for the BCM4773 variant goes entirely through
  this userspace hand-off instead. `ssp_spi.c`'s raw `spi_sync` helpers
  (`ssp_spi_read`/`ssp_spi_write`, the byte-swap/padding code) are the
  generic SSP transport shared with the STM32/Atmel variants and appear to
  be vestigial/unused on the real BCM4773 wire path, not what actually
  talks to this chip.
  - **What this means concretely**: Samsung's own `lhd` ("location hub
    daemon") and `libgps`/GLGPS userspace binaries — closed-source,
    Broadcom-proprietary, not part of this GPL release — are the only place
    that knows how `struct sensor_pkt` (the AP-side framing above) gets
    wrapped into whatever RPC actually goes out over SPI1's MOSI/MISO pins,
    including any Broadcom-specific preamble, CRC, or multi-chip
    multiplexing with the GNSS side of the same chip.
  - This is a **second, independent blocker** on top of the SPI1
    clock-gate register gap below — even once SPI1 can be clocked and a
    raw byte transfer works, the actual framing to elicit a sensor reply
    from a real BCM4773 is not demonstrated anywhere in this public source.
    It would need to come from: a leaked/alternate copy of `lhd`, a logic
    analyzer capture of the real bus on a running device, or another
    public BCM4773 bring-up (other OEMs' kernels + their own closed `lhd`
    binary) — not from guessing a framing on top of the AP-side protocol
    above, which this project's practice says not to do for silent-wrong
    hardware behavior.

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
2. The actual BCM4773 wire protocol over that bus — **blocked**, see
   "AP-side wire format vs. the real SPI wire format" above. The public
   kernel source documents the logical command/sensor-data framing in
   full, but the real SPI-level RPC that carries it lives in Broadcom's
   closed-source `lhd` userspace daemon, not in any driver source found
   so far.
3. A BSD device + IOKit service exposing sensor samples.
4. Whatever iOS 16 actually expects underneath CoreMotion — not yet
   investigated at all.

Both (1) and (2) are now genuine, documented blockers rather than "needs
more reading." Next concrete step, in order: (a) try to find the real SPI1
clock-gate register — likely needs the actual Samsung PWRCAL source, not
just this GPL kernel tree, or inference from a working downstream Android
boot log; (b) try to find the real BCM4773 SPI RPC framing — a leaked/
alternate `lhd` binary, a bus capture from a running device, or another
public BCM4773 bring-up with its own closed daemon reverse-engineered.
Neither is a "write code and see" problem the way the GPU register work
was — both need an external source of ground truth this project doesn't
have yet, so no driver code should be written from a guess here.
