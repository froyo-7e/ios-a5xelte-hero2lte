# Sensor hub (BCM4773), bring-up

Patches `0437`, `0438` (`herolte_shub.c`). **Never run on a phone.** Accelerometer, gyro, compass, barometer, light and
proximity are all behind this chip. Samples only go to the log; iOS does not see them yet.

Boot-arg `shub=N` (needs `heroaudio=3`, which starts it), off by default. Starts 30 s after the audio thread.

| N | does |
|---|------|
| 1 | reads SPI1's clocks and the pins, changes nothing |
| 2 | also turns SPI1 on, takes the chip out of standby, reads once |
| 3 | also asks the chip's ROM for its version |
| 4 | also loads the firmware into the chip's RAM |
| 5 | also asks which sensors there are |
| 6 | also turns them on and logs samples for a minute (`shub_secs=N`) |

For 4 and up, put the firmware at `/private/var/herolte/shub/patch.bin`. Make it from Samsung's kernel source:
`python3 gpu/shub-firmware.py bbd_patch_file_lucky.h patch.bin`. It is Broadcom's; never commit it.

Test in order 1 to 6 and send the log after each (`HEROLTE SHUB:`). The goal is `the chip answers: ASIC ...`.
The boot line must stay under 608 characters: leave `herotorch=1` out while testing this.

Not known: the chip's supply rail (not touched). Protocol header from danstronics/ios-s9plus-exynos (APSL).
Next: the iOS side (HID events, as their `userland/src/inject.c`).
