# Brightness slider

Patch `0440` and a loop in `herosb.c`. **Never run on a phone.** Boot-arg `herobright=1` (needs `herosb=1`).

The screen controller fades the picture over black; no command goes to the panel. It never goes below 15%.
The picture changes with the next frame drawn.

Log: `HEROLTE BRIGHT:` (the screen registers as found) and `herosb: brightness N%`. If the percentage never changes
while the slider moves, iOS keeps no brightness value without a backlight driver, and another source is needed.
