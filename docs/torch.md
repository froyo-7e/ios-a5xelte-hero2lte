# Torch (rear flashlight)

Patch `0436` and a hook in `herosb.c`. **Never run on a phone.**

The LED is driven by the S2MPB02 sub PMIC (I2C 0x59 on HSI2C9, GPD1-4/5), as in Samsung's kernel.

- Enable: add `herotorch=1` to the boot line (under 608 characters in total). Off by default.
- Use: the Control Center flashlight button, if iOS shows it without a camera (not verified).
- `hw.herolte_torch`: -1 not enabled, 0 off, 1..9 brightness (the button uses 4, about 80 mA).

Test: press the button, then send the log. Look for `HEROLTE TORCH:` (kernel) and `herosb: torch` (SpringBoard).
`failed (chip id 0)` means the chip did not answer. No `torch` lines from herosb means the hook never loaded.
