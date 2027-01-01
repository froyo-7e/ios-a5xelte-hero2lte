# Sensor hub (BCM4773), first three steps

Patch `0437` (`herolte_shub.c`). **Never run on a phone.** Accelerometer, gyro, compass, barometer, light and
proximity are all behind this chip. No sensor data yet.

Boot-arg `shub=N` (needs `heroaudio=3`, which starts it), off by default. Starts 30 s after the audio thread.

| N | does |
|---|------|
| 1 | reads SPI1's clocks and the pins, changes nothing |
| 2 | also turns SPI1 on, takes the chip out of standby, reads once |
| 3 | also asks the chip's ROM for its version |

Test in order 1, 2, 3 and send the log after each (`HEROLTE SHUB:`). The goal is `the chip answers: ASIC ...`.
The boot line must stay under 608 characters: leave `herotorch=1` out while testing this.

Not known: the chip's supply rail (not touched). Protocol header from danstronics/ios-s9plus-exynos (APSL).
Next: firmware load (Samsung's patch file, fetched at build time, never committed), sensor list, samples, iOS side.
