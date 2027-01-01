# Sensor hub (BCM4773), bring-up

Patches `0437`, `0438` (`herolte_shub.c`). **Never run on a phone.** Accelerometer, gyro, compass, barometer, light and
proximity are all behind this chip. With shub=6, iOS gets accelerometer (auto-rotate), proximity and light through `hero_sensors.c`.

Boot-arg `shub=N` (needs `heroaudio=3`, which starts it), off by default. Starts 30 s after the audio thread.

| N | does |
|---|------|
| 1 | reads SPI1's clocks and the pins, changes nothing |
| 2 | also turns SPI1 on, takes the chip out of standby, reads once |
| 3 | also asks the chip's ROM for its version |
| 4 | also loads the firmware into the chip's RAM |
| 5 | also asks which sensors there are |
| 6 | also turns them on for good (`shub_secs=N` stops after N seconds) and hands them to iOS |

For 4 and up, put the firmware at `/private/var/herolte/shub/patch.bin`. Make it from Samsung's kernel source:
`python3 gpu/shub-firmware.py bbd_patch_file_lucky.h patch.bin`. It is Broadcom's; never commit it.

Test in order 1 to 6 and send the log after each (`HEROLTE SHUB:`). The goal is `the chip answers: ASIC ...`.
The boot line must stay under 608 characters: leave `herotorch=1` out while testing this.

Not known: the chip's supply rail (not touched). Protocol header from danstronics/ios-s9plus-exynos (APSL).
Logs from iOS: `herosensors:`. The light sensor carries the properties iOS wants for auto-brightness (from danstronics/ios27-s9plus-exynos); the port has no screen dimming yet, so the panel may not change. Gyroscope and compass are not passed on (their units are not confirmed).
