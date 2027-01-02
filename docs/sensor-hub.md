# Sensor hub (BCM4773), bring-up

Patches `0437`, `0438` (`herolte_shub.c`). **Never run on a phone.** Accelerometer, gyro, compass, barometer, light and
proximity are all behind this chip. With shub=6, iOS gets accelerometer (auto-rotate), gyroscope (0441), proximity and light through `hero_sensors.c`.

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
Logs from iOS: `herosensors:`. The light sensor carries the properties iOS wants for auto-brightness (from danstronics/ios27-s9plus-exynos); the port has no screen dimming yet, so the panel may not change. The barometer (0445) is passed on in kPa: the log's first reading should be near 101000 Pa at sea level. Whether iOS 16's locationd takes this service is not known. The compass is not passed on. The gyroscope's scale is a guess: turn the phone 90 degrees and compare. It assumes 12-byte gyro records (Android 8 firmware); with other firmware the sample stream would be misread.
