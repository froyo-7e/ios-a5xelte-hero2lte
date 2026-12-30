# Vibrator test (not yet run)

Needs: a kernel with the motor driver (0339/0341/0351), an ADT from `tools/mkadt_herolte.py` (adds
`/product/haptics`), this build's `hero-run`, `audio/HakiosAudio`, `audio/Info.plist`, and an empty file
`haptics.probe` in the drop. About a minute after start, in the log (`hero-run: haptics:`):

1. `direct` -- half a second written straight to `/dev/hakios-haptic`. Felt: kernel side works.
2. CoreHaptics, then system sounds 1519, 1520, 1521, 4095. The audio plug-in logs `the actuator plays`
   if iOS sends it anything.

The 2026-12-17 rename of the actuator device to `d22_actuator_general` is reverted: Scion/HakiOS, where
this works on other phones (their report), names it `Actuator` (the other is the routing chain's name).
The rename was never tested. Before it, `Actuator` got no I/O either, so the revert alone may not be enough.
