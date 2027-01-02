# Front camera (S5K4E6), patch 0444 and gpu/camera — untested on this port

From wardevsa/ios-a5xelte (its 0342 Note FE merge and gpu/camera), where it is reported to work on a flat S7
(SM-G930F). Not tried on the S7 edge. The rear camera does not work there either.

Off unless the file `/private/var/herolte/cam.level` exists. Needs the new kernel, `libnotefecam.dylib`,
`libheroapp.dylib` and `hero-run` from this build, and a device tree remade with `tools/mkadt_herolte.py`
(adds `/arm-io/isp`).

Test in steps, writing the number to `cam.level` and rebooting, reading `NOTEFE CAM:` in the kernel log each time:
1 read only, 2 reads the camera power chip, 3 powers the sensor and reads its ID, 5 one frame, 8 everything (the
Camera app). Stop if 3 does not report the sensor. Steps 2 and up write to pins, clocks and power rails.

Frames go to 0xd0800000 (Samsung's camera memory), which the RAM banks patches leave out.
